#include "operations/record_write_recovery.hpp"
#include "codec/record_write_recovery.hpp"
#include <folio/io/filesystem.hpp>
#include <limits>
#include <map>
#include <set>
#include <folio/io/handle.hpp>
#include <folio/persistence/persistence.hpp>
namespace folio::application::internal {
namespace {
namespace storage = core::storage;
storage::StorageError invalid(std::string message) {
  return {storage::StorageErrorCode::OperationFailure, {}, std::move(message), {}, false};
}
std::filesystem::path payload_path(const storage::NormalRepository::WriteInformation& info) {
  return recovery::RecoverySystem::instance().payload_root() /
         (info.artifact.to_string() + ".payload");
}
std::string_view module(core::RecordType type) {
  return type == core::RecordType::Log        ? "logs"
         : type == core::RecordType::Document ? "documents"
                                              : "todos";
}
} // namespace
storage::StorageResult<core::Id>
EntryWriteResponsibility::establish(storage::NormalRepository::WriteInformation info,
                                    std::string_view bytes) {
  auto* system = recovery::RecoverySystem::current();
  if (!system || !io::supports_directory_sync())
    return invalid("Record write requires durable Recovery protection");
  if (ticket_) return invalid("Record write protection cannot be reused");
  auto context = codec::record_write_recovery::encode(info);
  if (auto* error = std::get_if<codec::record_write_recovery::Error>(&context))
    return invalid(error->message);
  auto parents = persistence::create_directories_durable(system->payload_root());
  if (auto* error = std::get_if<persistence::FileError>(&parents)) return *error;
  // The self-contained envelope can activate completion before Journal association.
  // Preserve it on every failure; discovery can establish a missing association.
  auto envelope = codec::record_write_recovery::encode_envelope(info, bytes);
  if (auto* error = std::get_if<codec::record_write_recovery::Error>(&envelope))
    return invalid(error->message);
  payload_ = payload_path(info);
  try {
    auto opened_parent = io::FileHandle::directory(system->payload_root(), true);
    if (auto* error = std::get_if<std::error_code>(&opened_parent))
      return persistence::FileError{persistence::FileErrorCode::IoError, system->payload_root(),
                                    "Cannot acquire protected payload parent", *error};
    auto parent = std::get<io::FileHandle>(std::move(opened_parent));
    if (auto error = parent.lock_directory())
      return persistence::FileError{persistence::FileErrorCode::IoError, system->payload_root(),
                                    "Cannot lock protected payload parent", error};
    std::size_t count = 0;
    std::error_code enumeration_error;
    for (std::filesystem::directory_iterator it(system->payload_root(), enumeration_error), end;
         !enumeration_error && it != end; it.increment(enumeration_error)) {
      if (++count >= 8192) {
        system->require_discovery();
        return invalid("Protected payload namespace is full; explicit reconciliation required");
      }
    }
    if (enumeration_error) {
      system->require_discovery();
      return invalid("Protected payload namespace enumeration failed");
    }
    const auto& encoded_envelope = std::get<std::string>(envelope);
    auto protected_bytes = persistence::create_file_atomic_locked(
        payload_path(info),
        std::as_bytes(std::span{encoded_envelope.data(), encoded_envelope.size()}), parent,
        persistence::StagingFailurePolicy::Preserve);
    if (auto* error = std::get_if<persistence::FileError>(&protected_bytes)) {
      system->require_discovery();
      return *error;
    }
    auto opened = system->journal().open(codec::record_write_recovery::dispatch_key(info),
                                         std::get<std::string>(context));
    if (auto* error = std::get_if<recovery::JournalError>(&opened)) {
      evidence_.evidence = error->evidence;
      evidence_.error = *error;
      system->require_discovery();
      return invalid("Record write Ticket protection failed");
    }
    ticket_.emplace(std::get<recovery::Ticket>(std::move(opened)));
    evidence_.evidence.ticket_id.assign(ticket_->identity());
    evidence_.evidence.sequence.reset();
    evidence_.evidence.persistence = recovery::Persistence::Durable;
    claim_ = system->claim(ticket_->identity());
    return info.artifact;
  } catch (const recovery::JournalFatal& fatal) {
    evidence_.evidence = fatal.evidence;
    system->require_discovery();
    throw;
  } catch (...) {
    system->require_discovery();
    throw;
  }
}
recovery::JournalStatus EntryWriteResponsibility::close() {
  if (!ticket_) return std::monostate{};
  try {
    if (payload_) {
      auto removed = persistence::remove_file_durable(*payload_);
      if (auto* cause = std::get_if<persistence::FileError>(&removed)) {
        recovery::JournalError error{recovery::JournalErrorCode::Io,
                                     "Completed Record payload retirement is unconfirmed",
                                     evidence_.evidence, *cause};
        evidence_.error = error;
        recovery::RecoverySystem::instance().require_discovery();
        return error;
      }
    }
    auto closed = ticket_->close();
    if (auto* error = std::get_if<recovery::JournalError>(&closed)) {
      evidence_.evidence = error->evidence;
      evidence_.error = *error;
      recovery::RecoverySystem::instance().require_discovery();
      return *error;
    }
    recovery::RecoverySystem::instance().resolved(ticket_->identity());
    evidence_.evidence.persistence = recovery::Persistence::Durable;
    return std::monostate{};
  } catch (const recovery::JournalFatal& fatal) {
    evidence_.evidence = fatal.evidence;
    recovery::RecoverySystem::instance().require_discovery();
    throw;
  } catch (...) {
    recovery::RecoverySystem::instance().require_discovery();
    throw;
  }
}
recovery::JournalStatus reconcile_entry_write_payloads() {
  auto& system = recovery::RecoverySystem::instance();
  const auto root = system.payload_root();
  auto fail = [](std::string message) -> recovery::JournalStatus {
    return recovery::JournalError{
        recovery::JournalErrorCode::Incomplete, std::move(message), {}, {}};
  };
  std::error_code ec;
  const auto status = std::filesystem::symlink_status(root, ec);
  if (ec == std::errc::no_such_file_or_directory ||
      (!ec && status.type() == std::filesystem::file_type::not_found))
    return std::monostate{};
  if (ec || !std::filesystem::is_directory(status))
    return fail("Cannot inspect protected Record payload namespace");
  auto parents = persistence::create_directories_durable(root);
  if (auto* error = std::get_if<persistence::FileError>(&parents))
    return recovery::JournalError{
        recovery::JournalErrorCode::Io, "Cannot confirm protected payload namespace", {}, *error};
  auto opened = io::FileHandle::directory(root, true);
  if (auto* error = std::get_if<std::error_code>(&opened))
    return fail("Cannot acquire protected payload namespace");
  auto directory = std::get<io::FileHandle>(std::move(opened));
  if (directory.lock_directory()) return fail("Protected payload namespace is busy");
  std::map<std::string, std::pair<std::string, bool>> known;
  auto enumeration = system.journal().enumerate();
  if (auto* error = std::get_if<recovery::JournalError>(&enumeration)) return *error;
  for (const auto& item : std::get<std::vector<recovery::TicketObservation>>(enumeration)) {
    auto acquired = system.journal().access(item.identity);
    if (auto* error = std::get_if<recovery::JournalError>(&acquired)) return *error;
    auto history = std::get<recovery::Ticket>(acquired).history();
    if (auto* error = std::get_if<recovery::JournalError>(&history)) return *error;
    const auto& events = std::get<recovery::TicketHistory>(history);
    const auto& first = events.events.front();
    if (first.dispatch_key != codec::record_write_recovery::save_key &&
        first.dispatch_key != codec::record_write_recovery::create_key &&
        first.dispatch_key != codec::record_write_recovery::directory_create_key)
      continue;
    auto decoded = codec::record_write_recovery::decode(first.information);
    if (std::holds_alternative<codec::record_write_recovery::Error>(decoded))
      return fail("Cannot interpret protected Record context");
    const auto& info = std::get<codec::record_write_recovery::Information>(decoded);
    if (first.dispatch_key != codec::record_write_recovery::dispatch_key(info))
      return fail("Protected Record dispatch mismatch");
    auto [at, inserted] =
        known.emplace(info.artifact.to_string(), std::pair{first.information, events.closed});
    if (!inserted) return fail("Multiple Tickets claim the same protected Record payload");
  }
  std::vector<std::filesystem::path> objects;
  for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
    if (objects.size() >= 8192) return fail("Protected payload namespace exceeds discovery bound");
    objects.push_back(it->path());
  }
  if (ec) return fail("Protected payload enumeration is incomplete");
  std::set<std::string> association_attempts;
  auto reconcile_one = [&](const std::filesystem::path& path) -> recovery::JournalStatus {
    auto kind = directory.inspect(path.filename());
    if (!std::holds_alternative<std::filesystem::file_type>(kind) ||
        std::get<std::filesystem::file_type>(kind) != std::filesystem::file_type::regular)
      return fail("Protected payload object is not a regular file");
    const auto canonical_id = path.stem().string();
    const auto closed = known.find(canonical_id);
    if (path.extension() == ".payload" && closed != known.end() && closed->second.second) {
      if (directory.remove_file(path.filename()) || directory.sync())
        return fail("Closed payload cleanup is unconfirmed");
      return std::monostate{};
    }
    auto read = io::read_file(path, std::numeric_limits<std::size_t>::max());
    if (auto* error = std::get_if<io::ReadError>(&read))
      return recovery::JournalError{
          recovery::JournalErrorCode::Io, "Cannot read protected payload", {}, *error};
    auto decoded = codec::record_write_recovery::decode_envelope(std::get<std::string>(read));
    if (std::holds_alternative<codec::record_write_recovery::Error>(decoded))
      return fail("Uncertain or corrupt protected payload is retained");
    const auto& info = std::get<codec::record_write_recovery::Envelope>(decoded).information;
    const auto canonical = info.artifact.to_string() + ".payload";
    const auto name = path.filename().string();
    const auto prefix = "." + canonical + ".tmp-";
    const bool staging =
        name.starts_with(prefix) && core::Id::parse(name.substr(prefix.size())).has_value();
    if (name != canonical && !staging)
      return fail("Protected payload allocation disagrees with its namespace");
    auto context = codec::record_write_recovery::encode(info);
    if (!std::holds_alternative<std::string>(context))
      return fail("Invalid protected payload context");
    const auto found = known.find(info.artifact.to_string());
    if (found != known.end() && found->second.first != std::get<std::string>(context))
      return fail("Conflicting protected payload context");
    if (found != known.end() && found->second.second) {
      // Durable closure has legitimately released this information. Cleanup is
      // independent of diagnostic logging and never removes an Open payload.
      if (directory.remove_file(path.filename()) || directory.sync())
        return fail("Closed payload cleanup is unconfirmed");
      return std::monostate{};
    }
    auto synced = persistence::sync_regular_file(path);
    if (auto* error = std::get_if<persistence::FileError>(&synced))
      return recovery::JournalError{recovery::JournalErrorCode::Io,
                                    "Protected payload durability is unconfirmed",
                                    {},
                                    *error};
    if (directory.sync()) return fail("Protected payload namespace durability is unconfirmed");
    if (staging) {
      auto existing = directory.inspect(canonical);
      if (!std::holds_alternative<std::filesystem::file_type>(existing))
        return fail("Cannot inspect payload publication");
      if (std::get<std::filesystem::file_type>(existing) == std::filesystem::file_type::not_found) {
        if (directory.publish(path.filename(), canonical, false) || directory.sync())
          return fail("Protected payload publication is unconfirmed");
      } else {
        if (std::get<std::filesystem::file_type>(existing) != std::filesystem::file_type::regular)
          return fail("Protected payload publication is not a regular file");
        auto current = io::read_file(root / canonical, std::numeric_limits<std::size_t>::max());
        if (!std::holds_alternative<std::string>(current) ||
            std::get<std::string>(current) != std::get<std::string>(read))
          return fail("Protected payload publication conflicts");
        auto confirmed = persistence::sync_regular_file(root / canonical);
        if (std::holds_alternative<persistence::FileError>(confirmed) || directory.sync())
          return fail("Protected payload publication durability is unconfirmed");
      }
      if (directory.remove_file(path.filename()) || directory.sync())
        return fail("Protected payload alias cleanup is unconfirmed");
    }
    if (found == known.end()) {
      // A failed Open can still have published a Ticket. Do not establish another
      // association through a redundant envelope alias in this same scan; the
      // next attempt first reconciles Journal establishment and rebuilds known.
      if (!association_attempts.insert(info.artifact.to_string()).second)
        return fail("Protected payload association remains uncertain");
      auto ticket = system.journal().open(codec::record_write_recovery::dispatch_key(info),
                                          std::get<std::string>(context));
      if (auto* error = std::get_if<recovery::JournalError>(&ticket)) return *error;
      known.emplace(info.artifact.to_string(), std::pair{std::get<std::string>(context), false});
    }
    return std::monostate{};
  };
  std::optional<recovery::JournalError> unresolved;
  for (const auto& path : objects) {
    auto reconciled = reconcile_one(path);
    if (auto* error = std::get_if<recovery::JournalError>(&reconciled); error && !unresolved)
      unresolved = *error;
  }
  if (unresolved) return *unresolved;
  // Even an empty scan may follow an unlink whose directory sync failed. Confirm
  // absence before maintenance can discard the Closed Ticket association.
  if (directory.sync()) return fail("Protected payload retirement durability is unconfirmed");
  return std::monostate{};
}
storage::StorageResult<std::monostate>
retire_entry_write_payload(const storage::NormalRepository::WriteInformation& info) {
  auto removed = persistence::remove_file_durable(payload_path(info));
  if (auto* error = std::get_if<persistence::FileError>(&removed)) return *error;
  return std::monostate{};
}
storage::StorageResult<std::string>
read_entry_write_payload(const storage::NormalRepository::WriteInformation& info) {
  const auto path = payload_path(info);
  auto validated_parent = persistence::create_directories_durable(path.parent_path());
  if (auto* error = std::get_if<persistence::FileError>(&validated_parent)) return *error;
  auto handle = io::FileHandle::regular(path);
  if (auto* error = std::get_if<std::error_code>(&handle))
    return persistence::FileError{persistence::FileErrorCode::IoError, path,
                                  "Cannot acquire protected Record payload", *error};
  // Entry readers currently have no finite file-size limit. Match that compatibility
  // boundary instead of imposing Journal's much smaller Event payload limit.
  auto read = io::read_file(path, std::numeric_limits<std::size_t>::max());
  if (auto* error = std::get_if<io::ReadError>(&read))
    return persistence::FileError{persistence::FileErrorCode::IoError, path,
                                  "Cannot read protected Record payload", error->system_error};
  auto envelope = codec::record_write_recovery::decode_envelope(std::get<std::string>(read));
  if (auto* error = std::get_if<codec::record_write_recovery::Error>(&envelope))
    return invalid(error->message);
  auto decoded = std::get<codec::record_write_recovery::Envelope>(std::move(envelope));
  auto expected = codec::record_write_recovery::encode(info);
  auto observed = codec::record_write_recovery::encode(decoded.information);
  if (!std::holds_alternative<std::string>(expected) ||
      !std::holds_alternative<std::string>(observed) ||
      std::get<std::string>(expected) != std::get<std::string>(observed))
    return invalid("Protected Record context mismatch");
  auto bytes = std::move(decoded.bytes);
  if (entry_revision(info.directory ? "directory" : module(info.type), bytes) != info.intended)
    return invalid("Protected Record payload integrity mismatch");
  auto synced = persistence::sync_regular_file(path);
  if (auto* error = std::get_if<persistence::FileError>(&synced)) return *error;
  auto parents = persistence::create_directories_durable(path.parent_path());
  if (auto* error = std::get_if<persistence::FileError>(&parents)) return *error;
  return bytes;
}
} // namespace folio::application::internal
