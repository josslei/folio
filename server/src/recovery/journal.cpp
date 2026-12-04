#include "recovery/journal.hpp"
#include "codec/journal.hpp"
#include "recovery/internal/journal_test_hooks.hpp"
#include <folio/core/types.hpp>
#include <folio/io/handle.hpp>
#include <algorithm>
#include <map>
#include <mutex>
#include <utility>

namespace folio::recovery {
namespace fs = std::filesystem;
namespace internal {
struct Metadata {
  bool valid = false;
  bool closed = false;
  std::size_t boundary = 0;
  std::size_t next = 0;
};
struct JournalState {
  fs::path root;
  std::mutex mutex;
  std::string maintenance_cursor;
  std::optional<io::FileHandle> lease;
  std::map<std::string, Metadata> tickets;
};
thread_local JournalHooks hooks;
JournalHooks set_journal_hooks_for_testing(JournalHooks value) noexcept {
  return std::exchange(hooks, value);
}
} // namespace internal
namespace {
using internal::JournalState;
constexpr std::size_t max_events = 4096;
constexpr std::size_t max_history_bytes = 16 * 1024 * 1024;
constexpr std::size_t max_tickets = 4096;
JournalError fail(JournalErrorCode code, std::string message, std::string id = {}) {
  return {code, std::move(message), {std::move(id), {}, Persistence::Unknown}, {}};
}
JournalError from_io(persistence::FileError error, Evidence evidence = {}) {
  evidence.persistence = error.durability_confirmed    ? Persistence::Durable
                         : error.replacement_completed ? Persistence::Published
                                                       : Persistence::Unknown;
  return {JournalErrorCode::Io, "Journal filesystem operation failed", std::move(evidence),
          std::move(error)};
}
JournalError primitive_error(const fs::path& path, std::error_code ec, Evidence evidence) {
  return {JournalErrorCode::Io, "Journal file operation failed", std::move(evidence),
          persistence::FileError{persistence::FileErrorCode::IoError, path,
                                 "Journal file operation failed", ec}};
}
bool valid_id(std::string_view text) {
  auto id = core::Id::parse(text);
  return id && id->to_string() == text;
}
fs::path ticket_path(const JournalState& state, const std::string& id) {
  return state.root / (id + ".ticket");
}
JournalResult<std::vector<fs::path>>
namespace_listing(JournalState& state, std::size_t limit,
                  std::optional<JournalError>* uncertainty = nullptr) {
  std::vector<fs::path> paths;
  std::error_code ec;
  fs::directory_iterator it{state.root, ec};
  const fs::directory_iterator end;
  std::size_t examined = 0;
  while (!ec && it != end) {
    if (paths.size() == limit || ++examined > max_tickets * 2) {
      auto error = fail(JournalErrorCode::LimitExceeded, "Namespace scan limit");
      if (!uncertainty) return error;
      if (!*uncertainty) *uncertainty = error;
      break;
    }
    const auto path = it->path();
    const auto name = path.filename().string();
    auto status = it->symlink_status(ec);
    if (ec) break;
    std::optional<JournalError> problem;
    if (fs::is_directory(status) &&
        (valid_id(name) || (name.starts_with("retired-") && valid_id(name.substr(8)))))
      problem =
          fail(JournalErrorCode::Unsupported,
               "Legacy Journal directories require preservation and explicit migration", name);
    else if (!fs::is_regular_file(status) || path.extension() != ".ticket" ||
             !valid_id(path.stem().string()))
      problem = fail(JournalErrorCode::Incomplete, "Unrecognized Journal namespace information");
    if (problem) {
      if (!uncertainty) return *problem;
      if (!*uncertainty) *uncertainty = *problem;
    } else
      paths.push_back(path);
    it.increment(ec);
  }
  if (ec) {
    auto error = from_io(
        {persistence::FileErrorCode::IoError, state.root, "Could not enumerate Journal", ec});
    if (!uncertainty) return error;
    if (!*uncertainty) *uncertainty = error;
  }
  std::sort(paths.begin(), paths.end());
  return paths;
}
// Reconstruct only on initial access, explicit history reads or invalidation. No
// mutation is allowed until all visible complete Frames and any truncation sync.
JournalResult<TicketHistory> load(JournalState& state, const std::string& id) {
  if (auto found = state.tickets.find(id); found != state.tickets.end())
    found->second.valid = false;
  const auto path = ticket_path(state, id);
  std::error_code ec;
  auto status = fs::symlink_status(path, ec);
  if (ec == std::errc::no_such_file_or_directory || (!ec && !fs::exists(status))) {
    auto legacy = fs::symlink_status(state.root / id, ec);
    if (!ec && fs::exists(legacy))
      return fail(JournalErrorCode::Unsupported, "Legacy Ticket requires explicit migration", id);
    return fail(JournalErrorCode::NotFound, "Ticket not found", id);
  }
  if (ec) return primitive_error(path, ec, {id, {}, Persistence::Unknown});
  if (!fs::is_regular_file(status) || fs::is_symlink(status))
    return fail(JournalErrorCode::Corrupt, "Unsafe Ticket file", id);
  auto& metadata = state.tickets[id];
  if (internal::hooks.read) internal::hooks.read();
  auto bytes = io::read_file(path, max_history_bytes);
  if (auto* error = std::get_if<io::ReadError>(&bytes))
    return JournalError{error->code == io::ReadErrorCode::LimitExceeded
                            ? JournalErrorCode::LimitExceeded
                            : JournalErrorCode::Io,
                        "Could not read complete Ticket",
                        {id, {}, Persistence::Unknown},
                        *error};
  auto decoded = codec::journal::prefix(std::get<std::string>(bytes), id);
  if (auto* error = std::get_if<JournalError>(&decoded)) {
    error->evidence.ticket_id = id;
    return *error;
  }
  auto prefix = std::get<codec::journal::ValidPrefix>(std::move(decoded));
  if (prefix.incomplete_tail) {
    auto opened = io::FileHandle::appendable(path);
    if (auto* error = std::get_if<std::error_code>(&opened))
      return primitive_error(path, *error, {id, {}, Persistence::Unknown});
    auto& file = std::get<io::FileHandle>(opened);
    ec = internal::hooks.truncate ? internal::hooks.truncate(file, prefix.boundary)
                                  : file.truncate(prefix.boundary);
    if (ec) return primitive_error(path, ec, {id, {}, Persistence::Unknown});
  }
  auto synced = persistence::sync_regular_file(path);
  if (auto* error = std::get_if<persistence::FileError>(&synced)) return from_io(*error, {id, {}});
  auto parent = persistence::sync_directory(state.root);
  if (auto* error = std::get_if<persistence::FileError>(&parent)) return from_io(*error, {id, {}});
  // Atomic Open can leave a redundant staging hard link after publication.
  // Remove only an exact recognized alias, after confirming published durability.
  std::error_code scan_error;
  std::size_t scanned = 0;
  fs::directory_iterator staging{state.root, scan_error};
  for (const fs::directory_iterator end; !scan_error && staging != end;
       staging.increment(scan_error)) {
    if (++scanned > max_tickets * 2)
      return fail(JournalErrorCode::LimitExceeded, "Staging scan limit", id);
    const auto name = staging->path().filename().string();
    const auto expected = "." + id + ".ticket.tmp-";
    if (!name.starts_with(expected)) continue;
    const auto status = staging->symlink_status(scan_error);
    if (scan_error || !fs::is_regular_file(status) || !valid_id(name.substr(expected.size())) ||
        !fs::equivalent(staging->path(), path, scan_error) || scan_error)
      return fail(JournalErrorCode::Incomplete, "Unresolved Ticket staging information", id);
    auto erased = persistence::remove_file_durable(staging->path());
    if (auto* error = std::get_if<persistence::FileError>(&erased))
      return from_io(*error, {id, {}});
  }
  if (scan_error) return primitive_error(state.root, scan_error, {id, {}, Persistence::Unknown});
  metadata = {true, prefix.history.closed, prefix.boundary, prefix.history.events.size()};
  return std::move(prefix.history);
}
JournalStatus extend(JournalState& state, const std::string& id, EventKind kind,
                     std::string_view information) {
  Evidence evidence{id, {}, Persistence::NotPublished};
  try {
    auto found = state.tickets.find(id);
    if (found == state.tickets.end() || !found->second.valid) {
      auto loaded = load(state, id);
      if (auto* error = std::get_if<JournalError>(&loaded)) return *error;
    }
    auto& metadata = state.tickets.at(id);
    if (metadata.closed) return fail(JournalErrorCode::Closed, "Ticket is Closed", id);
    if (information.size() > codec::journal::max_information ||
        metadata.next >= max_events - (kind == EventKind::Append ? 1 : 0) ||
        metadata.boundary + information.size() +
                codec::journal::frame_overhead * (kind == EventKind::Append ? 2 : 1) >
            max_history_bytes)
      return fail(JournalErrorCode::LimitExceeded, "Ticket History limit", id);
    evidence.sequence = metadata.next;
    auto encoded = codec::journal::encode({id, metadata.next, kind, {}, std::string(information)});
    if (auto* error = std::get_if<JournalError>(&encoded)) return *error;
    auto& bytes = std::get<std::string>(encoded);
    const auto path = ticket_path(state, id);
    auto opened = io::FileHandle::appendable(path);
    if (auto* error = std::get_if<std::error_code>(&opened)) {
      metadata.valid = false;
      return primitive_error(path, *error, evidence);
    }
    auto& file = std::get<io::FileHandle>(opened);
    metadata.valid = false;
    evidence.persistence = Persistence::Unknown;
    auto ec = internal::hooks.write
                  ? internal::hooks.write(file, bytes)
                  : file.write(std::as_bytes(std::span(bytes.data(), bytes.size())));
    if (ec) return primitive_error(path, ec, evidence);
    evidence.persistence = Persistence::Published;
    auto synced = persistence::sync_regular_file(path);
    if (auto* error = std::get_if<persistence::FileError>(&synced))
      return JournalError{JournalErrorCode::Io, "Frame publication not confirmed durable", evidence,
                          *error};
    evidence.persistence = Persistence::Durable;
    if (auto error = file.close()) return primitive_error(path, error, evidence);
    metadata.boundary += bytes.size();
    ++metadata.next;
    metadata.closed = kind == EventKind::Close;
    metadata.valid = true;
    return std::monostate{};
  } catch (...) {
    if (auto found = state.tickets.find(id); found != state.tickets.end())
      found->second.valid = false;
    throw JournalFatal{std::move(evidence), std::current_exception()};
  }
}
} // namespace
JournalFatal::JournalFatal(Evidence value, std::exception_ptr failure) noexcept
    : evidence(std::move(value)), cause(std::move(failure)) {}
const char* JournalFatal::what() const noexcept {
  return "Fatal Journal persistence failure";
}
Ticket::Ticket(std::shared_ptr<internal::JournalState> state, std::string identity)
    : state_(std::move(state)), identity_(std::move(identity)) {}
const std::string& Ticket::identity() const noexcept {
  return identity_;
}
JournalResult<TicketHistory> Ticket::history() const {
  std::lock_guard lock(state_->mutex);
  try {
    return load(*state_, identity_);
  } catch (...) {
    if (auto found = state_->tickets.find(identity_); found != state_->tickets.end())
      found->second.valid = false;
    throw JournalFatal{{identity_, {}, Persistence::Unknown}, std::current_exception()};
  }
}
JournalStatus Ticket::append(std::string_view information) {
  std::lock_guard lock(state_->mutex);
  return extend(*state_, identity_, EventKind::Append, information);
}
JournalStatus Ticket::close() {
  std::lock_guard lock(state_->mutex);
  return extend(*state_, identity_, EventKind::Close, {});
}
Journal::Journal(std::shared_ptr<internal::JournalState> state) : state_(std::move(state)) {}
JournalResult<Journal> Journal::acquire(const fs::path& root) {
  if (!io::supports_directory_sync())
    return fail(JournalErrorCode::Unsupported, "Journal requires POSIX directory durability");
  auto created = persistence::create_directories_durable(root);
  if (auto* e = std::get_if<persistence::FileError>(&created)) return from_io(*e);
  auto state = std::make_shared<JournalState>();
  state->root = root;
  auto opened = io::FileHandle::directory(root, true);
  if (auto* ec = std::get_if<std::error_code>(&opened))
    return from_io({persistence::FileErrorCode::IoError, root, "Could not open Journal root", *ec});
  state->lease.emplace(std::get<io::FileHandle>(std::move(opened)));
  if (auto ec = state->lease->lock_directory()) {
    if (ec == std::errc::operation_would_block || ec == std::errc::resource_unavailable_try_again)
      return fail(JournalErrorCode::Busy, "Journal is owned");
    return from_io({persistence::FileErrorCode::IoError, root, "Could not lock Journal root", ec});
  }
  return Journal{std::move(state)};
}
JournalResult<Ticket> Journal::open(std::string_view key, std::string_view information) {
  if (key.empty() || key.size() > 256 || key.find('\0') != key.npos ||
      information.size() > codec::journal::max_information)
    return fail(JournalErrorCode::InvalidArgument, "Invalid dispatch key or information size");
  Evidence evidence;
  try {
    std::lock_guard lock(state_->mutex);
    auto listing = namespace_listing(*state_, max_tickets - 1);
    if (auto* error = std::get_if<JournalError>(&listing)) return *error;
    const auto id = core::Id::generate().to_string();
    evidence = {id, 0, Persistence::Unknown};
    Ticket ticket{state_, id};
    auto header = codec::journal::header(id, key);
    auto frame = codec::journal::encode(
        {id, 0, EventKind::Open, std::string(key), std::string(information)});
    if (auto* error = std::get_if<JournalError>(&header)) return *error;
    if (auto* error = std::get_if<JournalError>(&frame)) return *error;
    auto bytes = std::get<std::string>(std::move(header)) + std::get<std::string>(std::move(frame));
    auto& metadata = state_->tickets[id];
    metadata.valid = false;
    auto written = persistence::create_file_atomic_locked(
        ticket_path(*state_, id), std::as_bytes(std::span(bytes.data(), bytes.size())),
        *state_->lease, persistence::StagingFailurePolicy::Preserve);
    if (auto* error = std::get_if<persistence::FileError>(&written)) {
      state_->tickets.erase(id);
      auto failure = from_io(*error, evidence);
      failure.evidence.persistence = error->durability_confirmed    ? Persistence::Durable
                                     : error->replacement_completed ? Persistence::Published
                                                                    : Persistence::NotPublished;
      return failure;
    }
    metadata = {true, false, bytes.size(), 1};
    return ticket;
  } catch (...) {
    throw JournalFatal{std::move(evidence), std::current_exception()};
  }
}
JournalResult<Ticket> Journal::access(std::string_view identity) {
  if (!valid_id(identity))
    return fail(JournalErrorCode::InvalidArgument, "Invalid Ticket identity");
  std::lock_guard lock(state_->mutex);
  std::string id{identity};
  try {
    auto loaded = load(*state_, id);
    if (auto* error = std::get_if<JournalError>(&loaded)) return *error;
    return Ticket{state_, std::move(id)};
  } catch (...) {
    if (auto found = state_->tickets.find(id); found != state_->tickets.end())
      found->second.valid = false;
    throw JournalFatal{{id, {}, Persistence::Unknown}, std::current_exception()};
  }
}
JournalStatus Journal::reconcile_open() {
  Evidence evidence;
  auto failed = [&](persistence::FileError error) {
    auto result = from_io(std::move(error), evidence);
    result.evidence = evidence; // stage cleanup cannot erase established Ticket facts
    return result;
  };
  try {
    std::lock_guard lock(state_->mutex);
    auto barrier = persistence::sync_directory(state_->root);
    if (auto* error = std::get_if<persistence::FileError>(&barrier)) return failed(*error);
    std::vector<fs::path> stages;
    std::error_code ec;
    std::size_t objects = 0;
    fs::directory_iterator item{state_->root, ec};
    for (const fs::directory_iterator end; !ec && item != end; item.increment(ec)) {
      if (++objects > max_tickets * 2)
        return fail(JournalErrorCode::LimitExceeded, "Establishment scan limit");
      const auto name = item->path().filename().string();
      if (name.size() != 1 + 36 + 12 + 36 || name.front() != '.' ||
          name.substr(37, 12) != ".ticket.tmp-")
        continue;
      const auto id = name.substr(1, 36), allocation = name.substr(49);
      if (!valid_id(id) || !valid_id(allocation)) continue;
      const auto status = item->symlink_status(ec);
      if (ec) break;
      if (!fs::is_regular_file(status))
        return fail(JournalErrorCode::Incomplete, "Unsafe establishment staging", id);
      stages.push_back(item->path());
    }
    if (ec) return primitive_error(state_->root, ec, evidence);
    for (const auto& stage : stages) {
      const auto id = stage.filename().string().substr(1, 36);
      evidence = {id, 0, Persistence::Unknown};
      const auto target = ticket_path(*state_, id);
      const auto status = fs::symlink_status(target, ec);
      if (ec && ec != std::errc::no_such_file_or_directory)
        return primitive_error(target, ec, evidence);
      if (!ec && status.type() != fs::file_type::not_found) {
        auto validated = load(*state_, id); // confirms durability and exact alias identity
        if (auto* error = std::get_if<JournalError>(&validated)) return *error;
        continue;
      }
      auto bytes = io::read_file(stage, max_history_bytes);
      if (auto* error = std::get_if<io::ReadError>(&bytes))
        return JournalError{JournalErrorCode::Io, "Cannot read Open staging", evidence, *error};
      const auto& text = std::get<std::string>(bytes);
      auto decoded = codec::journal::prefix(text, id);
      if (auto* error = std::get_if<JournalError>(&decoded)) {
        // Only a supported recognizable initial-write prefix is disposable. This
        // stage was never publishable: no complete valid Open Event exists. The
        // dedicated root/allocator and exclusive lease establish protocol ownership.
        const std::string fixed = std::string("FJTK\2\0\0\0", 8) + id;
        if (error->code != JournalErrorCode::Incomplete ||
            text.substr(0, std::min(text.size(), fixed.size())) !=
                fixed.substr(0, std::min(text.size(), fixed.size())))
          return *error;
        evidence.persistence = Persistence::NotPublished;
        auto removed = persistence::remove_file_durable(stage);
        if (auto* failure = std::get_if<persistence::FileError>(&removed)) return failed(*failure);
        continue;
      }
      const auto& prefix = std::get<codec::journal::ValidPrefix>(decoded);
      if (prefix.incomplete_tail || prefix.history.events.size() != 1 || prefix.history.closed)
        return fail(JournalErrorCode::Incomplete, "Ambiguous establishment staging", id);
      evidence.persistence = Persistence::NotPublished;
      auto synced = persistence::sync_regular_file(stage);
      if (auto* error = std::get_if<persistence::FileError>(&synced)) return failed(*error);
      auto staged = persistence::sync_directory(state_->root);
      if (auto* error = std::get_if<persistence::FileError>(&staged)) return failed(*error);
      evidence.persistence = Persistence::Unknown;
      if (auto failure = state_->lease->publish(stage.filename(), target.filename(), false))
        return primitive_error(target, failure, evidence);
      evidence.persistence = Persistence::Published;
      auto published = persistence::sync_directory(state_->root);
      if (auto* error = std::get_if<persistence::FileError>(&published)) return failed(*error);
      evidence.persistence = Persistence::Durable;
      auto removed = persistence::remove_file_durable(stage);
      if (auto* error = std::get_if<persistence::FileError>(&removed)) return failed(*error);
      state_->tickets.erase(id);
    }
    return std::monostate{};
  } catch (...) {
    throw JournalFatal{std::move(evidence), std::current_exception()};
  }
}
Journal::NamespaceObservation Journal::observe_namespace() {
  std::lock_guard lock(state_->mutex);
  NamespaceObservation observation;
  auto listing = namespace_listing(*state_, max_tickets, &observation.uncertainty);
  if (auto* error = std::get_if<JournalError>(&listing)) {
    observation.uncertainty = *error;
    return observation;
  }
  for (const auto& path : std::get<std::vector<fs::path>>(listing))
    observation.tickets.push_back({path.stem().string()});
  return observation;
}
JournalResult<std::vector<TicketObservation>> Journal::enumerate(std::size_t limit) {
  if (!limit || limit > max_tickets)
    return fail(JournalErrorCode::InvalidArgument, "Invalid scan limit");
  std::lock_guard lock(state_->mutex);
  auto listing = namespace_listing(*state_, limit);
  if (auto* error = std::get_if<JournalError>(&listing)) return *error;
  std::vector<TicketObservation> result;
  for (const auto& path : std::get<std::vector<fs::path>>(listing))
    result.push_back({path.stem().string()});
  return result;
}
JournalResult<std::size_t> Journal::maintain(std::size_t ticket_limit, std::size_t removal_budget) {
  Evidence context;
  try {
    if (!ticket_limit || ticket_limit > max_tickets || !removal_budget ||
        removal_budget > max_tickets)
      return fail(JournalErrorCode::InvalidArgument, "Invalid maintenance budget");
    std::lock_guard lock(state_->mutex);
    // Confirms a previous uncertain unlink before any new dependent maintenance.
    auto barrier = persistence::sync_directory(state_->root);
    if (auto* error = std::get_if<persistence::FileError>(&barrier)) return from_io(*error);
    auto listing = namespace_listing(*state_, max_tickets);
    if (auto* error = std::get_if<JournalError>(&listing)) return *error;
    auto paths = std::get<std::vector<fs::path>>(std::move(listing));
    auto next = std::upper_bound(paths.begin(), paths.end(), state_->maintenance_cursor,
                                 [](const std::string& cursor, const fs::path& path) {
                                   return cursor < path.filename().string();
                                 });
    std::rotate(paths.begin(), next, paths.end());
    std::size_t removed = 0, examined = 0;
    for (const auto& path : paths) {
      if (examined++ == ticket_limit || removed == removal_budget) break;
      state_->maintenance_cursor = path.filename().string();
      const auto id = path.stem().string();
      context = {id, {}, Persistence::Unknown};
      auto loaded = load(*state_, id);
      if (auto* error = std::get_if<JournalError>(&loaded)) return *error;
      if (!std::get<TicketHistory>(loaded).closed) continue;
      // Whole-file unlink is atomic: after interruption, absent or intact Closed.
      // Invalidate all handles before a possibly successful namespace mutation.
      state_->tickets[id].valid = false;
      auto erased = persistence::remove_file_durable(path);
      if (auto* error = std::get_if<persistence::FileError>(&erased))
        return from_io(*error, context);
      state_->tickets.erase(id);
      ++removed;
    }
    return removed;
  } catch (...) {
    throw JournalFatal{std::move(context), std::current_exception()};
  }
}
} // namespace folio::recovery
