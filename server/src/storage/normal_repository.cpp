#include <folio/persistence/persistence.hpp>
#include "runtime/invariant_error.hpp"
#include "storage/normal_repository.hpp"
#include <folio/io/filesystem.hpp>
#include <folio/io/handle.hpp>
#include <limits>
#include <iomanip>
#include <locale>
#include <sstream>

#include "storage/codec.hpp"
#include "storage/normal_repository_test_hooks.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <exception>
#include <iterator>
#include <set>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace folio::core::storage {
::folio::core::Result<std::string, StorageError>
normal_record_filename(RecordType type, const core::Id& id, core::Timestamp created) {
  using namespace std::chrono;
  const char* extension;
  switch (type) {
  case RecordType::Log:
  case RecordType::Document:
    extension = ".md";
    break;
  case RecordType::Todo:
    extension = ".toml";
    break;
  default:
    return StorageError{StorageErrorCode::InvalidRecordType, {}, "Invalid entry type", {}, false};
  }
  const auto whole_seconds = floor<seconds>(created);
  const auto day = floor<days>(whole_seconds);
  const year_month_day date{day};
  const auto year = static_cast<int>(date.year());
  if (!date.ok() || year < 0 || year > 9999) {
    return StorageError{StorageErrorCode::InvalidTimestamp,
                        {},
                        "Creation year is outside 0000 through 9999",
                        {},
                        false};
  }
  const hh_mm_ss time{whole_seconds - day};
  std::ostringstream output;
  output.imbue(std::locale::classic());
  output << std::setfill('0') << std::setw(4) << year << '-' << std::setw(2)
         << static_cast<unsigned>(date.month()) << '-' << std::setw(2)
         << static_cast<unsigned>(date.day()) << '_' << std::setw(2) << time.hours().count()
         << std::setw(2) << time.minutes().count() << std::setw(2) << time.seconds().count() << '_'
         << id.to_string() << extension;
  return output.str();
}

internal::RepositoryTestHooks internal::repository_test_hooks;
struct NormalRepository::PublishedRecord::State {
  const NormalRepository* owner;
  RecordType type;
  std::variant<core::Document::Snapshot, core::Todo::Snapshot> snapshot;
  std::filesystem::path source_path;
  std::filesystem::path destination_path;
  std::optional<core::Id> source_directory;
  application::Revision revision;
  RepositoryMutationEvidence evidence;
  enum class Progress { Published, Removed, Synchronized, Failed };
  Progress progress = Progress::Published;
};
RecordType NormalRepository::PublishedRecord::type() const {
  return state_->type;
}
const core::Id& NormalRepository::PublishedRecord::id() const {
  return std::visit([](const auto& value) -> const core::Id& { return value.common.id; },
                    state_->snapshot);
}
std::optional<core::Id> NormalRepository::PublishedRecord::source() const {
  return state_->source_directory;
}
std::optional<core::Id> NormalRepository::PublishedRecord::destination() const {
  return std::visit([](const auto& value) { return value.directory_id; }, state_->snapshot);
}
const RepositoryMutationEvidence& NormalRepository::PublishedRecord::evidence() const {
  return state_->evidence;
}

namespace {

namespace fs = std::filesystem;
namespace codec = ::folio::core::storage::codec;

StorageResult<std::monostate> write_entry_file(const fs::path& path, std::string_view bytes,
                                               bool create_only, bool& changed,
                                               PersistenceObservation& observation,
                                               const core::Id* staging_identity = nullptr) {
  observation = PersistenceObservation::Unknown;
  try {
    auto result =
        internal::repository_test_hooks.write
            ? internal::repository_test_hooks.write(path, bytes, create_only)
            : ([&]() -> StorageResult<std::monostate> {
                auto written =
                    create_only
                        ? (staging_identity ? persistence::create_file_atomic_owned(
                                                  path, bytes, *staging_identity)
                                            : persistence::create_file_atomic(path, bytes))
                        : (staging_identity ? persistence::replace_file_atomic_owned(
                                                  path, bytes, *staging_identity)
                                            : persistence::replace_file_atomic(path, bytes));
                if (auto* error = std::get_if<persistence::FileError>(&written)) return *error;
                return std::monostate{};
              })();
    const auto* problem = std::get_if<persistence::FileError>(&result);
    if (std::holds_alternative<std::monostate>(result) ||
        (problem && problem->replacement_completed))
      changed = true;
    if (std::holds_alternative<std::monostate>(result))
      observation = PersistenceObservation::DurabilityConfirmed;
    else if (problem)
      observation = problem->durability_confirmed
                        ? PersistenceObservation::DurabilityConfirmed
                        : (problem->replacement_completed ? PersistenceObservation::Published
                                                          : PersistenceObservation::NotCompleted);
    return result;
  } catch (...) {
    // An unexpected exception escaping the writer cannot certify no publication.
    changed = true;
    throw;
  }
}

StorageError fail(StorageErrorCode code, const fs::path& path, std::string message,
                  std::error_code ec = {}, bool published = false) {
  return {code, path, std::move(message), ec, published};
}

StorageError codec_failure(const fs::path& path, const codec::CodecError& error) {
  return fail(StorageErrorCode::CodecError, path,
              "Invalid serialized entry at " + error.path + ": " + error.message);
}

// Propagate either diagnostic without translating its category or payload.
struct Failure {
  RepositoryError error;
  fs::path path() const {
    return std::visit([](const auto& e) { return e.path; }, error);
  }
  std::error_code system_error() const {
    return std::visit([](const auto& e) { return e.system_error; }, error);
  }
  template <class T> operator StorageResult<T>() const {
    return std::visit([](const auto& value) -> StorageResult<T> { return value; }, error);
  }
};
template <class T> std::optional<Failure> failure(const StorageResult<T>& result) {
  if (auto* error = std::get_if<StorageError>(&result)) return Failure{*error};
  if (auto* error = std::get_if<persistence::FileError>(&result)) return Failure{*error};
  return std::nullopt;
}
template <class T> std::optional<Failure> failure(const core::Result<T, StorageError>& result) {
  if (auto* error = std::get_if<StorageError>(&result)) return Failure{*error};
  return std::nullopt;
}
persistence::FileError fail(persistence::FileErrorCode code, const fs::path& path,
                            std::string message, std::error_code ec = {}, bool published = false) {
  return {code, path, std::move(message), ec, published};
}

fs::path module_name(RecordType type) {
  switch (type) {
  case RecordType::Log:
    return "logs";
  case RecordType::Document:
    return "documents";
  case RecordType::Todo:
    return "todos";
  }
  return {};
}

RecordType record_type(DirectoryKind kind) {
  return kind == DirectoryKind::Document ? RecordType::Document : RecordType::Todo;
}

bool valid_kind(DirectoryKind kind) {
  return kind == DirectoryKind::Document || kind == DirectoryKind::Todo;
}

bool valid_type(RecordType type) {
  return type == RecordType::Log || type == RecordType::Document || type == RecordType::Todo;
}

bool under(const fs::path& root, const fs::path& child) {
  auto a = root.begin();
  auto b = child.begin();
  for (; a != root.end(); ++a, ++b) {
    if (b == child.end() || *a != *b) return false;
  }
  return true;
}

bool has_nul(const fs::path& path) {
  return path.native().find(fs::path::value_type{}) != fs::path::string_type::npos;
}

// Check each existing component from the configured root downward. An
// existing alias in the system's temporary-directory ancestry is outside
// the repository boundary; a symlink at or below the root is rejected.
StorageResult<std::monostate> safe_path(const fs::path& root, const fs::path& path,
                                        bool allow_missing = false) {
  if (!root.is_absolute() || has_nul(root) || path.empty() || has_nul(path) ||
      !path.is_absolute() || !under(root.lexically_normal(), path.lexically_normal()) ||
      path != path.lexically_normal()) {
    return fail(persistence::FileErrorCode::InvalidPath, path,
                "Path escapes the Normal repository");
  }
  fs::path current = root;
  const auto relative = path.lexically_relative(root);
  auto check = [&](const fs::path& component) -> StorageResult<std::monostate> {
    const auto current_path = component;
    std::error_code ec;
    const auto status = fs::symlink_status(current_path, ec);
    if (ec == std::errc::no_such_file_or_directory) {
      if (allow_missing) return std::monostate{};
      return fail(persistence::FileErrorCode::IoError, current_path, "Path does not exist", ec);
    }
    if (ec)
      return fail(persistence::FileErrorCode::IoError, current_path, "Could not inspect path", ec);
    if (fs::is_symlink(status)) {
      return fail(persistence::FileErrorCode::InvalidPath, current_path,
                  "Symlink in repository path");
    }
    return std::monostate{};
  };
  if (auto checked = check(current); failure(checked)) return *failure(checked);
  for (const auto& part : relative) {
    current /= part;
    if (auto checked = check(current); failure(checked)) return *failure(checked);
  }
  return std::monostate{};
}

StorageResult<std::monostate> ensure_directory(const fs::path& root, const fs::path& path) {
  if (auto checked = safe_path(root, path, true); failure(checked)) return *failure(checked);
  std::error_code ec;
  fs::create_directories(path, ec);
  if (ec) return fail(persistence::FileErrorCode::IoError, path, "Could not create directory", ec);
  if (auto checked = safe_path(root, path); failure(checked)) return *failure(checked);
  if (!fs::is_directory(path, ec) || ec) {
    return fail(persistence::FileErrorCode::InvalidPath, path, "Expected a directory", ec);
  }
  return std::monostate{};
}

StorageResult<std::string> read_text(const fs::path& root, const fs::path& path) {
  if (auto checked = safe_path(root, path); failure(checked)) return *failure(checked);
  std::error_code ec;
  if (!fs::is_regular_file(path, ec) || ec) {
    return fail(persistence::FileErrorCode::InvalidPath, path, "Expected a regular file", ec);
  }
  auto bytes = io::read_file(path, std::numeric_limits<std::size_t>::max());
  if (auto* problem = std::get_if<io::ReadError>(&bytes)) {
    return fail(persistence::FileErrorCode::IoError, path, problem->message, problem->system_error);
  }
  return std::get<std::string>(std::move(bytes));
}

template <class Snapshot>
StorageResult<std::string> encode(const Snapshot& snapshot, const fs::path& path) {
  try {
    if (internal::repository_test_hooks.before_encode)
      internal::repository_test_hooks.before_encode();
    if constexpr (std::is_same_v<Snapshot, core::Log::Snapshot> ||
                  std::is_same_v<Snapshot, core::Document::Snapshot>) {
      auto encoded = codec::serialize_markdown(snapshot);
      if (auto* problem = std::get_if<codec::CodecError>(&encoded)) {
        return codec_failure(path, *problem);
      }
      return std::get<std::string>(std::move(encoded));
    } else {
      auto encoded = codec::serialize_toml(codec::to_toml(snapshot));
      if (auto* problem = std::get_if<codec::CodecError>(&encoded)) {
        return codec_failure(path, *problem);
      }
      return std::get<std::string>(std::move(encoded));
    }
  } catch (const std::invalid_argument& exception) {
    return fail(StorageErrorCode::CodecError, path, exception.what());
  }
}

template <class Snapshot>
StorageResult<Snapshot> decode(std::string_view text, const fs::path& path,
                               std::optional<DirectoryKind> trusted_legacy_kind = std::nullopt,
                               codec::EntryCompatibility* compatibility = nullptr) {
  if constexpr (std::is_same_v<Snapshot, core::Log::Snapshot>) {
    auto decoded = codec::log_snapshot_from_markdown(text);
    if (auto* problem = std::get_if<codec::CodecError>(&decoded)) {
      return codec_failure(path, *problem);
    }
    auto entry =
        std::get<folio::core::Annotated<Snapshot, codec::EntryCompatibility>>(std::move(decoded));
    if (compatibility) *compatibility = std::move(entry.annotation);
    return std::move(entry.value);
  } else if constexpr (std::is_same_v<Snapshot, core::Document::Snapshot>) {
    auto decoded = codec::document_snapshot_from_markdown(text);
    if (auto* problem = std::get_if<codec::CodecError>(&decoded)) {
      return codec_failure(path, *problem);
    }
    auto entry =
        std::get<folio::core::Annotated<Snapshot, codec::EntryCompatibility>>(std::move(decoded));
    if (compatibility) *compatibility = std::move(entry.annotation);
    return std::move(entry.value);
  } else {
    auto parsed = codec::parse_toml(text);
    if (auto* problem = std::get_if<codec::CodecError>(&parsed)) {
      return codec_failure(path, *problem);
    }
    if constexpr (std::is_same_v<Snapshot, core::Todo::Snapshot>) {
      auto decoded = codec::todo_snapshot_from_toml(std::get<toml::table>(parsed));
      if (auto* problem = std::get_if<codec::CodecError>(&decoded)) {
        return codec_failure(path, *problem);
      }
      auto entry =
          std::get<folio::core::Annotated<Snapshot, codec::EntryCompatibility>>(std::move(decoded));
      if (compatibility) *compatibility = std::move(entry.annotation);
      return std::move(entry.value);
    } else {
      auto decoded =
          codec::directory_snapshot_from_toml(std::get<toml::table>(parsed), trusted_legacy_kind);
      if (auto* problem = std::get_if<codec::CodecError>(&decoded)) {
        return codec_failure(path, *problem);
      }
      auto entry =
          std::get<folio::core::Annotated<Snapshot, codec::EntryCompatibility>>(std::move(decoded));
      if (compatibility) *compatibility = std::move(entry.annotation);
      return std::move(entry.value);
    }
  }
}

template <class Snapshot>
StorageResult<std::string> checked_encoding(const Snapshot& snapshot, const fs::path& path) {
  if constexpr (!std::is_same_v<Snapshot, core::Directory::Snapshot>) {
    if (snapshot.common.privacy != core::Privacy::Normal) {
      return fail(persistence::FileErrorCode::InvalidPath, path,
                  "Normal repository accepts only Normal privacy");
    }
  }
  auto encoded = encode(snapshot, path);
  if (failure(encoded)) return *failure(encoded);
  auto decoded = decode<Snapshot>(std::get<std::string>(encoded), path);
  if (failure(decoded)) return *failure(decoded);
  return encoded;
}

StorageResult<std::string> filename(RecordType type, const core::Id& id,
                                    const core::TimestampContext& created) {
  auto named = normal_record_filename(type, id, created.timestamp);
  if (auto problem = failure(named)) return *problem;
  return std::get<std::string>(named);
}

struct Match {
  RecordType type;
  fs::path path;
};

template <class Snapshot>
StorageResult<Snapshot>
load_at(const fs::path& root, RecordType type, const fs::path& path, bool require_writable = false,
        codec::EntryCompatibility* assessment = nullptr, application::Revision* revision = nullptr);

StorageResult<core::Directory::Snapshot>
load_directory_at(const fs::path& root, DirectoryKind kind, const core::Id& id,
                  bool require_writable = false, codec::EntryCompatibility* assessment = nullptr,
                  application::Revision* revision = nullptr);

StorageResult<core::Id> checked_entry_id(const fs::path& root, RecordType type,
                                         const fs::path& path);

StorageResult<std::vector<Match>> scan_for_id(const fs::path& root, const core::Id& id) {
  std::vector<Match> matches;
  std::set<std::string> seen_ids;
  for (auto type : {RecordType::Log, RecordType::Document, RecordType::Todo}) {
    const auto base = root / module_name(type);
    if (auto checked = safe_path(root, base, true); failure(checked)) return *failure(checked);
    std::error_code ec;
    if (!fs::exists(base, ec)) {
      if (ec)
        return fail(persistence::FileErrorCode::IoError, base, "Could not inspect module", ec);
      continue;
    }
    if (!fs::is_directory(base, ec) || ec) {
      return fail(persistence::FileErrorCode::InvalidPath, base, "Module path is not a directory",
                  ec);
    }
    auto visit = [&](const fs::path& folder) -> StorageResult<std::monostate> {
      fs::directory_iterator item{folder, ec};
      const fs::directory_iterator end;
      while (!ec && item != end) {
        const auto candidate = item->path();
        if (auto checked = safe_path(root, candidate); failure(checked)) return *failure(checked);
        const auto status = item->symlink_status(ec);
        if (ec) break;
        const auto extension = type == RecordType::Todo ? ".toml" : ".md";
        if (fs::is_regular_file(status) && candidate.extension() == extension &&
            candidate.filename() != ".folio-dir.toml") {
          auto stored_id = checked_entry_id(root, type, candidate);
          if (failure(stored_id)) return *failure(stored_id);
          const auto& value = std::get<core::Id>(stored_id);
          if (!seen_ids.insert(value.to_string()).second) {
            return fail(StorageErrorCode::DuplicateId, candidate,
                        "Stored entry UUID occurs in more than one formal file");
          }
          if (value == id) {
            matches.push_back({type, candidate});
          }
        } else if (type == RecordType::Log && fs::is_directory(status)) {
          return fail(StorageErrorCode::InvalidLayout, candidate,
                      "Unexpected folder in flat Log module");
        }
        item.increment(ec);
      }
      if (ec) return fail(persistence::FileErrorCode::IoError, folder, "Could not scan module", ec);
      return std::monostate{};
    };
    if (auto checked = visit(base); failure(checked)) return *failure(checked);
    if (type == RecordType::Log) continue;
    fs::directory_iterator item{base, ec};
    const fs::directory_iterator end;
    while (!ec && item != end) {
      const auto folder = item->path();
      if (auto checked = safe_path(root, folder); failure(checked)) return *failure(checked);
      if (item->is_directory(ec)) {
        if (ec) break;
        const auto folder_id = core::Id::parse(folder.filename().string());
        if (folder_id && folder_id->to_string() == folder.filename().string()) {
          auto metadata = load_directory_at(
              root, type == RecordType::Document ? DirectoryKind::Document : DirectoryKind::Todo,
              *folder_id);
          if (failure(metadata)) return *failure(metadata);
          if (auto checked = visit(folder); failure(checked)) return *failure(checked);
        } else {
          return fail(StorageErrorCode::InvalidLayout, folder,
                      "Unexpected folder in managed module");
        }
      }
      item.increment(ec);
    }
    if (ec)
      return fail(persistence::FileErrorCode::IoError, base, "Could not scan directories", ec);
  }
  return matches;
}

StorageResult<fs::path> locate(const fs::path& root, RecordType type, const core::Id& id) {
  if (!valid_type(type)) {
    return fail(StorageErrorCode::InvalidRecordType, root, "Invalid entry type");
  }
  auto found = scan_for_id(root, id);
  if (failure(found)) return *failure(found);
  const auto& matches = std::get<std::vector<Match>>(found);
  if (matches.empty()) {
    return fail(persistence::FileErrorCode::IoError, root, "Entry ID was not found",
                std::make_error_code(std::errc::no_such_file_or_directory));
  }
  if (matches.size() != 1 || matches.front().type != type) {
    return fail(StorageErrorCode::DuplicateId, root,
                "Entry ID conflicts with another path or type");
  }
  return matches.front().path;
}

StorageResult<std::monostate> unique_id(const fs::path& root, const core::Id& id) {
  auto found = scan_for_id(root, id);
  if (failure(found)) return *failure(found);
  if (!std::get<std::vector<Match>>(found).empty()) {
    return fail(StorageErrorCode::DuplicateId, root, "Entry ID already exists");
  }
  for (auto type : {RecordType::Document, RecordType::Todo}) {
    const auto folder = root / module_name(type) / id.to_string();
    if (auto checked = safe_path(root, folder, true); failure(checked)) return *failure(checked);
    std::error_code ec;
    if (fs::exists(folder, ec)) {
      return fail(StorageErrorCode::DuplicateId, folder, "ID already names a Directory");
    }
    if (ec)
      return fail(persistence::FileErrorCode::IoError, folder, "Could not inspect Directory ID",
                  ec);
  }
  return std::monostate{};
}

StorageResult<core::Directory::Snapshot> load_directory_at(const fs::path& root, DirectoryKind kind,
                                                           const core::Id& id,
                                                           bool require_writable,
                                                           codec::EntryCompatibility* assessment,
                                                           application::Revision* revision) {
  const auto folder = root / module_name(record_type(kind)) / id.to_string();
  if (auto checked = safe_path(root, folder); failure(checked)) return *failure(checked);
  std::error_code ec;
  if (!fs::is_directory(folder, ec) || ec) {
    return fail(persistence::FileErrorCode::InvalidPath, folder, "Directory folder is missing", ec);
  }
  const auto metadata = folder / ".folio-dir.toml";
  auto text = read_text(root, metadata);
  if (failure(text)) return *failure(text);
  codec::EntryCompatibility compatibility;
  auto snapshot = decode<core::Directory::Snapshot>(
      std::get<std::string>(text), metadata, kind,
      (require_writable || assessment) ? &compatibility : nullptr);
  if (failure(snapshot)) return *failure(snapshot);
  if (assessment) *assessment = compatibility;
  if (require_writable && !compatibility.writable())
    return fail(StorageErrorCode::WriteProtected, metadata,
                "Entry contains unrecognized fields: " + *compatibility.unknown_field);
  if (std::get<core::Directory::Snapshot>(snapshot).id != id) {
    return fail(StorageErrorCode::IdentityMismatch, metadata,
                "Directory metadata ID does not match its folder");
  }
  if (std::get<core::Directory::Snapshot>(snapshot).kind != kind) {
    return fail(StorageErrorCode::IdentityMismatch, metadata,
                "Directory metadata kind does not match its module");
  }
  if (revision) *revision = application::entry_revision("directory", std::get<std::string>(text));
  return snapshot;
}

template <class Snapshot>
StorageResult<Snapshot> load_at(const fs::path& root, RecordType type, const fs::path& path,
                                bool require_writable, codec::EntryCompatibility* assessment,
                                application::Revision* revision) {
  const auto extension = type == RecordType::Todo ? ".toml" : ".md";
  if (path.extension() != extension || path.filename() == ".folio-dir.toml") {
    return fail(persistence::FileErrorCode::InvalidPath, path, "Path is not a formal entry file");
  }
  auto text = read_text(root, path);
  if (failure(text)) return *failure(text);
  codec::EntryCompatibility compatibility;
  auto snapshot = decode<Snapshot>(std::get<std::string>(text), path, std::nullopt,
                                   (require_writable || assessment) ? &compatibility : nullptr);
  if (!failure(snapshot) && require_writable && !compatibility.writable())
    return fail(StorageErrorCode::WriteProtected, path,
                "Entry contains unrecognized fields: " + *compatibility.unknown_field);
  if (failure(snapshot)) return *failure(snapshot);
  if (assessment) *assessment = compatibility;
  const auto& value = std::get<Snapshot>(snapshot);
  if (value.common.privacy != core::Privacy::Normal) {
    return fail(persistence::FileErrorCode::InvalidPath, path,
                "Non-Normal entry in Normal repository");
  }
  const auto relative = path.lexically_relative(root);
  const auto module = module_name(type);
  if (relative.begin() == relative.end() || *relative.begin() != module) {
    return fail(persistence::FileErrorCode::InvalidPath, path, "Entry is outside its module");
  }
  if constexpr (std::is_same_v<Snapshot, core::Log::Snapshot>) {
    if (path.parent_path() != root / module) {
      return fail(persistence::FileErrorCode::InvalidPath, path, "Logs must be flat");
    }
  } else {
    const auto& directory_id = value.directory_id;
    const auto expected_parent =
        directory_id ? root / module / directory_id->to_string() : root / module;
    if (path.parent_path() != expected_parent) {
      return fail(StorageErrorCode::IdentityMismatch, path,
                  "Entry directory reference does not match its physical folder");
    }
    if (directory_id) {
      auto directory = load_directory_at(
          root, type == RecordType::Document ? DirectoryKind::Document : DirectoryKind::Todo,
          *directory_id);
      if (failure(directory)) return *failure(directory);
    }
  }
  if (revision)
    *revision = application::entry_revision(module_name(type).generic_string(),
                                            std::get<std::string>(text));
  return snapshot;
}

StorageResult<core::Id> checked_entry_id(const fs::path& root, RecordType type,
                                         const fs::path& path) {
  switch (type) {
  case RecordType::Log: {
    auto loaded = load_at<core::Log::Snapshot>(root, type, path);
    if (failure(loaded)) return *failure(loaded);
    return std::get<core::Log::Snapshot>(loaded).common.id;
  }
  case RecordType::Document: {
    auto loaded = load_at<core::Document::Snapshot>(root, type, path);
    if (failure(loaded)) return *failure(loaded);
    return std::get<core::Document::Snapshot>(loaded).common.id;
  }
  case RecordType::Todo: {
    auto loaded = load_at<core::Todo::Snapshot>(root, type, path);
    if (failure(loaded)) return *failure(loaded);
    return std::get<core::Todo::Snapshot>(loaded).common.id;
  }
  }
  return fail(StorageErrorCode::InvalidRecordType, path, "Invalid entry type");
}

StorageResult<fs::path> exact_entry_path(const fs::path& root, RecordType type,
                                         const fs::path& relative_path) {
  if (!valid_type(type)) {
    return fail(StorageErrorCode::InvalidRecordType, relative_path, "Invalid entry type");
  }
  if (relative_path.empty() || relative_path.is_absolute() ||
      relative_path != relative_path.lexically_normal() || relative_path.filename().empty()) {
    return fail(persistence::FileErrorCode::InvalidPath, relative_path,
                "Expected a safe relative locator");
  }
  std::vector<fs::path> parts;
  for (const auto& component : relative_path) {
    if (component == "." || component == "..") {
      return fail(persistence::FileErrorCode::InvalidPath, relative_path,
                  "Locator contains traversal");
    }
    parts.push_back(component);
  }
  if (parts.size() < 2 || parts[0] != module_name(type) ||
      (type == RecordType::Log ? parts.size() != 2 : parts.size() > 3)) {
    return fail(persistence::FileErrorCode::InvalidPath, relative_path,
                "Locator does not follow the entry module layout");
  }
  if (parts.size() == 3) {
    const auto folder_id = core::Id::parse(parts[1].string());
    if (!folder_id || folder_id->to_string() != parts[1].string()) {
      return fail(persistence::FileErrorCode::InvalidPath, relative_path,
                  "Locator Directory folder is not a canonical UUID");
    }
  }
  const auto extension = type == RecordType::Todo ? ".toml" : ".md";
  if (relative_path.extension() != extension || relative_path.filename() == ".folio-dir.toml") {
    return fail(persistence::FileErrorCode::InvalidPath, relative_path,
                "Locator is not a formal entry file");
  }
  const auto absolute = root / relative_path;
  if (auto checked = safe_path(root, absolute, true); failure(checked)) {
    return *failure(checked);
  }
  std::error_code ec;
  const auto status = fs::symlink_status(absolute, ec);
  if (ec == std::errc::no_such_file_or_directory ||
      (!ec && status.type() == fs::file_type::not_found)) {
    return fail(StorageErrorCode::StaleLocator, relative_path, "Entry locator no longer exists",
                ec);
  }
  if (ec)
    return fail(persistence::FileErrorCode::IoError, relative_path,
                "Could not inspect entry locator", ec);
  if (!fs::is_regular_file(status)) {
    return fail(persistence::FileErrorCode::InvalidPath, relative_path,
                "Entry locator is not a regular file");
  }
  return absolute;
}

StorageResult<fs::path> resolve_entry_path(const fs::path& root, RecordType type,
                                           const core::Id& id,
                                           const std::optional<fs::path>& relative_path) {
  return relative_path ? exact_entry_path(root, type, *relative_path) : locate(root, type, id);
}

template <class Snapshot>
StorageResult<Snapshot> load_by_id(const fs::path& root, RecordType type, const core::Id& id,
                                   const std::optional<fs::path>& relative_path,
                                   application::Revision* revision = nullptr) {
  auto path = resolve_entry_path(root, type, id, relative_path);
  if (failure(path)) return *failure(path);
  auto loaded = load_at<Snapshot>(root, type, std::get<fs::path>(path), false, nullptr, revision);
  if (failure(loaded)) {
    const auto problem = *failure(loaded);
    if (relative_path && problem.path() == std::get<fs::path>(path) &&
        problem.system_error() == std::errc::no_such_file_or_directory) {
      return fail(StorageErrorCode::StaleLocator, *relative_path, "Entry locator no longer exists",
                  problem.system_error());
    }
    return problem;
  }
  if (std::get<Snapshot>(loaded).common.id != id) {
    return fail(relative_path ? StorageErrorCode::StaleLocator : StorageErrorCode::IdentityMismatch,
                relative_path ? *relative_path : std::get<fs::path>(path),
                "Stored entry ID differs from requested ID");
  }
  return loaded;
}

// Track publication/partial changes before subsequent steps can throw. Return a
// classified error without knowing whether a Catalog or Coordinator exists.
template <class Callback, class Operation>
::folio::core::Result<std::monostate, RepositoryMutationError>
run_mutation(const fs::path& root, const Callback& callback, Operation operation,
             RepositoryMutationEvidence* retained = nullptr) {
  bool changed = retained && retained->destination != PersistenceObservation::NotAttempted;
  bool callback_invoked = false;
  RepositoryMutationEvidence local_evidence;
  auto& evidence = retained ? *retained : local_evidence;
  auto result = [&]() -> StorageResult<std::monostate> {
    try {
      return operation(changed, callback_invoked, evidence);
    } catch (application::internal::InvariantError& defect) {
      RepositoryMutationError observed{
          defect.catalog_synchronization
              ? MutationFailureStage::CatalogSynchronizationFailed
              : (changed ? MutationFailureStage::AuthoritativeStateMayHaveChanged
                         : MutationFailureStage::BeforeAuthoritativeChange),
          fail(StorageErrorCode::OperationFailure, root, "Fatal invariant defect"), evidence};
      if (!defect.persistence)
        defect.persistence = observed;
      else {
        defect.persistence->evidence = evidence;
        if (const auto* storage = std::get_if<StorageError>(&defect.persistence->cause);
            storage && storage->code == StorageErrorCode::PostPersistFailure)
          defect.persistence->stage = MutationFailureStage::CatalogSynchronizationFailed;
      }
      if (callback) {
        try {
          (void)callback(std::cref(observed));
        } catch (...) {
        } // Preserve the original fatal defect and progress evidence.
      }
      throw;
    } catch (const std::exception& exception) {
      RepositoryMutationError observed{
          changed ? MutationFailureStage::AuthoritativeStateMayHaveChanged
                  : MutationFailureStage::BeforeAuthoritativeChange,
          fail(StorageErrorCode::OperationFailure, root, exception.what()), evidence};
      if (callback) {
        try {
          (void)callback(std::cref(observed));
        } catch (...) {
        }
      }
      application::internal::InvariantError defect(exception.what());
      defect.persistence = std::move(observed);
      throw defect;
    } catch (...) {
      RepositoryMutationError observed{
          changed ? MutationFailureStage::AuthoritativeStateMayHaveChanged
                  : MutationFailureStage::BeforeAuthoritativeChange,
          fail(StorageErrorCode::OperationFailure, root, "Unexpected exception"), evidence};
      if (callback) {
        try {
          (void)callback(std::cref(observed));
        } catch (...) {
        }
      }
      application::internal::InvariantError defect("Unexpected exception");
      defect.persistence = std::move(observed);
      throw defect;
    }
  }();
  if (auto problem = failure(result)) {
    const auto* storage = std::get_if<StorageError>(&problem->error);
    const bool published =
        std::visit([](const auto& error) { return error.replacement_completed; }, problem->error);
    const auto stage =
        storage && storage->code == StorageErrorCode::PostPersistFailure
            ? MutationFailureStage::CatalogSynchronizationFailed
            : (changed || published ? MutationFailureStage::AuthoritativeStateMayHaveChanged
                                    : MutationFailureStage::BeforeAuthoritativeChange);
    RepositoryMutationError error{stage, std::move(problem->error), evidence};
    if (callback && !callback_invoked) {
      // The original operation diagnostic wins over any notification failure.
      try {
        (void)callback(std::cref(error));
      } catch (...) {
      }
    }
    return error;
  }
  return std::monostate{};
}

// Repository stays independent of Catalog ownership. Projection and callback
// errors are reported separately from failed persistence; saved data is retained.
template <class Snapshot, class Callback>
StorageResult<std::monostate> notify_persisted(const Snapshot& snapshot, const fs::path& root,
                                               const fs::path& path, const Callback& callback,
                                               bool& callback_invoked,
                                               std::optional<application::Revision> revision = {}) {
  if (!callback) return std::monostate{};
  try {
    if (internal::repository_test_hooks.before_projection)
      internal::repository_test_hooks.before_projection();
    auto metadata = metadata_from(snapshot, path.lexically_relative(root));
    if constexpr (std::is_same_v<Snapshot, core::Directory::Snapshot>)
      metadata.revision = revision;
    else
      std::visit([&](auto& item) { item.revision = revision; }, metadata);
    auto notify = [&]() -> core::Result<std::monostate, StorageError> {
      if constexpr (std::is_same_v<Snapshot, core::Directory::Snapshot>) {
        callback_invoked = true;
        return callback(std::cref(metadata));
      } else {
        using Metadata = std::conditional_t<
            std::is_same_v<Snapshot, core::Log::Snapshot>, LogMetadata,
            std::conditional_t<std::is_same_v<Snapshot, core::Document::Snapshot>, DocumentMetadata,
                               TodoMetadata>>;
        callback_invoked = true;
        return callback(std::cref(std::get<Metadata>(metadata)));
      }
    };
    auto notified = notify();
    if (const auto* problem = std::get_if<StorageError>(&notified))
      return fail(
          StorageErrorCode::PostPersistFailure, path,
          "Authoritative data was saved, but metadata callback failed; reconciliation required: " +
              problem->message,
          problem->system_error, true);
  } catch (const application::internal::InvariantError&) {
    throw;
  } catch (const std::exception& exception) {
    application::internal::InvariantError defect(
        std::string{"Authoritative data was saved, but metadata projection/callback threw "
                    "unexpectedly: "} +
        exception.what());
    defect.persistence = RepositoryMutationError{
        MutationFailureStage::CatalogSynchronizationFailed,
        fail(StorageErrorCode::PostPersistFailure, path, defect.what(), {}, true),
        {}};
    defect.catalog_synchronization = true;
    throw defect;
  } catch (...) {
    application::internal::InvariantError defect(
        "Authoritative data was saved, but metadata projection/callback threw unexpectedly");
    defect.persistence = RepositoryMutationError{
        MutationFailureStage::CatalogSynchronizationFailed,
        fail(StorageErrorCode::PostPersistFailure, path, defect.what(), {}, true),
        {}};
    defect.catalog_synchronization = true;
    throw defect;
  }
  return std::monostate{};
}

StorageResult<std::monostate> confirm_move_directories(const fs::path& root, RecordType type,
                                                       std::optional<core::Id> source,
                                                       std::optional<core::Id> destination);

template <class Snapshot, class Callback>
StorageResult<std::monostate>
create_entry(const fs::path& root, RecordType type, const Snapshot& snapshot,
             const Callback& on_result, const CreationCheck& check_creation, bool& changed,
             bool& callback_invoked, RepositoryMutationEvidence& evidence,
             const NormalRepository::WriteProtection& protection) {
  auto name = filename(type, snapshot.common.id, snapshot.common.created);
  if (failure(name)) return *failure(name);
  fs::path parent = root / module_name(type);
  if constexpr (!std::is_same_v<Snapshot, core::Log::Snapshot>) {
    if (snapshot.directory_id) {
      auto directory = load_directory_at(
          root, type == RecordType::Document ? DirectoryKind::Document : DirectoryKind::Todo,
          *snapshot.directory_id);
      if (failure(directory)) return *failure(directory);
      parent /= snapshot.directory_id->to_string();
    }
  }
  const auto path = parent / std::get<std::string>(name);
  auto encoded = checked_encoding(snapshot, path);
  if (failure(encoded)) return *failure(encoded);
  if (check_creation) {
    auto checked = check_creation(snapshot.common.id);
    if (auto problem = failure(checked)) return *problem;
  } else {
    auto checked = unique_id(root, snapshot.common.id);
    if (auto problem = failure(checked)) return *problem;
  }
  // Standalone callers own their protection policy. Production Record creation
  // supplies the durable business guard below; empty parent directories may remain.
  if (auto checked = ensure_directory(root, parent); failure(checked)) return *failure(checked);
  std::optional<core::Id> stage;
  if (protection) {
    std::optional<core::Id> directory;
    if constexpr (!std::is_same_v<Snapshot, core::Log::Snapshot>) directory = snapshot.directory_id;
    auto confirmed = confirm_move_directories(root, type, directory, directory);
    if (failure(confirmed)) return *failure(confirmed);
    auto protected_write =
        protection({snapshot.common.id,
                    type,
                    path.lexically_relative(root),
                    {},
                    application::entry_revision(module_name(type).generic_string(),
                                                std::get<std::string>(encoded)),
                    {},
                    core::Id::generate()},
                   std::get<std::string>(encoded));
    if (failure(protected_write)) return *failure(protected_write);
    stage = std::get<core::Id>(protected_write);
  }
  auto written = write_entry_file(path, std::get<std::string>(encoded), true, changed,
                                  evidence.write, stage ? &*stage : nullptr);
  if (failure(written)) return *failure(written);
  changed = true;
  return notify_persisted(snapshot, root, path, on_result, callback_invoked,
                          application::entry_revision(module_name(type).generic_string(),
                                                      std::get<std::string>(encoded)));
}

template <class Snapshot, class Callback>
StorageResult<std::monostate>
update_record(const fs::path& root, RecordType type, const Snapshot& snapshot,
              const std::optional<fs::path>& relative_path, const Callback& on_result,
              bool& changed, bool& callback_invoked, RepositoryMutationEvidence& evidence,
              const NormalRepository::WriteProtection& protection) {
  auto path = resolve_entry_path(root, type, snapshot.common.id, relative_path);
  if (failure(path)) return *failure(path);
  const auto& destination = std::get<fs::path>(path);
  application::Revision base{};
  auto existing = load_at<Snapshot>(root, type, destination, true, nullptr, &base);
  if (failure(existing)) {
    const auto problem = *failure(existing);
    if (relative_path && problem.path() == destination &&
        problem.system_error() == std::errc::no_such_file_or_directory) {
      return fail(StorageErrorCode::StaleLocator, *relative_path, "Entry locator no longer exists",
                  problem.system_error());
    }
    return problem;
  }
  const auto& prior = std::get<Snapshot>(existing);
  if (prior.common.id != snapshot.common.id) {
    return fail(relative_path ? StorageErrorCode::StaleLocator : StorageErrorCode::IdentityMismatch,
                relative_path ? *relative_path : destination,
                "Entry locator contains a different stored UUID");
  }
  if (prior.common.created.timestamp != snapshot.common.created.timestamp ||
      prior.common.created.timezone != snapshot.common.created.timezone ||
      prior.common.created.location != snapshot.common.created.location ||
      prior.common.privacy != snapshot.common.privacy) {
    return fail(StorageErrorCode::IdentityMismatch, destination,
                "Update changed immutable entry identity, creation context, or privacy");
  }
  if constexpr (!std::is_same_v<Snapshot, core::Log::Snapshot>) {
    if (prior.directory_id != snapshot.directory_id) {
      return fail(persistence::FileErrorCode::InvalidPath, destination,
                  "Use move to change an entry's Directory");
    }
  }
  auto encoded = checked_encoding(snapshot, destination);
  if (failure(encoded)) return *failure(encoded);
  std::optional<core::Id> stage;
  if (protection) {
    std::optional<core::Id> directory;
    if constexpr (!std::is_same_v<Snapshot, core::Log::Snapshot>) directory = snapshot.directory_id;
    auto confirmed = confirm_move_directories(root, type, directory, directory);
    if (failure(confirmed)) return *failure(confirmed);
    auto protected_write =
        protection({snapshot.common.id,
                    type,
                    destination.lexically_relative(root),
                    base,
                    application::entry_revision(module_name(type).generic_string(),
                                                std::get<std::string>(encoded)),
                    {},
                    core::Id::generate()},
                   std::get<std::string>(encoded));
    if (failure(protected_write)) return *failure(protected_write);
    stage = std::get<core::Id>(protected_write);
  }
  auto written = write_entry_file(destination, std::get<std::string>(encoded), false, changed,
                                  evidence.write, stage ? &*stage : nullptr);
  if (failure(written)) return *failure(written);
  changed = true;
  return notify_persisted(snapshot, root, destination, on_result, callback_invoked,
                          application::entry_revision(module_name(type).generic_string(),
                                                      std::get<std::string>(encoded)));
}

#ifndef _WIN32
StorageResult<std::monostate> sync_parent(const fs::path& path) {
  const int descriptor = open(path.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (descriptor == -1) {
    return fail(persistence::FileErrorCode::DurabilityFailure, path,
                "Could not open source directory for move sync", {errno, std::generic_category()},
                true);
  }
  int status;
  do {
    status = internal::repository_test_hooks.sync_source
                 ? (internal::repository_test_hooks.sync_source(descriptor) ? 0 : -1)
                 : fsync(descriptor);
  } while (status == -1 && errno == EINTR);
  const auto ec =
      status == -1 ? std::error_code{errno, std::generic_category()} : std::error_code{};
  close(descriptor);
  if (status == -1) {
    return fail(persistence::FileErrorCode::DurabilityFailure, path,
                "Source removal completed but directory sync failed", ec, true);
  }
  return std::monostate{};
}
#endif

// Move relies on existing Directory information instead of copying it into intent.
// Confirm both prerequisite definitions and every namespace ancestor before the
// durable responsibility can depend on them; never recreate a missing Directory.
StorageResult<std::monostate> confirm_move_directories(const fs::path& root, RecordType type,
                                                       std::optional<core::Id> source,
                                                       std::optional<core::Id> destination) {
  for (const auto& directory : {source, destination}) {
    auto parent = root / module_name(type);
    if (directory) {
      auto loaded = load_directory_at(
          root, type == RecordType::Document ? DirectoryKind::Document : DirectoryKind::Todo,
          *directory);
      if (failure(loaded)) return *failure(loaded);
      parent /= directory->to_string();
    }
    if (auto checked = safe_path(root, parent, false); failure(checked)) return *failure(checked);
    auto parents = persistence::create_directories_durable(parent);
    if (auto* error = std::get_if<persistence::FileError>(&parents)) return *error;
    if (directory) {
      auto synced = persistence::sync_regular_file(parent / ".folio-dir.toml");
      if (auto* error = std::get_if<persistence::FileError>(&synced)) return *error;
    }
  }
  return std::monostate{};
}

template <class Snapshot>
StorageResult<std::monostate>
publish_destination(const NormalRepository* owner, const fs::path& root, RecordType type,
                    const core::Id& id, std::optional<core::Id> directory_id,
                    core::TimestampContext modified, const std::optional<fs::path>& relative_path,
                    bool& changed, RepositoryMutationEvidence& evidence,
                    std::shared_ptr<NormalRepository::PublishedRecord::State>& receipt,
                    const NormalRepository::MoveInformation* protection) {
  auto source = resolve_entry_path(root, type, id, relative_path);
  if (failure(source)) return *failure(source);
  const auto old_path = std::get<fs::path>(source);
  application::Revision prior_revision{};
  auto loaded = load_at<Snapshot>(root, type, old_path, true, nullptr, &prior_revision);
  if (failure(loaded)) {
    const auto problem = *failure(loaded);
    if (relative_path && problem.path() == old_path &&
        problem.system_error() == std::errc::no_such_file_or_directory)
      return fail(StorageErrorCode::StaleLocator, *relative_path, "Entry locator no longer exists",
                  problem.system_error());
    return problem;
  }
  if (std::get<Snapshot>(loaded).common.id != id)
    return fail(relative_path ? StorageErrorCode::StaleLocator : StorageErrorCode::IdentityMismatch,
                relative_path ? *relative_path : old_path,
                "Stored entry ID differs from requested ID");
  auto snapshot = std::get<Snapshot>(std::move(loaded));
  const auto source_directory = snapshot.directory_id;
  if (source_directory == directory_id) {
    receipt = std::make_shared<NormalRepository::PublishedRecord::State>(
        NormalRepository::PublishedRecord::State{owner,
                                                 type,
                                                 std::move(snapshot),
                                                 old_path,
                                                 old_path,
                                                 source_directory,
                                                 prior_revision,
                                                 {}});
    return std::monostate{};
  }
  fs::path parent = root / module_name(type);
  if (directory_id) {
    auto directory = load_directory_at(
        root, type == RecordType::Document ? DirectoryKind::Document : DirectoryKind::Todo,
        *directory_id);
    if (failure(directory)) return *failure(directory);
    parent /= directory_id->to_string();
  }
  snapshot.directory_id = directory_id;
  snapshot.common.modified = std::move(modified);
  const auto destination = parent / old_path.filename();
  auto encoded = checked_encoding(snapshot, destination);
  if (failure(encoded)) return *failure(encoded);
  if (auto checked = safe_path(root, destination, true); failure(checked)) return *failure(checked);
  if (protection &&
      (protection->id != id || protection->type != type || protection->source != source_directory ||
       protection->destination != directory_id ||
       protection->source_path != old_path.lexically_relative(root) ||
       protection->destination_path != destination.lexically_relative(root) ||
       protection->source_revision != prior_revision ||
       (protection->expected && *protection->expected != prior_revision) ||
       protection->destination_revision !=
           application::entry_revision(module_name(type).generic_string(),
                                       std::get<std::string>(encoded))))
    return fail(StorageErrorCode::IdentityMismatch, old_path,
                "Move no longer matches its durable authorization base");
  // Allocate all receipt state before publication, so allocation failure cannot
  // lose knowledge of a completed authoritative step.
  receipt = std::make_shared<NormalRepository::PublishedRecord::State>(
      NormalRepository::PublishedRecord::State{
          owner,
          type,
          std::move(snapshot),
          old_path,
          destination,
          source_directory,
          application::entry_revision(module_name(type).generic_string(),
                                      std::get<std::string>(encoded)),
          {}});
  // Business IR orders source removal separately. Recovery remains deferred.
  auto created =
      write_entry_file(destination, std::get<std::string>(encoded), true, changed,
                       evidence.destination, protection ? &protection->staging_identity : nullptr);
  if (failure(created)) return *failure(created);
  changed = true;
  receipt->evidence = evidence;
  return std::monostate{};
}

} // namespace

NormalRepository::NormalRepository(fs::path normal_root) : root_(std::move(normal_root)) {}

::folio::core::Result<std::monostate, RepositoryMutationError> NormalRepository::create_log(
    const core::Log::Snapshot& snapshot, const MutationResultCallback<LogMetadata>& on_result,
    const CreationCheck& check_creation, const WriteProtection& protection) {
  return run_mutation(root_, on_result,
                      [&](bool& changed, bool& callback_invoked,
                          RepositoryMutationEvidence& evidence) -> StorageResult<std::monostate> {
                        return create_entry(root_, RecordType::Log, snapshot, on_result,
                                            check_creation, changed, callback_invoked, evidence,
                                            protection);
                      });
}
::folio::core::Result<std::monostate, RepositoryMutationError>
NormalRepository::create_document(const core::Document::Snapshot& snapshot,
                                  const MutationResultCallback<DocumentMetadata>& on_result,
                                  const CreationCheck& check_creation,
                                  const WriteProtection& protection) {
  return run_mutation(root_, on_result,
                      [&](bool& changed, bool& callback_invoked,
                          RepositoryMutationEvidence& evidence) -> StorageResult<std::monostate> {
                        return create_entry(root_, RecordType::Document, snapshot, on_result,
                                            check_creation, changed, callback_invoked, evidence,
                                            protection);
                      });
}
::folio::core::Result<std::monostate, RepositoryMutationError> NormalRepository::create_todo(
    const core::Todo::Snapshot& snapshot, const MutationResultCallback<TodoMetadata>& on_result,
    const CreationCheck& check_creation, const WriteProtection& protection) {
  return run_mutation(root_, on_result,
                      [&](bool& changed, bool& callback_invoked,
                          RepositoryMutationEvidence& evidence) -> StorageResult<std::monostate> {
                        return create_entry(root_, RecordType::Todo, snapshot, on_result,
                                            check_creation, changed, callback_invoked, evidence,
                                            protection);
                      });
}
StorageResult<core::Log::Snapshot>
NormalRepository::load_log(const core::Id& id, std::optional<fs::path> relative_path,
                           application::Revision* revision) const {
  return load_by_id<core::Log::Snapshot>(root_, RecordType::Log, id, relative_path, revision);
}
StorageResult<core::Document::Snapshot>
NormalRepository::load_document(const core::Id& id, std::optional<fs::path> relative_path,
                                application::Revision* revision) const {
  return load_by_id<core::Document::Snapshot>(root_, RecordType::Document, id, relative_path,
                                              revision);
}
StorageResult<core::Todo::Snapshot>
NormalRepository::load_todo(const core::Id& id, std::optional<fs::path> relative_path,
                            application::Revision* revision) const {
  return load_by_id<core::Todo::Snapshot>(root_, RecordType::Todo, id, relative_path, revision);
}
::folio::core::Result<std::monostate, RepositoryMutationError> NormalRepository::update_log(
    const core::Log::Snapshot& snapshot, std::optional<fs::path> relative_path,
    const MutationResultCallback<LogMetadata>& on_result, const WriteProtection& protection) {
  return run_mutation(root_, on_result,
                      [&](bool& changed, bool& callback_invoked,
                          RepositoryMutationEvidence& evidence) -> StorageResult<std::monostate> {
                        return update_record(root_, RecordType::Log, snapshot, relative_path,
                                             on_result, changed, callback_invoked, evidence,
                                             protection);
                      });
}
::folio::core::Result<std::monostate, RepositoryMutationError> NormalRepository::update_document(
    const core::Document::Snapshot& snapshot, std::optional<fs::path> relative_path,
    const MutationResultCallback<DocumentMetadata>& on_result, const WriteProtection& protection) {
  return run_mutation(root_, on_result,
                      [&](bool& changed, bool& callback_invoked,
                          RepositoryMutationEvidence& evidence) -> StorageResult<std::monostate> {
                        return update_record(root_, RecordType::Document, snapshot, relative_path,
                                             on_result, changed, callback_invoked, evidence,
                                             protection);
                      });
}
::folio::core::Result<std::monostate, RepositoryMutationError> NormalRepository::update_todo(
    const core::Todo::Snapshot& snapshot, std::optional<fs::path> relative_path,
    const MutationResultCallback<TodoMetadata>& on_result, const WriteProtection& protection) {
  return run_mutation(root_, on_result,
                      [&](bool& changed, bool& callback_invoked,
                          RepositoryMutationEvidence& evidence) -> StorageResult<std::monostate> {
                        return update_record(root_, RecordType::Todo, snapshot, relative_path,
                                             on_result, changed, callback_invoked, evidence,
                                             protection);
                      });
}

::folio::core::Result<std::monostate, RepositoryMutationError>
NormalRepository::create_directory(DirectoryKind kind, const core::Directory::Snapshot& snapshot,
                                   const MutationResultCallback<DirectoryMetadata>& on_result,
                                   const CreationCheck& check_creation,
                                   const WriteProtection& protection) {
  return run_mutation(
      root_, on_result,
      [&](bool& changed, bool& callback_invoked,
          RepositoryMutationEvidence& evidence) -> StorageResult<std::monostate> {
        if (!valid_kind(kind)) {
          return fail(StorageErrorCode::InvalidRecordType, root_, "Invalid Directory kind");
        }
        if (snapshot.kind != kind) {
          return fail(StorageErrorCode::InvalidMetadata, root_,
                      "Directory snapshot kind does not match target module");
        }
        const auto folder = root_ / module_name(record_type(kind)) / snapshot.id.to_string();
        const auto metadata = folder / ".folio-dir.toml";
        auto encoded = checked_encoding(snapshot, metadata);
        if (failure(encoded)) return *failure(encoded);
        if (check_creation) {
          auto checked = check_creation(snapshot.id);
          if (auto problem = failure(checked)) return *problem;
        } else {
          auto checked = unique_id(root_, snapshot.id);
          if (auto problem = failure(checked)) return *problem;
        }
        if (protection) {
          if (auto checked = unique_id(root_, snapshot.id); failure(checked))
            return *failure(checked);
          const auto artifact = core::Id::generate();
          const auto stage = root_ / (".directory-create-" + artifact.to_string());
          if (auto checked = safe_path(root_, stage, true); failure(checked))
            return *failure(checked);
          std::error_code stage_error;
          if (fs::exists(stage, stage_error) || stage_error)
            return fail(StorageErrorCode::InvalidLayout, stage,
                        "Directory stage allocation is unavailable");
          WriteInformation info{
              snapshot.id,
              record_type(kind),
              metadata.lexically_relative(root_),
              {},
              application::entry_revision("directory", std::get<std::string>(encoded)),
              {},
              artifact,
              true};
          auto protected_id = protection(info, std::get<std::string>(encoded));
          if (failure(protected_id)) return *failure(protected_id);
          if (std::get<core::Id>(protected_id) != artifact)
            return fail(StorageErrorCode::IdentityMismatch, metadata,
                        "Directory protection allocation mismatch");
          StorageResult<std::monostate> continued;
          try {
            continued = continue_directory_create(info, std::get<std::string>(encoded), &evidence);
          } catch (...) {
            changed = evidence.write != PersistenceObservation::NotAttempted &&
                      evidence.write != PersistenceObservation::NotCompleted;
            throw;
          }
          changed = evidence.write == PersistenceObservation::Published ||
                    evidence.write == PersistenceObservation::Unknown ||
                    evidence.write == PersistenceObservation::DurabilityConfirmed;
          if (failure(continued)) return *failure(continued);
          return notify_persisted(snapshot, root_, folder, on_result, callback_invoked,
                                  info.intended);
        }
        // Standalone native callers retain their explicit protection policy.
        if (auto checked = ensure_directory(root_, folder.parent_path()); failure(checked)) {
          return *failure(checked);
        }
        std::error_code ec;
        if (!fs::create_directory(folder, ec) || ec) {
          return fail(persistence::FileErrorCode::IoError, folder,
                      "Could not create Directory folder", ec);
        }
        changed = true;
        // Production uses the protected complete-folder publication above.
        auto written = write_entry_file(metadata, std::get<std::string>(encoded), true, changed,
                                        evidence.write);
        if (failure(written)) return *failure(written);
        changed = true;
        return notify_persisted(
            snapshot, root_, folder, on_result, callback_invoked,
            application::entry_revision("directory", std::get<std::string>(encoded)));
      });
}

StorageResult<core::Directory::Snapshot>
NormalRepository::load_directory(DirectoryKind kind, const core::Id& id,
                                 application::Revision* revision) const {
  if (!valid_kind(kind)) {
    return fail(StorageErrorCode::InvalidRecordType, root_, "Invalid Directory kind");
  }
  return load_directory_at(root_, kind, id, false, nullptr, revision);
}

::folio::core::Result<std::monostate, RepositoryMutationError>
NormalRepository::rename_directory(DirectoryKind kind, const core::Id& id, std::string name,
                                   const MutationResultCallback<DirectoryMetadata>& on_result) {
  return run_mutation(
      root_, on_result,
      [&](bool& changed, bool& callback_invoked,
          RepositoryMutationEvidence& evidence) -> StorageResult<std::monostate> {
        if (!valid_kind(kind)) {
          return fail(StorageErrorCode::InvalidRecordType, root_, "Invalid Directory kind");
        }
        auto prior = load_directory_at(root_, kind, id, true);
        if (failure(prior)) return *failure(prior);
        const auto folder = root_ / module_name(record_type(kind)) / id.to_string();
        const auto metadata = folder / ".folio-dir.toml";
        core::Directory::Snapshot snapshot{id, kind, std::move(name)};
        auto encoded = checked_encoding(snapshot, metadata);
        if (failure(encoded)) return *failure(encoded);
        auto written = write_entry_file(metadata, std::get<std::string>(encoded), false, changed,
                                        evidence.write);
        if (failure(written)) return *failure(written);
        changed = true;
        return notify_persisted(
            snapshot, root_, folder, on_result, callback_invoked,
            application::entry_revision("directory", std::get<std::string>(encoded)));
      });
}

::folio::core::Result<NormalRepository::PublishedRecord, RepositoryMutationError>
NormalRepository::publish_document_destination(
    const core::Id& id, std::optional<core::Id> directory_id, core::TimestampContext modified,
    const MutationResultCallback<DocumentMetadata>& on_failure,
    std::optional<fs::path> relative_path, const MoveInformation* protection) {
  std::shared_ptr<PublishedRecord::State> receipt;
  auto result = run_mutation(root_, on_failure,
                             [&](bool& changed, bool&, RepositoryMutationEvidence& evidence) {
                               return publish_destination<core::Document::Snapshot>(
                                   this, root_, RecordType::Document, id, directory_id, modified,
                                   relative_path, changed, evidence, receipt, protection);
                             });
  if (auto* error = std::get_if<RepositoryMutationError>(&result)) return *error;
  return PublishedRecord{std::move(receipt)};
}
::folio::core::Result<NormalRepository::PublishedRecord, RepositoryMutationError>
NormalRepository::publish_todo_destination(const core::Id& id, std::optional<core::Id> directory_id,
                                           core::TimestampContext modified,
                                           const MutationResultCallback<TodoMetadata>& on_failure,
                                           std::optional<fs::path> relative_path,
                                           const MoveInformation* protection) {
  std::shared_ptr<PublishedRecord::State> receipt;
  auto result = run_mutation(
      root_, on_failure, [&](bool& changed, bool&, RepositoryMutationEvidence& evidence) {
        return publish_destination<core::Todo::Snapshot>(this, root_, RecordType::Todo, id,
                                                         directory_id, modified, relative_path,
                                                         changed, evidence, receipt, protection);
      });
  if (auto* error = std::get_if<RepositoryMutationError>(&result)) return *error;
  return PublishedRecord{std::move(receipt)};
}
StorageResult<std::monostate>
NormalRepository::confirm_record_durability(const RecordMetadata& expected) const {
  const auto type = record_type(expected);
  const auto locator =
      std::visit([](const auto& record) { return record.relative_path; }, expected);
  auto resolved = exact_entry_path(root_, type, locator);
  if (failure(resolved)) return *failure(resolved);
  const auto path = std::get<fs::path>(resolved);
  auto confirm = [&]<class Snapshot>() -> StorageResult<std::monostate> {
    application::Revision revision{};
    codec::EntryCompatibility compatibility;
    auto loaded = load_at<Snapshot>(root_, type, path, false, &compatibility, &revision);
    if (failure(loaded)) return *failure(loaded);
    const auto& snapshot = std::get<Snapshot>(loaded);
    const auto expected_revision =
        std::visit([](const auto& record) { return record.revision; }, expected);
    auto observed = metadata_from(snapshot, locator);
    std::visit([&](auto& record) { record.read_only = !compatibility.writable(); }, observed);
    if (!metadata_matches(observed, expected) ||
        (expected_revision && *expected_revision != revision))
      return fail(StorageErrorCode::IdentityMismatch, path,
                  "Move owner's authoritative information changed");
    std::optional<core::Id> directory;
    if constexpr (!std::is_same_v<Snapshot, core::Log::Snapshot>) directory = snapshot.directory_id;
    auto directories = confirm_move_directories(root_, type, directory, directory);
    if (failure(directories)) return *failure(directories);
    auto synced = persistence::sync_regular_file(path);
    if (auto* error = std::get_if<persistence::FileError>(&synced)) return *error;
    return std::monostate{};
  };
  if (type == RecordType::Log) return confirm.template operator()<core::Log::Snapshot>();
  if (type == RecordType::Document) return confirm.template operator()<core::Document::Snapshot>();
  return confirm.template operator()<core::Todo::Snapshot>();
}

StorageResult<NormalRepository::MoveInformation>
NormalRepository::describe_move(RecordType type, const core::Id& id,
                                std::optional<core::Id> destination,
                                core::TimestampContext modified, const fs::path& locator,
                                std::optional<application::Revision> expected,
                                const std::optional<RecordMetadata>& owner) const {
  if (!io::supports_directory_sync())
    return fail(persistence::FileErrorCode::DurabilityFailure, root_,
                "Move Recovery requires directory durability",
                std::make_error_code(std::errc::operation_not_supported));

  if (type != RecordType::Document && type != RecordType::Todo)
    return fail(StorageErrorCode::InvalidRecordType, locator, "Only Documents and Todos move");
  auto resolved = exact_entry_path(root_, type, locator);
  if (failure(resolved)) return *failure(resolved);
  const auto path = std::get<fs::path>(resolved);
  auto describe = [&]<class Snapshot>() -> StorageResult<MoveInformation> {
    application::Revision revision{};
    auto loaded = load_at<Snapshot>(root_, type, path, true, nullptr, &revision);
    if (failure(loaded)) return *failure(loaded);
    auto snapshot = std::get<Snapshot>(std::move(loaded));
    if (snapshot.common.id != id || (expected && *expected != revision))
      return fail(StorageErrorCode::IdentityMismatch, path, "Move authorization base changed");
    const auto source = snapshot.directory_id;
    if (snapshot.common.root_owned == owner.has_value())
      return fail(StorageErrorCode::InvalidMetadata, path,
                  "Move Ownership prerequisite is inconsistent");
    if (owner) {
      auto confirmed = confirm_record_durability(*owner);
      if (failure(confirmed)) return *failure(confirmed);
    }
    if (source == destination)
      return fail(StorageErrorCode::OperationFailure, path, "No-op Move needs no durable intent");
    auto parent = root_ / module_name(type);
    if (destination) {
      auto directory = load_directory_at(
          root_, type == RecordType::Document ? DirectoryKind::Document : DirectoryKind::Todo,
          *destination);
      if (failure(directory)) return *failure(directory);
      parent /= destination->to_string();
    }
    snapshot.directory_id = destination;
    snapshot.common.modified = modified;
    const auto target = parent / path.filename();
    auto encoded = checked_encoding(snapshot, target);
    if (failure(encoded)) return *failure(encoded);
    if (auto checked = safe_path(root_, target, true); failure(checked)) return *failure(checked);
    std::error_code ec;
    auto kind = fs::symlink_status(target, ec);
    if (ec && ec != std::errc::no_such_file_or_directory)
      return fail(StorageErrorCode::OperationFailure, target, "Cannot inspect Move destination",
                  ec);
    if (!ec && kind.type() != fs::file_type::not_found)
      return fail(StorageErrorCode::DuplicateId, target, "Move destination already exists");
    for (const auto& entry : {path, target}) {
      auto pending = persistence::check_no_pending_staging(entry);
      if (auto* error = std::get_if<persistence::FileError>(&pending)) return *error;
    }
    // Durable intent may rely on the source rather than embedding its contents.
    // Confirm that independent protection before activating the responsibility.
    auto directories = confirm_move_directories(root_, type, source, destination);
    if (failure(directories)) return *failure(directories);
    auto synced = persistence::sync_regular_file(path);
    if (auto* error = std::get_if<persistence::FileError>(&synced)) return *error;
    return MoveInformation{id,
                           type,
                           source,
                           destination,
                           locator,
                           target.lexically_relative(root_),
                           revision,
                           application::entry_revision(module_name(type).generic_string(),
                                                       std::get<std::string>(encoded)),
                           std::move(modified),
                           expected,
                           core::Id::generate(),
                           owner
                               ? std::optional{std::visit(
                                     [](const auto& record) { return record.metadata.id; }, *owner)}
                               : std::nullopt};
  };
  return type == RecordType::Document ? describe.template operator()<core::Document::Snapshot>()
                                      : describe.template operator()<core::Todo::Snapshot>();
}

StorageResult<std::monostate>
NormalRepository::continue_directory_create(const WriteInformation& info, std::string_view bytes,
                                            RepositoryMutationEvidence* observations) {
  RepositoryMutationEvidence local;
  auto& evidence = observations ? *observations : local;
  evidence = {};
  const auto module = module_name(info.type);
  const auto folder = root_ / module / info.id.to_string();
  const auto metadata = folder / ".folio-dir.toml";
  const auto stage = root_ / (".directory-create-" + info.artifact.to_string());
  const auto staged_metadata = stage / ".folio-dir.toml";
  if (!io::supports_directory_sync())
    return fail(persistence::FileErrorCode::DurabilityFailure, root_,
                "Directory creation requires directory durability");
  if (!info.directory || info.base || info.owner ||
      (info.type != RecordType::Document && info.type != RecordType::Todo) ||
      info.path != metadata.lexically_relative(root_) ||
      application::entry_revision("directory", bytes) != info.intended)
    return fail(StorageErrorCode::IdentityMismatch, metadata, "Invalid Directory creation context");
  const auto kind =
      info.type == RecordType::Document ? DirectoryKind::Document : DirectoryKind::Todo;
  codec::EntryCompatibility compatibility;
  auto decoded = decode<core::Directory::Snapshot>(bytes, metadata, kind, &compatibility);
  if (failure(decoded)) return *failure(decoded);
  const auto& snapshot = std::get<core::Directory::Snapshot>(decoded);
  if (snapshot.id != info.id || snapshot.kind != kind || !compatibility.writable())
    return fail(StorageErrorCode::IdentityMismatch, metadata,
                "Invalid protected Directory metadata");
  if (auto checked = validate_metadata(metadata_from(snapshot, folder.lexically_relative(root_)));
      failure(checked))
    return *failure(checked);
  for (const auto& path : {folder, stage})
    if (auto checked = safe_path(root_, path, true); failure(checked)) return *failure(checked);
  std::error_code ec;
  auto exists = [&](const fs::path& path) -> StorageResult<bool> {
    const auto state = fs::symlink_status(path, ec);
    if (ec == std::errc::no_such_file_or_directory) {
      ec.clear();
      return false;
    }
    if (ec)
      return fail(persistence::FileErrorCode::IoError, path, "Cannot inspect Directory creation",
                  ec);
    return fs::exists(state);
  };
  auto published = exists(folder), staged = exists(stage);
  if (failure(published)) return *failure(published);
  if (failure(staged)) return *failure(staged);
  // Scan all formal identities, including other modules. A bare canonical folder
  // fails this scan instead of being adopted on the strength of emptiness.
  auto matches = scan_for_id(root_, info.id);
  if (failure(matches)) return *failure(matches);
  if (!std::get<std::vector<Match>>(matches).empty())
    return fail(StorageErrorCode::DuplicateId, metadata,
                "Directory identity conflicts with a Record");
  const auto other =
      root_ / (info.type == RecordType::Document ? "todos" : "documents") / info.id.to_string();
  auto conflicting = exists(other);
  if (failure(conflicting)) return *failure(conflicting);
  if (std::get<bool>(conflicting))
    return fail(StorageErrorCode::DuplicateId, other,
                "Directory identity conflicts across modules");
  if (std::get<bool>(published)) {
    if (std::get<bool>(staged))
      return fail(StorageErrorCode::InvalidLayout, stage,
                  "Published and staged Directory both exist");
    auto current = read_text(root_, metadata);
    if (failure(current)) return *failure(current);
    if (std::get<std::string>(current) != bytes)
      return fail(StorageErrorCode::IdentityMismatch, metadata,
                  "Directory was independently modified");
    // Observed equality is not a historical receipt. Confirm durability now.
    auto synced = persistence::sync_regular_file(metadata);
    if (auto* error = std::get_if<persistence::FileError>(&synced)) return *error;
    auto parents = persistence::create_directories_durable(folder);
    if (auto* error = std::get_if<persistence::FileError>(&parents)) return *error;
    evidence.write = PersistenceObservation::DurabilityConfirmed;
    return std::monostate{};
  }
  auto parents = persistence::create_directories_durable(folder.parent_path());
  if (auto* error = std::get_if<persistence::FileError>(&parents)) return *error;
  auto made = persistence::create_directories_durable(stage);
  if (auto* error = std::get_if<persistence::FileError>(&made)) return *error;
  if (internal::repository_test_hooks.directory_checkpoint)
    internal::repository_test_hooks.directory_checkpoint("folder-established");
  // This allocation was absent before its protected context was established.
  // Namespace ownership plus that context authorizes only these exact artifacts.
  for (fs::directory_iterator it(stage, ec), end; !ec && it != end; it.increment(ec)) {
    const auto name = it->path().filename().string();
    if (name != ".folio-dir.toml" && name != "..folio-dir.toml.tmp-" + info.artifact.to_string())
      return fail(StorageErrorCode::InvalidLayout, it->path(),
                  "Unowned Directory creation artifact");
  }
  if (ec)
    return fail(persistence::FileErrorCode::IoError, stage, "Cannot enumerate Directory stage", ec);
  auto discarded = persistence::discard_owned_creation_staging(staged_metadata, info.artifact);
  if (auto* error = std::get_if<persistence::FileError>(&discarded)) return *error;
  auto has_metadata = exists(staged_metadata);
  if (failure(has_metadata)) return *failure(has_metadata);
  if (std::get<bool>(has_metadata)) {
    auto current = read_text(root_, staged_metadata);
    if (failure(current)) return *failure(current);
    if (std::get<std::string>(current) != bytes)
      return fail(StorageErrorCode::IdentityMismatch, staged_metadata,
                  "Conflicting staged metadata");
    auto synced = persistence::sync_regular_file(staged_metadata);
    if (auto* error = std::get_if<persistence::FileError>(&synced)) return *error;
  } else {
    bool changed = false;
    PersistenceObservation staged_observation;
    auto written =
        write_entry_file(staged_metadata, bytes, true, changed, staged_observation, &info.artifact);
    // Preserve the original staging error and its physical observations. The
    // separate authoritative evidence remains NotAttempted: staging is no Entry.
    if (failure(written)) return *failure(written);
  }
  auto synced = persistence::sync_directory(stage);
  if (auto* error = std::get_if<persistence::FileError>(&synced)) return *error;
  if (internal::repository_test_hooks.directory_checkpoint)
    internal::repository_test_hooks.directory_checkpoint("before-publication");
  evidence.write = PersistenceObservation::Unknown;
  auto moved = persistence::move_directory_durable(stage, folder);
  if (auto* error = std::get_if<persistence::FileError>(&moved)) {
    evidence.write = error->replacement_completed ? PersistenceObservation::Published
                                                  : PersistenceObservation::NotCompleted;
    return *error;
  }
  evidence.write = PersistenceObservation::DurabilityConfirmed;
  if (internal::repository_test_hooks.directory_checkpoint)
    internal::repository_test_hooks.directory_checkpoint("published");
  return std::monostate{};
}

StorageResult<std::string>
NormalRepository::read_intended_entry(const WriteInformation& info) const {
  const auto path = root_ / info.path;
  if (!valid_type(info.type))
    return fail(StorageErrorCode::InvalidRecordType, path, "Invalid Record type");
  auto read = read_text(root_, path);
  if (failure(read)) return *failure(read);
  if (application::entry_revision(info.directory ? "directory"
                                                 : module_name(info.type).generic_string(),
                                  std::get<std::string>(read)) != info.intended)
    return fail(StorageErrorCode::IdentityMismatch, path,
                "Authoritative state cannot replace missing protected payload");
  auto synced = persistence::sync_regular_file(path);
  if (auto* error = std::get_if<persistence::FileError>(&synced)) return *error;
  auto parents = persistence::create_directories_durable(path.parent_path());
  if (auto* error = std::get_if<persistence::FileError>(&parents)) return *error;
  return std::get<std::string>(std::move(read));
}

StorageResult<std::monostate>
NormalRepository::continue_record_write(const WriteInformation& info, std::string_view bytes,
                                        RepositoryMutationEvidence* observations) {
  RepositoryMutationEvidence local;
  auto& evidence = observations ? *observations : local;
  evidence = {};
  if (!io::supports_directory_sync())
    return fail(persistence::FileErrorCode::DurabilityFailure, root_,
                "Record Recovery requires directory durability");
  if (info.directory || !valid_type(info.type) ||
      application::entry_revision(module_name(info.type).generic_string(), bytes) != info.intended)
    return fail(StorageErrorCode::IdentityMismatch, info.path,
                "Protected Record payload does not match its context");
  const auto path = root_ / info.path;
  if (auto checked = safe_path(root_, path, true); failure(checked)) return *failure(checked);
  auto apply = [&]<class Snapshot>() -> StorageResult<std::monostate> {
    codec::EntryCompatibility compatibility;
    auto decoded = decode<Snapshot>(bytes, path, {}, &compatibility);
    if (failure(decoded)) return *failure(decoded);
    auto snapshot = std::get<Snapshot>(std::move(decoded));
    if (!compatibility.writable() || snapshot.common.id != info.id ||
        snapshot.common.privacy != core::Privacy::Normal)
      return fail(StorageErrorCode::IdentityMismatch, path, "Unsupported protected Record payload");
    std::optional<core::Id> directory;
    if constexpr (!std::is_same_v<Snapshot, core::Log::Snapshot>) directory = snapshot.directory_id;
    auto parent = module_name(info.type);
    if (directory) parent /= directory->to_string();
    if (info.path.parent_path() != parent ||
        (info.type == RecordType::Todo ? path.extension() != ".toml" : path.extension() != ".md"))
      return fail(StorageErrorCode::InvalidLayout, path,
                  "Protected Record placement disagrees with payload");
    if (!info.base) {
      auto name = filename(info.type, info.id, snapshot.common.created);
      if (failure(name)) return *failure(name);
      if (info.path.filename() != std::get<std::string>(name))
        return fail(StorageErrorCode::InvalidLayout, path, "Creation identity locator changed");
    }
    auto scanned = scan();
    if (failure(scanned)) return *failure(scanned);
    auto inventory = std::get<NormalRepositoryScanResult>(std::move(scanned));
    MetadataCatalog existing;
    auto loaded =
        existing.replace_metadata({inventory.logs.begin(), inventory.logs.end()},
                                  {inventory.documents.begin(), inventory.documents.end()},
                                  {inventory.todos.begin(), inventory.todos.end()},
                                  {inventory.directories.begin(), inventory.directories.end()});
    if (auto* error = std::get_if<StorageError>(&loaded)) return *error;
    const auto view = existing.read_view();
    const auto current = view.find_record(info.id);
    bool intended = false;
    if (current) {
      const auto locator =
          std::visit([](const auto& value) { return value.relative_path; }, *current);
      if (record_type(*current) != info.type || locator != info.path ||
          std::visit([](const auto& value) { return value.read_only; }, *current))
        return fail(StorageErrorCode::IdentityMismatch, path,
                    "Protected Record identity or placement conflicts");
      application::Revision actual{};
      auto prior = load_at<Snapshot>(root_, info.type, path, true, nullptr, &actual);
      if (failure(prior)) return *failure(prior);
      intended = actual == info.intended;
      if (intended) evidence.write = PersistenceObservation::Published;
      if (!intended && (!info.base || actual != *info.base))
        return fail(StorageErrorCode::IdentityMismatch, path,
                    "Record changed after the authorized base");
      const auto& before = std::get<Snapshot>(prior);
      if (before.common.created.timestamp != snapshot.common.created.timestamp ||
          before.common.created.timezone != snapshot.common.created.timezone ||
          before.common.created.location != snapshot.common.created.location ||
          before.common.privacy != snapshot.common.privacy)
        return fail(StorageErrorCode::IdentityMismatch, path, "Immutable Record context changed");
      if constexpr (!std::is_same_v<Snapshot, core::Log::Snapshot>)
        if (before.directory_id != snapshot.directory_id)
          return fail(StorageErrorCode::IdentityMismatch, path, "Save cannot move a Record");
      if (view.owner(info.id) != info.owner)
        return fail(StorageErrorCode::IdentityMismatch, path, "Record Ownership changed");
    } else if (info.base || view.contains_entry(info.id)) {
      return fail(StorageErrorCode::IdentityMismatch, path,
                  "Protected Save base is missing or conflicting");
    }
    // Validate the prospective complete ownership graph, not just file existence.
    auto candidate = metadata_from(snapshot, info.path);
    auto replace = [&](auto& records, const auto& metadata) {
      std::erase_if(records, [&](const auto& item) { return item.metadata.id == info.id; });
      records.push_back(metadata);
    };
    if constexpr (std::is_same_v<Snapshot, core::Log::Snapshot>)
      replace(inventory.logs, std::get<LogMetadata>(candidate));
    else if constexpr (std::is_same_v<Snapshot, core::Document::Snapshot>)
      replace(inventory.documents, std::get<DocumentMetadata>(candidate));
    else
      replace(inventory.todos, std::get<TodoMetadata>(candidate));
    MetadataCatalog prospective;
    auto validated =
        prospective.replace_metadata({inventory.logs.begin(), inventory.logs.end()},
                                     {inventory.documents.begin(), inventory.documents.end()},
                                     {inventory.todos.begin(), inventory.todos.end()},
                                     {inventory.directories.begin(), inventory.directories.end()});
    if (auto* error = std::get_if<StorageError>(&validated)) return *error;
    if (prospective.read_view().owner(info.id) != info.owner)
      return fail(StorageErrorCode::IdentityMismatch, path, "Intended Ownership context changed");
    if (info.owner) {
      auto owner = view.find_record(*info.owner);
      if (!owner)
        return fail(StorageErrorCode::MetadataNotFound, path, "Protected owner is missing");
      auto confirmed = confirm_record_durability(*owner);
      if (failure(confirmed)) return *failure(confirmed);
    }
    auto directories = confirm_move_directories(root_, info.type, directory, directory);
    if (failure(directories)) return *failure(directories);
    // Caller has independently synchronized the exact protected payload. The
    // persisted allocation, not a plausible filename, authorizes only this discard.
    auto discarded = persistence::discard_owned_creation_staging(path, info.artifact);
    if (auto* error = std::get_if<persistence::FileError>(&discarded)) return *error;
    auto pending = persistence::check_no_pending_staging(path);
    if (auto* error = std::get_if<persistence::FileError>(&pending)) return *error;
    if (intended) {
      evidence.write = PersistenceObservation::Published;
      auto synced = persistence::sync_regular_file(path);
      if (auto* error = std::get_if<persistence::FileError>(&synced)) return *error;
      auto namespace_sync = persistence::sync_directory(path.parent_path());
      if (auto* error = std::get_if<persistence::FileError>(&namespace_sync)) return *error;
      evidence.write = PersistenceObservation::DurabilityConfirmed;
      return std::monostate{};
    }
    bool changed = false;
    return write_entry_file(path, bytes, !info.base, changed, evidence.write, &info.artifact);
  };
  switch (info.type) {
  case RecordType::Log:
    return apply.template operator()<core::Log::Snapshot>();
  case RecordType::Document:
    return apply.template operator()<core::Document::Snapshot>();
  case RecordType::Todo:
    return apply.template operator()<core::Todo::Snapshot>();
  }
  return fail(StorageErrorCode::InvalidRecordType, path, "Unsupported Record type");
}

StorageResult<NormalRepository::PublishedRecord>
NormalRepository::continue_move_destination(const MoveInformation& information,
                                            RepositoryMutationEvidence* observations,
                                            std::span<const MoveInformation> outstanding_moves) {
  RepositoryMutationEvidence local;
  auto& evidence = observations ? *observations : local;
  evidence = {};
  if (!io::supports_directory_sync())
    return fail(persistence::FileErrorCode::DurabilityFailure, root_,
                "Move Recovery requires directory durability",
                std::make_error_code(std::errc::operation_not_supported));

  const auto& info = information;
  if ((info.type != RecordType::Document && info.type != RecordType::Todo) ||
      info.source == info.destination ||
      info.source_path.filename() != info.destination_path.filename() ||
      (info.expected && *info.expected != info.source_revision))
    return fail(StorageErrorCode::InvalidLayout, root_, "Invalid durable Move context");
  auto expected_path = [&](std::optional<core::Id> directory) {
    auto parent = module_name(info.type);
    if (directory) parent /= directory->to_string();
    return parent / info.source_path.filename();
  };
  if (info.source_path != expected_path(info.source) ||
      info.destination_path != expected_path(info.destination))
    return fail(StorageErrorCode::InvalidLayout, root_, "Move paths disagree with placement");
  const auto source = root_ / info.source_path;
  const auto destination = root_ / info.destination_path;
  for (const auto& path : {source, destination}) {
    if (auto checked = safe_path(root_, path, true); failure(checked)) return *failure(checked);
    // Missing Directories are not authorization to recreate Entries or Children.
    if (auto checked = safe_path(root_, path.parent_path(), false); failure(checked))
      return *failure(checked);
  }
  auto present = [&](const fs::path& path) -> StorageResult<bool> {
    std::error_code ec;
    const auto kind = fs::symlink_status(path, ec);
    if (ec == std::errc::no_such_file_or_directory ||
        (!ec && kind.type() == fs::file_type::not_found))
      return false;
    if (ec) return fail(StorageErrorCode::OperationFailure, path, "Cannot inspect Move state", ec);
    if (!fs::is_regular_file(kind))
      return fail(StorageErrorCode::InvalidLayout, path,
                  "Move representation is not a regular file");
    return true;
  };
  auto source_present = present(source), destination_present = present(destination);
  if (failure(source_present)) return *failure(source_present);
  if (failure(destination_present)) return *failure(destination_present);
  const bool has_source = std::get<bool>(source_present),
             has_destination = std::get<bool>(destination_present);
  if (!has_source && !has_destination)
    return fail(StorageErrorCode::MetadataNotFound, source,
                "Both protected Move representations are missing");
  auto restore = [&]<class Snapshot>() -> StorageResult<PublishedRecord> {
    std::optional<Snapshot> original, saved;
    auto read = [&](const fs::path& path, application::Revision expected,
                    std::optional<core::Id> directory) -> StorageResult<Snapshot> {
      application::Revision revision{};
      auto loaded = load_at<Snapshot>(root_, info.type, path, true, nullptr, &revision);
      if (failure(loaded)) return *failure(loaded);
      auto value = std::get<Snapshot>(std::move(loaded));
      if (value.common.id != info.id || value.directory_id != directory || revision != expected)
        return fail(StorageErrorCode::IdentityMismatch, path,
                    "Authoritative Move state conflicts with durable intent");
      return value;
    };
    if (has_source) {
      auto loaded = read(source, info.source_revision, info.source);
      if (failure(loaded)) return *failure(loaded);
      original = std::get<Snapshot>(std::move(loaded));
      auto candidate = *original;
      candidate.directory_id = info.destination;
      candidate.common.modified = info.modified;
      auto bytes = checked_encoding(candidate, destination);
      if (failure(bytes)) return *failure(bytes);
      if (application::entry_revision(module_name(info.type).generic_string(),
                                      std::get<std::string>(bytes)) != info.destination_revision)
        return fail(StorageErrorCode::IdentityMismatch, destination,
                    "Move candidate differs from durable intent");
      saved = std::move(candidate);
    }
    if (has_destination) {
      auto loaded = read(destination, info.destination_revision, info.destination);
      if (failure(loaded)) return *failure(loaded);
      saved = std::get<Snapshot>(std::move(loaded));
      evidence.destination = PersistenceObservation::Published;
    }
    // Validate the complete authoritative ownership/membership graph in isolation.
    // Only the two exact validated representations may share this identity.
    auto duplicates = validated_move_duplicates(outstanding_moves);
    if (has_source && has_destination) duplicates.push_back(info.source_path);
    auto scanned = scan_impl({}, {}, true, duplicates);
    if (failure(scanned)) return *failure(scanned);
    auto inventory = std::get<NormalRepositoryScanResult>(std::move(scanned));
    // Preserve the ordinary managed-layout boundary: ownership lock files and
    // other non-managed objects remain diagnostic exclusions. Malformed managed
    // Entries, unsafe paths and unrelated identity duplicates are hard scan errors.

    auto filter = [&](auto& records) -> StorageResult<std::monostate> {
      for (auto it = records.begin(); it != records.end();) {
        if (it->metadata.id != info.id) {
          ++it;
          continue;
        }
        if (it->relative_path != info.source_path && it->relative_path != info.destination_path)
          return fail(StorageErrorCode::DuplicateId, it->relative_path,
                      "Unrelated representation of Move identity");
        if (has_destination && it->relative_path == info.source_path)
          it = records.erase(it);
        else
          ++it;
      }
      return std::monostate{};
    };
    for (auto checked :
         {filter(inventory.logs), filter(inventory.documents), filter(inventory.todos)})
      if (failure(checked)) return *failure(checked);
    MetadataCatalog candidate;
    auto validated =
        candidate.replace_metadata({inventory.logs.begin(), inventory.logs.end()},
                                   {inventory.documents.begin(), inventory.documents.end()},
                                   {inventory.todos.begin(), inventory.todos.end()},
                                   {inventory.directories.begin(), inventory.directories.end()});
    if (auto* error = std::get_if<StorageError>(&validated)) return *error;
    if (candidate.read_view().owner(info.id) != info.owner)
      return fail(StorageErrorCode::IdentityMismatch, source,
                  "Move Ownership authorization changed");
    // A validated source or intended destination independently protects the content.
    // The Ticket's preallocated identity, never a plausible name/content, owns this stage.
    auto pending_source = persistence::check_no_pending_staging(source);
    if (auto* error = std::get_if<persistence::FileError>(&pending_source)) return *error;
    auto directories = confirm_move_directories(root_, info.type, info.source, info.destination);
    if (failure(directories)) return *failure(directories);
    const auto protected_path = has_source ? source : destination;
    auto protected_parents = persistence::create_directories_durable(protected_path.parent_path());
    if (auto* error = std::get_if<persistence::FileError>(&protected_parents)) return *error;
    auto protected_file = persistence::sync_regular_file(protected_path);
    if (auto* error = std::get_if<persistence::FileError>(&protected_file)) return *error;
    if (!has_source) evidence.destination = PersistenceObservation::DurabilityConfirmed;
    auto discarded =
        persistence::discard_owned_creation_staging(destination, info.staging_identity);
    if (auto* error = std::get_if<persistence::FileError>(&discarded)) return *error;
    auto pending = persistence::check_no_pending_staging(destination);
    if (auto* error = std::get_if<persistence::FileError>(&pending)) return *error;
    if (!has_destination) {
      bool changed = false;
      std::shared_ptr<PublishedRecord::State> receipt;
      auto published = publish_destination<Snapshot>(
          this, root_, info.type, info.id, info.destination, info.modified, info.source_path,
          changed, evidence, receipt, &info);
      if (failure(published)) return *failure(published);
      return PublishedRecord{std::move(receipt)};
    }
    // Current state is not evidence of historical success. Confirm protection now.
    auto parents = persistence::create_directories_durable(destination.parent_path());
    if (auto* error = std::get_if<persistence::FileError>(&parents)) return *error;
    auto synced = persistence::sync_regular_file(destination);
    if (auto* error = std::get_if<persistence::FileError>(&synced)) return *error;
    evidence.destination = PersistenceObservation::DurabilityConfirmed;
    if (!has_source) {
      evidence.source_removal = PersistenceObservation::Unknown;
      auto synced_source = persistence::sync_directory(source.parent_path());
      if (auto* error = std::get_if<persistence::FileError>(&synced_source)) return *error;
      evidence.source_removal = PersistenceObservation::DurabilityConfirmed;
    }
    auto receipt = std::make_shared<PublishedRecord::State>(
        PublishedRecord::State{this, info.type, std::move(*saved), source, destination, info.source,
                               info.destination_revision, evidence});
    return PublishedRecord{std::move(receipt)};
  };
  return info.type == RecordType::Document ? restore.template operator()<core::Document::Snapshot>()
                                           : restore.template operator()<core::Todo::Snapshot>();
}

::folio::core::Result<std::monostate, RepositoryMutationError>
NormalRepository::remove_published_source(
    const PublishedRecord& publication,
    const MutationResultCallback<DocumentMetadata>& document_failure,
    const MutationResultCallback<TodoMetadata>& todo_failure) {
  auto& receipt = *publication.state_;
  using Progress = PublishedRecord::State::Progress;
  if (receipt.owner != this || receipt.progress != Progress::Published)
    return RepositoryMutationError{
        MutationFailureStage::BeforeAuthoritativeChange,
        fail(StorageErrorCode::OperationFailure, root_, "Invalid or consumed publication receipt"),
        receipt.evidence};
  // Consume before any potentially throwing work. A failed/uncertain receipt
  // cannot be reused to issue another source removal.
  receipt.progress = Progress::Failed;
  auto operation = [&](bool&, bool&,
                       RepositoryMutationEvidence& evidence) -> StorageResult<std::monostate> {
    if (receipt.source_path == receipt.destination_path) return std::monostate{};
    if (evidence.destination != PersistenceObservation::DurabilityConfirmed)
      return fail(StorageErrorCode::OperationFailure, root_,
                  "Destination durability is not confirmed");
    if (evidence.source_removal == PersistenceObservation::DurabilityConfirmed)
      return std::monostate{}; // Recovery already confirmed source absence.
    if (auto checked = safe_path(root_, receipt.source_path, false); failure(checked))
      return *failure(checked);
    if (auto checked = safe_path(root_, receipt.destination_path, false); failure(checked))
      return *failure(checked);
    std::error_code ec;
    const auto remove_source = internal::repository_test_hooks.remove_source;
    evidence.source_removal = PersistenceObservation::Unknown;
    if (!(remove_source ? remove_source(receipt.source_path, ec)
                        : fs::remove(receipt.source_path, ec)) ||
        ec) {
      evidence.source_removal = PersistenceObservation::NotCompleted;
      return fail(persistence::FileErrorCode::IoError, receipt.source_path,
                  "Destination created but source removal failed; reconciliation required", ec,
                  true);
    }
    evidence.source_removal = PersistenceObservation::Published;
#ifndef _WIN32
    auto synced = sync_parent(receipt.source_path);
    if (failure(synced)) return *failure(synced);
    evidence.source_removal = PersistenceObservation::DurabilityConfirmed;
#endif
    return std::monostate{};
  };
  auto result = receipt.type == RecordType::Document
                    ? run_mutation(root_, document_failure, operation, &receipt.evidence)
                    : run_mutation(root_, todo_failure, operation, &receipt.evidence);
  if (std::holds_alternative<std::monostate>(result)) receipt.progress = Progress::Removed;
  return result;
}
::folio::core::Result<std::monostate, RepositoryMutationError>
NormalRepository::synchronize_published_record(
    const PublishedRecord& publication,
    const MutationResultCallback<DocumentMetadata>& document_result,
    const MutationResultCallback<TodoMetadata>& todo_result) {
  auto& receipt = *publication.state_;
  using Progress = PublishedRecord::State::Progress;
  if (receipt.owner != this || receipt.progress != Progress::Removed)
    return RepositoryMutationError{
        MutationFailureStage::BeforeAuthoritativeChange,
        fail(StorageErrorCode::OperationFailure, root_, "Source removal has not completed"),
        receipt.evidence};
  receipt.progress = Progress::Failed;
  auto result = std::visit(
      [&](const auto& snapshot) {
        using Snapshot = std::decay_t<decltype(snapshot)>;
        const auto& callback = [&]() -> const auto& {
          if constexpr (std::is_same_v<Snapshot, core::Document::Snapshot>)
            return document_result;
          else
            return todo_result;
        }();
        return run_mutation(
            root_, callback,
            [&](bool&, bool& invoked, RepositoryMutationEvidence&) {
              return notify_persisted(snapshot, root_, receipt.destination_path, callback, invoked,
                                      receipt.revision);
            },
            &receipt.evidence);
      },
      receipt.snapshot);
  if (std::holds_alternative<std::monostate>(result)) receipt.progress = Progress::Synchronized;
  return result;
}

StorageResult<fs::path> NormalRepository::locate_record(RecordType type, const core::Id& id) const {
  auto located = locate(root_, type, id);
  if (failure(located)) return *failure(located);
  const auto path = std::get<fs::path>(located);
  switch (type) {
  case RecordType::Log: {
    auto loaded = load_at<core::Log::Snapshot>(root_, type, path);
    if (failure(loaded)) return *failure(loaded);
    break;
  }
  case RecordType::Document: {
    auto loaded = load_at<core::Document::Snapshot>(root_, type, path);
    if (failure(loaded)) return *failure(loaded);
    break;
  }
  case RecordType::Todo: {
    auto loaded = load_at<core::Todo::Snapshot>(root_, type, path);
    if (failure(loaded)) return *failure(loaded);
    break;
  }
  }
  return path.lexically_relative(root_);
}

StorageResult<fs::path> NormalRepository::locate_record(RecordType type,
                                                        const fs::path& relative_path) const {
  if (!valid_type(type)) {
    return fail(StorageErrorCode::InvalidRecordType, relative_path, "Invalid entry type");
  }
  if (relative_path.empty() || relative_path.is_absolute() ||
      relative_path != relative_path.lexically_normal()) {
    return fail(persistence::FileErrorCode::InvalidPath, relative_path,
                "Expected a safe relative locator");
  }
  for (const auto& component : relative_path) {
    if (component == "." || component == "..") {
      return fail(persistence::FileErrorCode::InvalidPath, relative_path,
                  "Locator contains traversal");
    }
  }
  const auto absolute = root_ / relative_path;
  auto stored_id = checked_entry_id(root_, type, absolute);
  if (failure(stored_id)) return *failure(stored_id);
  auto located = locate_record(type, std::get<core::Id>(stored_id));
  if (failure(located)) return *failure(located);
  if (std::get<fs::path>(located) != relative_path) {
    return fail(StorageErrorCode::IdentityMismatch, relative_path,
                "Locator does not match the entry's physical path");
  }
  return located;
}

std::vector<fs::path>
NormalRepository::validated_move_duplicates(std::span<const MoveInformation> information) const {
  std::vector<fs::path> duplicates;
  for (const auto& info : information) {
    if ((info.type != RecordType::Document && info.type != RecordType::Todo) ||
        info.source == info.destination ||
        (info.expected && *info.expected != info.source_revision))
      continue;
    auto expected = [&](std::optional<core::Id> directory) {
      auto parent = module_name(info.type);
      if (directory) parent /= directory->to_string();
      return parent / info.source_path.filename();
    };
    if (info.source_path != expected(info.source) ||
        info.destination_path != expected(info.destination))
      continue;
    auto validate = [&]<class Snapshot>() {
      application::Revision source_revision{}, destination_revision{};
      auto source = load_at<Snapshot>(root_, info.type, root_ / info.source_path, true, nullptr,
                                      &source_revision);
      auto destination = load_at<Snapshot>(root_, info.type, root_ / info.destination_path, true,
                                           nullptr, &destination_revision);
      if (failure(source) || failure(destination)) return false;
      auto candidate = std::get<Snapshot>(source);
      const auto& published = std::get<Snapshot>(destination);
      if (candidate.common.id != info.id || published.common.id != info.id ||
          candidate.directory_id != info.source || published.directory_id != info.destination ||
          source_revision != info.source_revision ||
          destination_revision != info.destination_revision)
        return false;
      candidate.directory_id = info.destination;
      candidate.common.modified = info.modified;
      auto encoded = checked_encoding(candidate, root_ / info.destination_path);
      return !failure(encoded) && application::entry_revision(
                                      module_name(info.type).generic_string(),
                                      std::get<std::string>(encoded)) == info.destination_revision;
    };
    const bool valid = info.type == RecordType::Document
                           ? validate.template operator()<core::Document::Snapshot>()
                           : validate.template operator()<core::Todo::Snapshot>();
    if (valid) duplicates.push_back(info.source_path);
  }
  return duplicates;
}

StorageResult<NormalRepositoryScanResult>
NormalRepository::scan(std::optional<RecordType> scan_type, std::optional<core::Id> directory_id,
                       bool recursive) const {
  return scan_impl(scan_type, directory_id, recursive, {});
}
StorageResult<NormalRepositoryScanResult>
NormalRepository::scan_impl(std::optional<RecordType> scan_type,
                            std::optional<core::Id> directory_id, bool recursive,
                            std::span<const fs::path> validated_duplicates) const {
  NormalRepositoryScanResult inventory;
  if ((scan_type && static_cast<unsigned>(*scan_type) > 2) ||
      (directory_id && (!scan_type || *scan_type == RecordType::Log)))
    return fail(StorageErrorCode::InvalidLayout, root_, "Invalid scan scope");
  if (auto checked = safe_path(root_, root_, true); failure(checked)) return *failure(checked);
  std::error_code ec;
  const auto root_status = fs::symlink_status(root_, ec);
  if (ec == std::errc::no_such_file_or_directory ||
      root_status.type() == fs::file_type::not_found) {
    if (directory_id)
      return fail(StorageErrorCode::StaleLocator, root_, "Directory root is missing");
    return inventory;
  }
  if (ec)
    return fail(persistence::FileErrorCode::IoError, root_, "Could not inspect Normal root", ec);
  if (!fs::is_directory(root_status))
    return fail(persistence::FileErrorCode::InvalidPath, root_, "Normal root is not a directory");

  std::set<std::string> entry_ids;
  auto note = [&](const fs::path& path, std::string message) {
    inventory.diagnostics.push_back({path.lexically_relative(root_), std::move(message)});
  };
  auto reserved_temp = [](const fs::path& path) {
    const auto name = path.filename().string();
    if (name.size() < 3 || name.front() != '.') return false;
    const auto marker = name.rfind(".tmp-");
    if (marker == std::string::npos || marker <= 1) return false;
    const auto suffix = name.substr(marker + 5);
    const auto id = core::Id::parse(suffix);
    return id && id->to_string() == suffix;
  };
  auto unknown_folder_has_managed_file = [&](const fs::path& folder,
                                             RecordType type) -> StorageResult<bool> {
    std::error_code folder_ec;
    fs::directory_iterator child{folder, folder_ec};
    const fs::directory_iterator end;
    while (!folder_ec && child != end) {
      const auto path = child->path();
      if (path.filename() == ".folio-dir.toml" ||
          path.extension() == (type == RecordType::Todo ? ".toml" : ".md"))
        return true;
      child.increment(folder_ec);
    }
    if (folder_ec)
      return fail(persistence::FileErrorCode::IoError, folder, "Could not inspect unrelated folder",
                  folder_ec);
    return false;
  };
  auto visit_files = [&](RecordType type, const fs::path& folder,
                         bool in_directory) -> StorageResult<std::monostate> {
    std::error_code iter_ec;
    fs::directory_iterator item{folder, iter_ec};
    const fs::directory_iterator end;
    while (!iter_ec && item != end) {
      const auto path = item->path();
      const auto status = item->symlink_status(iter_ec);
      if (iter_ec) break;
      if (in_directory && path.filename() == ".folio-dir.toml") {
        if (!fs::is_regular_file(status))
          return fail(persistence::FileErrorCode::InvalidPath, path,
                      "Directory metadata is not a regular file");
      } else if (reserved_temp(path) && fs::is_regular_file(status)) {
        // Recovery owns reserved atomic temporary artifacts.
      } else if (reserved_temp(path) && fs::is_symlink(status)) {
        return fail(persistence::FileErrorCode::InvalidPath, path,
                    "Symlink at reserved temporary path");
      } else if (path.filename() == ".folio-dir.toml") {
        return fail(persistence::FileErrorCode::InvalidPath, path, "Misplaced Directory metadata");
      } else if (fs::is_directory(status)) {
        if (in_directory)
          return fail(StorageErrorCode::InvalidLayout, path, "Unexpected nested folder");
        if (type == RecordType::Log) {
          auto managed = unknown_folder_has_managed_file(path, type);
          if (failure(managed)) return *failure(managed);
          if (std::get<bool>(managed))
            return fail(StorageErrorCode::InvalidLayout, path,
                        "Unexpected folder contains formal Log files");
          note(path, "Unrelated folder was not traversed");
        }
        // A module-root Directory candidate is processed separately below.
      } else {
        if (fs::is_symlink(status) && !in_directory && type != RecordType::Log) {
          const auto id = core::Id::parse(path.filename().string());
          if (id && id->to_string() == path.filename().string())
            return fail(persistence::FileErrorCode::InvalidPath, path,
                        "Symlink at managed Directory path");
        }
        const auto extension = type == RecordType::Todo ? ".toml" : ".md";
        if (path.extension() == extension) {
          if (!fs::is_regular_file(status))
            return fail(persistence::FileErrorCode::InvalidPath, path,
                        "Formal Entry is not a regular file");
          if (auto checked = safe_path(root_, path); failure(checked)) return *failure(checked);
          const auto relative = path.lexically_relative(root_);
          if (std::find(validated_duplicates.begin(), validated_duplicates.end(), relative) !=
              validated_duplicates.end()) {
            // Both exact representations were independently checked against the
            // Ticket before this private candidate scan; do not publish the candidate.
            item.increment(iter_ec);
            continue;
          }
          codec::EntryCompatibility compatibility;
          if (type == RecordType::Log) {
            auto loaded = load_at<core::Log::Snapshot>(root_, type, path, false, &compatibility);
            if (failure(loaded)) return *failure(loaded);
            auto value = std::get<core::Log::Snapshot>(std::move(loaded));
            if (!entry_ids.insert(value.common.id.to_string()).second)
              return fail(StorageErrorCode::DuplicateId, path, "Duplicate stored Entry UUID");
            auto projection = std::get<LogMetadata>(metadata_from(value, relative));
            projection.read_only = !compatibility.writable();
            inventory.logs.push_back(std::move(projection));
          } else if (type == RecordType::Document) {
            auto loaded =
                load_at<core::Document::Snapshot>(root_, type, path, false, &compatibility);
            if (failure(loaded)) return *failure(loaded);
            auto value = std::get<core::Document::Snapshot>(std::move(loaded));
            if (!entry_ids.insert(value.common.id.to_string()).second)
              return fail(StorageErrorCode::DuplicateId, path, "Duplicate stored Entry UUID");
            auto projection = std::get<DocumentMetadata>(metadata_from(value, relative));
            projection.read_only = !compatibility.writable();
            inventory.documents.push_back(std::move(projection));
          } else {
            auto loaded = load_at<core::Todo::Snapshot>(root_, type, path, false, &compatibility);
            if (failure(loaded)) return *failure(loaded);
            auto value = std::get<core::Todo::Snapshot>(std::move(loaded));
            if (!entry_ids.insert(value.common.id.to_string()).second)
              return fail(StorageErrorCode::DuplicateId, path, "Duplicate stored Entry UUID");
            auto projection = std::get<TodoMetadata>(metadata_from(value, relative));
            projection.read_only = !compatibility.writable();
            inventory.todos.push_back(std::move(projection));
          }
        } else {
          note(path, "Unrelated object was not parsed");
        }
      }
      item.increment(iter_ec);
    }
    if (iter_ec)
      return fail(persistence::FileErrorCode::IoError, folder, "Could not enumerate folder",
                  iter_ec);
    return std::monostate{};
  };

  const fs::directory_iterator end;
  if (!scan_type) {
    fs::directory_iterator root_item{root_, ec};
    while (!ec && root_item != end) {
      const auto path = root_item->path();
      const auto name = path.filename();
      if (name != "logs" && name != "documents" && name != "todos")
        note(path, "Unrelated root object was not parsed");
      root_item.increment(ec);
    }
    if (ec)
      return fail(persistence::FileErrorCode::IoError, root_, "Could not enumerate Normal root",
                  ec);
  }
  for (auto type : {RecordType::Log, RecordType::Document, RecordType::Todo}) {
    if (scan_type && type != *scan_type) continue;
    if (directory_id) {
      const auto kind =
          type == RecordType::Document ? DirectoryKind::Document : DirectoryKind::Todo;
      codec::EntryCompatibility compatibility;
      auto loaded = load_directory_at(root_, kind, *directory_id, false, &compatibility);
      if (failure(loaded)) return *failure(loaded);
      auto value = std::get<core::Directory::Snapshot>(std::move(loaded));
      entry_ids.insert(value.id.to_string());
      const auto folder = root_ / module_name(type) / directory_id->to_string();
      auto metadata = metadata_from(value, folder.lexically_relative(root_));
      metadata.read_only = !compatibility.writable();
      inventory.directories.push_back(std::move(metadata));
      if (auto visited = visit_files(type, folder, true); failure(visited))
        return *failure(visited);
      continue;
    }
    const auto base = root_ / module_name(type);
    if (auto checked = safe_path(root_, base, true); failure(checked)) return *failure(checked);
    const auto status = fs::symlink_status(base, ec);
    if (ec == std::errc::no_such_file_or_directory || status.type() == fs::file_type::not_found) {
      ec.clear();
      continue;
    }
    if (ec) return fail(persistence::FileErrorCode::IoError, base, "Could not inspect module", ec);
    if (!fs::is_directory(status))
      return fail(persistence::FileErrorCode::InvalidPath, base, "Module is not a directory");
    if (auto visited = visit_files(type, base, false); failure(visited)) return *failure(visited);
    if (type == RecordType::Log) continue;
    fs::directory_iterator item{base, ec};
    while (!ec && item != end) {
      const auto folder = item->path();
      const auto folder_status = item->symlink_status(ec);
      if (ec) break;
      if (fs::is_directory(folder_status)) {
        const auto folder_id = core::Id::parse(folder.filename().string());
        if (!folder_id || folder_id->to_string() != folder.filename().string()) {
          auto managed = unknown_folder_has_managed_file(folder, type);
          if (failure(managed)) return *failure(managed);
          if (std::get<bool>(managed))
            return fail(StorageErrorCode::InvalidLayout, folder,
                        "Unexpected folder contains formal Entry files or Directory metadata");
          note(folder, "Unrelated folder was not traversed");
        } else {
          const auto kind =
              type == RecordType::Document ? DirectoryKind::Document : DirectoryKind::Todo;
          codec::EntryCompatibility compatibility;
          auto loaded = load_directory_at(root_, kind, *folder_id, false, &compatibility);
          if (failure(loaded)) return *failure(loaded);
          auto value = std::get<core::Directory::Snapshot>(std::move(loaded));
          if (!entry_ids.insert(value.id.to_string()).second)
            return fail(StorageErrorCode::DuplicateId, folder, "Duplicate stored Entry UUID");
          auto metadata = metadata_from(value, folder.lexically_relative(root_));
          metadata.read_only = !compatibility.writable();
          inventory.directories.push_back(std::move(metadata));
          if (recursive) {
            if (auto visited = visit_files(type, folder, true); failure(visited))
              return *failure(visited);
          }
        }
      }
      item.increment(ec);
    }
    if (ec)
      return fail(persistence::FileErrorCode::IoError, base, "Could not enumerate Directories", ec);
  }
  auto by_path = [](const auto& a, const auto& b) { return a.relative_path < b.relative_path; };
  std::sort(inventory.logs.begin(), inventory.logs.end(), by_path);
  std::sort(inventory.documents.begin(), inventory.documents.end(), by_path);
  std::sort(inventory.todos.begin(), inventory.todos.end(), by_path);
  std::sort(inventory.directories.begin(), inventory.directories.end(),
            [](const auto& a, const auto& b) { return a.relative_path < b.relative_path; });
  std::sort(inventory.diagnostics.begin(), inventory.diagnostics.end(),
            [](const auto& a, const auto& b) { return a.path < b.path; });
  return inventory;
}

StorageResult<std::size_t>
NormalRepository::count_entries(RecordType type, std::optional<core::Id> directory) const {
  if (static_cast<unsigned>(type) > 2 || (type == RecordType::Log && directory))
    return fail(StorageErrorCode::InvalidLayout, root_, "Invalid count scope");
  auto folder = root_ / module_name(type);
  if (directory) folder /= directory->to_string();
  if (auto checked = safe_path(root_, folder, !directory); failure(checked))
    return *failure(checked);
  std::error_code ec;
  fs::directory_iterator item(folder, ec), end;
  if (!directory && ec == std::errc::no_such_file_or_directory) return std::size_t{0};
  std::size_t count = 0;
  while (!ec && item != end) {
    ++count;
    item.increment(ec);
  }
  if (ec)
    return fail(persistence::FileErrorCode::IoError, folder, "Could not count directory entries",
                ec);
  return count;
}

} // namespace folio::core::storage
