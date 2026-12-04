#include <folio/persistence/persistence.hpp>
#include <folio/io/handle.hpp>
#include <folio/io/path.hpp>
#include "persistence/internal/atomic_write.hpp"
#include "persistence/internal/filesystem_test_hooks.hpp"

#include <array>
#include <cerrno>
#include <optional>
#include <sodium.h>
#include <stdexcept>
#include <utility>

namespace folio::persistence {
namespace fs = std::filesystem;
namespace {
FileError error(FileErrorCode code, const fs::path& path, std::string message,
                std::error_code system_error = {}, bool replacement_completed = false) {
  return {code, path, std::move(message), system_error, replacement_completed};
}

fs::path temporary_prefix(const fs::path& destination) {
  fs::path prefix{"."};
  prefix += destination.filename();
  prefix += ".tmp-";
  return prefix;
}

// UUIDv4-shaped random staging suffix; unrelated to Entry identity.
std::string random_suffix() {
  static const bool initialized = sodium_init() >= 0;
  if (!initialized) throw std::runtime_error("Could not initialize random source");
  std::array<unsigned char, 16> bytes{};
  randombytes_buf(bytes.data(), bytes.size());
  bytes[6] = (bytes[6] & 0x0f) | 0x40;
  bytes[8] = (bytes[8] & 0x3f) | 0x80;
  constexpr char hex[] = "0123456789abcdef";
  std::string suffix;
  suffix.reserve(36);
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    if (i == 4 || i == 6 || i == 8 || i == 10) suffix += '-';
    suffix += hex[bytes[i] >> 4];
    suffix += hex[bytes[i] & 15];
  }
  return suffix;
}

fs::path temporary_name(const fs::path& destination) {
  auto name = temporary_prefix(destination);
  name += random_suffix();
  return name;
}

std::variant<std::monostate, FileError> check_pending_temporary(const fs::path& parent,
                                                                const fs::path& destination) {
  const auto prefix = temporary_prefix(destination).native();
  std::error_code ec;
  fs::directory_iterator item{parent, ec};
  const fs::directory_iterator end;
  while (!ec && item != end) {
    const auto name = item->path().filename().native();
    if (name.size() >= prefix.size() &&
        io::component_equal(fs::path{name.substr(0, prefix.size())}, fs::path{prefix})) {
      return error(FileErrorCode::RecoveryRequired, destination,
                   "An existing temporary file must be resolved before writing this entry");
    }
    item.increment(ec);
  }
  if (ec)
    return error(FileErrorCode::IoError, destination, "Could not inspect temporary files", ec);
  return std::monostate{};
}

using io::FileHandle;
// Protocol-owned staging cleanup only. FileHandle itself never removes names.
struct TemporaryFile {
  const FileHandle& directory;
  std::optional<FileHandle> file;
  fs::path name;
  bool owned = false;
  ~TemporaryFile() {
    file.reset();
    if (owned) {
      // Best-effort runtime cleanup must not replace an exception already in flight.
      try {
        (void)directory.remove_file(name);
      } catch (...) {
      }
    }
  }
};
std::error_code synchronize(const FileHandle& file, internal::SyncFile override) {
  if (io::supports_directory_sync() && override) {
    if (!override(static_cast<int>(file.native_handle())))
      return errno ? std::error_code{errno, std::generic_category()}
                   : std::make_error_code(std::errc::io_error);
    return {};
  }
  return file.sync();
}
thread_local internal::SyncFile atomic_test_sync = nullptr;
thread_local internal::SyncFile lifecycle_test_sync = nullptr;
std::error_code lifecycle_sync(const FileHandle& file) {
  return synchronize(file, lifecycle_test_sync);
}
bool already_exists(const std::error_code& ec) {
  return ec == std::errc::file_exists || ec.default_error_condition() == std::errc::file_exists;
}
std::variant<std::monostate, FileError> validate_lifecycle_file_path(const fs::path& path) {
  if (!path.is_absolute() || io::has_nul(path) || path != path.lexically_normal() ||
      path.filename().empty() || path.filename() == "." || path.filename() == "..")
    return error(FileErrorCode::InvalidPath, path, "Expected canonical absolute file path");
  auto current = path.root_path();
  for (const auto& component : path.parent_path().relative_path()) {
    current /= component;
    std::error_code ec;
    const auto status = fs::symlink_status(current, ec);
    if (ec) return error(FileErrorCode::IoError, current, "Could not inspect file parent", ec);
    if (!fs::is_directory(status) || fs::is_symlink(status))
      return error(FileErrorCode::InvalidPath, current, "Unsafe file parent");
    if (!io::supports_directory_sync()) {
      if (auto problem = io::check_directory(current))
        return error(FileErrorCode::InvalidPath, current, "Unsafe file parent", problem);
    }
  }
  return std::monostate{};
}
} // namespace
namespace internal {
SyncFile set_atomic_sync_for_testing(SyncFile sync) noexcept {
  return std::exchange(atomic_test_sync, sync);
}
SyncFile set_lifecycle_sync_for_testing(SyncFile sync) noexcept {
  return std::exchange(lifecycle_test_sync, sync);
}
std::variant<std::monostate, FileError>
write_file_atomic(const fs::path& path, std::span<const std::byte> contents, bool create_only,
                  SyncFile sync, const io::FileHandle* locked_parent,
                  std::string_view staging_identity, StagingFailurePolicy failure_policy) {
  if (path.empty() || io::has_nul(path) || path.filename().empty() || path.filename() == "." ||
      path.filename() == "..")
    return error(FileErrorCode::InvalidPath, path, "Expected a file path without NUL bytes");
  const auto parent = path.has_parent_path() ? path.parent_path() : fs::path{"."};
  std::optional<FileHandle> owned_directory;
  if (!locked_parent) {
    auto opened = FileHandle::directory(parent);
    if (auto* ec = std::get_if<std::error_code>(&opened))
      return error(FileErrorCode::IoError, path, "Could not open parent directory", *ec);
    owned_directory.emplace(std::get<FileHandle>(std::move(opened)));
    if (auto ec = owned_directory->lock_directory())
      return error(FileErrorCode::IoError, path, "Could not lock parent directory", ec);
  }
  const auto& directory = locked_parent ? *locked_parent : *owned_directory;
  auto pending = check_pending_temporary(parent, path);
  if (auto* failure = std::get_if<FileError>(&pending)) return *failure;
  const auto filename = path.filename();
  auto inspected = directory.inspect(filename);
  if (auto* ec = std::get_if<std::error_code>(&inspected))
    return error(FileErrorCode::IoError, path, "Could not inspect destination", *ec);
  auto kind = std::get<fs::file_type>(inspected);
  if (kind != fs::file_type::not_found) {
    if (kind != fs::file_type::regular)
      return error(FileErrorCode::InvalidPath, path, "Destination must be a regular file");
    if (create_only)
      return error(FileErrorCode::IoError, path, "Destination already exists",
                   std::make_error_code(std::errc::file_exists));
  } else if (!create_only) {
    return error(FileErrorCode::IoError, path, "Destination does not exist",
                 std::make_error_code(std::errc::no_such_file_or_directory));
  }
  TemporaryFile temporary{directory};
  for (int attempt = 0; attempt < 128; ++attempt) {
    temporary.name =
        staging_identity.empty()
            ? temporary_name(path)
            : fs::path{temporary_prefix(path).native() + fs::path{staging_identity}.native()};
    if (io::component_equal(temporary.name, filename)) continue;
    auto created = directory.create_file(temporary.name);
    if (auto* ec = std::get_if<std::error_code>(&created)) {
      if (!staging_identity.empty() || !already_exists(*ec))
        return error(FileErrorCode::IoError, path, "Could not create temporary file", *ec);
    } else {
      temporary.file.emplace(std::get<FileHandle>(std::move(created)));
      temporary.owned = true;
      break;
    }
  }
  if (!temporary.owned)
    return error(FileErrorCode::IoError, path, "Could not allocate an exclusive temporary file");
  // A caller-owned responsibility may arise even when a sync outcome is
  // uncertain. Preserve its allocated bytes rather than letting runtime cleanup
  // abandon them; the caller's explicit protocol decides safe reconciliation.
  if (failure_policy == StagingFailurePolicy::Preserve) temporary.owned = false;
  if (auto ec = temporary.file->write(contents))
    return error(FileErrorCode::IoError, path, "Could not write temporary file", ec);
  if (auto ec = synchronize(*temporary.file, sync))
    return error(FileErrorCode::IoError, path, "Could not sync temporary file", ec);
  if (auto ec = temporary.file->close())
    return error(FileErrorCode::IoError, path, "Could not close temporary file", ec);
  if (io::supports_directory_sync()) {
    if (auto sync_error = synchronize(directory, sync)) {
      if (failure_policy == StagingFailurePolicy::Preserve)
        return error(FileErrorCode::DurabilityFailure, path,
                     "Staging durability unconfirmed; staged information retained", sync_error);
      if (auto ec = directory.remove_file(temporary.name))
        return error(FileErrorCode::IoError, path,
                     "Could not remove temporary file after staging sync failed", ec);
      temporary.owned = false;
      if (auto ec = synchronize(directory, sync))
        return error(FileErrorCode::DurabilityFailure, path,
                     "Temporary file removed but directory cleanup sync failed", ec);
      return error(FileErrorCode::DurabilityFailure, path,
                   "Could not sync staged temporary file's directory; temporary file removed",
                   sync_error);
    }
  }
  if (auto ec = directory.publish(temporary.name, filename, !create_only))
    return error(FileErrorCode::IoError, path, "Could not publish destination", ec);
  // POSIX create leaves a staging hard link; Windows move consumes it.
  if (!create_only || !io::supports_directory_sync()) temporary.owned = false;
  if (io::supports_directory_sync()) {
    if (auto sync_error = synchronize(directory, sync)) {
      if (failure_policy == StagingFailurePolicy::Preserve)
        return error(FileErrorCode::DurabilityFailure, path,
                     "Publication durability unconfirmed; staged information retained", sync_error,
                     true);
      if (create_only) {
        if (auto ec = directory.remove_file(temporary.name))
          return error(FileErrorCode::DurabilityFailure, path,
                       "Publication sync failed and temporary link could not be removed", ec, true);
        temporary.owned = false;
        if (auto ec = synchronize(directory, sync))
          return error(FileErrorCode::DurabilityFailure, path,
                       "Temporary link removed but directory cleanup sync failed", ec, true);
      }
      return error(FileErrorCode::DurabilityFailure, path,
                   "Publication completed but parent directory sync failed", sync_error, true);
    }
    if (create_only) {
      if (auto ec = directory.remove_file(temporary.name)) {
        auto failure = error(FileErrorCode::IoError, path,
                             "Created destination but could not remove temporary link", ec, true);
        failure.durability_confirmed = true;
        return failure;
      }
    }
    temporary.owned = false;
    if (create_only) {
      if (auto ec = synchronize(directory, sync)) {
        auto failure =
            error(FileErrorCode::DurabilityFailure, path,
                  "Creation is durable but temporary link removal could not be synced", ec, true);
        failure.durability_confirmed = true;
        return failure;
      }
    }
  }
  return std::monostate{};
}
} // namespace internal
std::variant<std::monostate, FileError> create_file_atomic(const fs::path& path,
                                                           std::span<const std::byte> contents) {
  return internal::write_file_atomic(path, contents, true, atomic_test_sync);
}
std::variant<std::monostate, FileError>
create_file_atomic_locked(const fs::path& path, std::span<const std::byte> contents,
                          const io::FileHandle& locked_parent,
                          StagingFailurePolicy failure_policy) {
  return internal::write_file_atomic(path, contents, true, atomic_test_sync, &locked_parent, {},
                                     failure_policy);
}
std::variant<std::monostate, FileError> check_no_pending_staging(const fs::path& destination) {
  if (destination.empty() || io::has_nul(destination) || destination.filename().empty())
    return error(FileErrorCode::InvalidPath, destination, "Expected a destination path");
  return check_pending_temporary(
      destination.has_parent_path() ? destination.parent_path() : fs::path{"."}, destination);
}
std::variant<std::monostate, FileError> create_file_atomic_owned(const fs::path& path,
                                                                 std::string_view contents,
                                                                 const core::Id& staging_identity) {
  return internal::write_file_atomic(path,
                                     std::as_bytes(std::span{contents.data(), contents.size()}),
                                     true, atomic_test_sync, nullptr, staging_identity.to_string());
}
std::variant<std::monostate, FileError>
replace_file_atomic_owned(const fs::path& path, std::string_view contents,
                          const core::Id& staging_identity) {
  return internal::write_file_atomic(
      path, std::as_bytes(std::span{contents.data(), contents.size()}), false, atomic_test_sync,
      nullptr, staging_identity.to_string());
}
std::variant<std::monostate, FileError>
discard_owned_creation_staging(const fs::path& path, const core::Id& staging_identity) {
  if (path.empty() || io::has_nul(path) || path.filename().empty() || path.filename() == "." ||
      path.filename() == "..")
    return error(FileErrorCode::InvalidPath, path, "Expected a safe destination path");
  auto opened = FileHandle::directory(path.parent_path(), true);
  if (auto* ec = std::get_if<std::error_code>(&opened))
    return error(FileErrorCode::IoError, path, "Cannot open staging parent", *ec);
  auto directory = std::get<FileHandle>(std::move(opened));
  if (auto ec = directory.lock_directory())
    return error(FileErrorCode::IoError, path, "Cannot lock staging parent", ec);
  const auto name =
      fs::path{temporary_prefix(path).native() + fs::path{staging_identity.to_string()}.native()};
  auto inspected = directory.inspect(name);
  if (auto* ec = std::get_if<std::error_code>(&inspected))
    return error(FileErrorCode::IoError, path, "Cannot inspect owned staging", *ec);
  auto kind = std::get<fs::file_type>(inspected);
  if (kind != fs::file_type::not_found && kind != fs::file_type::regular)
    return error(FileErrorCode::InvalidPath, path, "Owned staging is not a regular file");
  if (kind == fs::file_type::regular)
    if (auto ec = directory.remove_file(name))
      return error(FileErrorCode::IoError, path, "Cannot remove owned staging", ec);
  if (auto ec = synchronize(directory, lifecycle_test_sync))
    return error(FileErrorCode::DurabilityFailure, path, "Cannot confirm staging removal", ec,
                 kind == fs::file_type::regular);
  return std::monostate{};
}
std::variant<std::monostate, FileError> replace_file_atomic(const fs::path& path,
                                                            std::span<const std::byte> contents) {
  return internal::write_file_atomic(path, contents, false, atomic_test_sync);
}
std::variant<std::monostate, FileError> create_directories_durable(const fs::path& path) {
  if (!path.is_absolute() || io::has_nul(path) || path != path.lexically_normal())
    return error(FileErrorCode::InvalidPath, path, "Expected canonical absolute directory path");
  if (!io::supports_directory_sync()) {
    auto current = path.root_path();
    for (const auto& component : path.relative_path()) {
      current /= component;
      std::error_code ec;
      fs::create_directory(current, ec);
      if (ec) return error(FileErrorCode::IoError, current, "Could not create directory", ec);
      if (auto problem = io::check_directory(current))
        return error(FileErrorCode::InvalidPath, current, "Unsafe directory component", problem);
    }
    return std::monostate{};
  }
  auto opened = FileHandle::directory(path.root_path());
  if (auto* ec = std::get_if<std::error_code>(&opened))
    return error(FileErrorCode::IoError, path, "Could not open filesystem root", *ec);
  auto directory = std::get<FileHandle>(std::move(opened));
  for (const auto& component : path.relative_path()) {
    if (component == "." || component == "..")
      return error(FileErrorCode::InvalidPath, path, "Unsafe directory component");
    if (auto ec = directory.create_directory(component); ec && !already_exists(ec))
      return error(FileErrorCode::IoError, path, "Could not create directory", ec);
    auto child = directory.child_directory(component);
    if (auto* ec = std::get_if<std::error_code>(&child)) {
      auto code =
          *ec == std::errc::too_many_symbolic_link_levels || *ec == std::errc::not_a_directory
              ? FileErrorCode::InvalidPath
              : FileErrorCode::IoError;
      return error(code, path, "Could not open safe directory component", *ec);
    }
    if (auto ec = lifecycle_sync(directory))
      return error(FileErrorCode::DurabilityFailure, path, "Could not sync directory link", ec);
    directory = std::get<FileHandle>(std::move(child));
  }
  if (auto ec = lifecycle_sync(directory))
    return error(FileErrorCode::DurabilityFailure, path, "Could not sync directory", ec);
  return std::monostate{};
}
std::variant<std::monostate, FileError> create_empty_file_durable(const fs::path& path) {
  auto valid = validate_lifecycle_file_path(path);
  if (auto* failure = std::get_if<FileError>(&valid)) return *failure;
  auto opened = FileHandle::directory(path.parent_path(), true);
  if (auto* ec = std::get_if<std::error_code>(&opened))
    return error(FileErrorCode::IoError, path, "Could not open empty-file parent", *ec);
  auto directory = std::get<FileHandle>(std::move(opened));
  auto created = directory.create_file(path.filename(), true);
  if (auto* ec = std::get_if<std::error_code>(&created))
    return error(FileErrorCode::IoError, path, "Could not exclusively create empty file", *ec);
  auto file = std::get<FileHandle>(std::move(created));
  // Presence must survive failed sync; destruction only closes the handle.
  if (auto ec = lifecycle_sync(file))
    return error(FileErrorCode::DurabilityFailure, path, "Empty file published but sync failed", ec,
                 true);
  if (io::supports_directory_sync()) {
    if (auto ec = lifecycle_sync(directory))
      return error(FileErrorCode::DurabilityFailure, path,
                   "Empty file published but parent sync failed", ec, true);
  }
  return std::monostate{};
}
std::variant<std::monostate, FileError> sync_regular_file(const fs::path& path) {
  auto valid = validate_lifecycle_file_path(path);
  if (auto* failure = std::get_if<FileError>(&valid)) return *failure;
  auto opened = FileHandle::regular(path);
  if (auto* ec = std::get_if<std::error_code>(&opened))
    return error(*ec == std::errc::invalid_argument ? FileErrorCode::InvalidPath
                                                    : FileErrorCode::IoError,
                 path, "Could not open regular file for sync", *ec);
  if (auto ec = lifecycle_sync(std::get<FileHandle>(opened)))
    return error(FileErrorCode::DurabilityFailure, path, "Could not sync file", ec);
  return std::monostate{};
}
std::variant<std::monostate, FileError> remove_file_durable(const fs::path& path) {
  auto valid = validate_lifecycle_file_path(path);
  if (auto* failure = std::get_if<FileError>(&valid)) return *failure;
  std::error_code ec;
  auto status = fs::symlink_status(path, ec);
  if (ec && ec != std::errc::no_such_file_or_directory)
    return error(FileErrorCode::IoError, path, "Could not inspect removal target", ec);
  const bool exists = fs::exists(status);
  if (exists && (!fs::is_regular_file(status) || fs::is_symlink(status)))
    return error(FileErrorCode::InvalidPath, path, "Removal target must be a regular file");
  auto opened = FileHandle::directory(path.parent_path(), true);
  if (auto* problem = std::get_if<std::error_code>(&opened))
    return error(FileErrorCode::IoError, path, "Could not open removal parent", *problem);
  auto directory = std::get<FileHandle>(std::move(opened));
  if (exists) {
    if (auto problem = directory.remove_file(path.filename()))
      return error(FileErrorCode::IoError, path, "Could not remove file", problem);
  }
  if (io::supports_directory_sync()) {
    if (auto problem = lifecycle_sync(directory))
      return error(FileErrorCode::DurabilityFailure, path, "File removed but parent sync failed",
                   problem, exists);
  }
  return std::monostate{};
}
std::variant<std::monostate, FileError> sync_directory(const fs::path& path) {
  auto valid = validate_lifecycle_file_path(path / "namespace-check");
  if (auto* failure = std::get_if<FileError>(&valid)) return *failure;
  if (!io::supports_directory_sync())
    return error(FileErrorCode::DurabilityFailure, path,
                 "Directory durability is unsupported on this platform");
  auto opened = FileHandle::directory(path, true);
  if (auto* ec = std::get_if<std::error_code>(&opened))
    return error(FileErrorCode::IoError, path, "Could not open directory", *ec);
  if (auto ec = lifecycle_sync(std::get<FileHandle>(opened)))
    return error(FileErrorCode::DurabilityFailure, path, "Could not sync directory", ec);
  return std::monostate{};
}
std::variant<std::monostate, FileError> move_directory_durable(const fs::path& source,
                                                               const fs::path& destination) {
  for (const auto& path : {source, destination}) {
    auto valid = validate_lifecycle_file_path(path);
    if (auto* failure = std::get_if<FileError>(&valid)) return *failure;
  }
  std::error_code ec;
  auto source_status = fs::symlink_status(source, ec);
  if (ec || !fs::is_directory(source_status) || fs::is_symlink(source_status))
    return error(FileErrorCode::InvalidPath, source, "Expected safe source directory", ec);
  auto target_status = fs::symlink_status(destination, ec);
  if (ec && ec != std::errc::no_such_file_or_directory)
    return error(FileErrorCode::IoError, destination, "Could not inspect destination", ec);
  if (fs::exists(target_status))
    return error(FileErrorCode::InvalidPath, destination, "Destination exists",
                 std::make_error_code(std::errc::file_exists));
  if (!io::supports_directory_sync()) {
    return error(FileErrorCode::DurabilityFailure, destination,
                 "Directory durability is unsupported on this platform");
  } else {
    if (auto problem = io::rename_path(source, destination))
      return error(FileErrorCode::IoError, destination, "Could not move directory", problem);
    for (const auto& parent : {destination.parent_path(), source.parent_path()}) {
      auto synced = sync_directory(parent);
      if (auto* failure = std::get_if<FileError>(&synced)) {
        failure->replacement_completed = true;
        return *failure;
      }
    }
    return std::monostate{};
  }
}

std::variant<std::monostate, FileError> remove_empty_directory_durable(const fs::path& path) {
  auto valid = validate_lifecycle_file_path(path);
  if (auto* failure = std::get_if<FileError>(&valid)) return *failure;
  if (!io::supports_directory_sync()) {
    return error(FileErrorCode::DurabilityFailure, path,
                 "Directory durability is unsupported on this platform");
  } else {
    auto problem = io::remove_empty_directory(path);
    bool removed = !problem;
    if (problem && problem != std::errc::no_such_file_or_directory)
      return error(FileErrorCode::IoError, path, "Could not remove empty directory", problem);
    auto synced = sync_directory(path.parent_path());
    if (auto* failure = std::get_if<FileError>(&synced)) {
      failure->replacement_completed = removed;
      return *failure;
    }
    return std::monostate{};
  }
}

} // namespace folio::persistence
