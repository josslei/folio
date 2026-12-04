#pragma once
#include <folio/core/types.hpp>
#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <variant>

namespace folio::io {
class FileHandle;
}

namespace folio::persistence {
enum class FileErrorCode { InvalidPath, IoError, DurabilityFailure, RecoveryRequired };
struct FileError {
  FileErrorCode code;
  std::filesystem::path path;
  std::string message;
  std::error_code system_error;
  // Publication occurred; the name covers creation/replacement/removal alike.
  // This flag alone does not confirm the operation's required durability.
  bool replacement_completed = false;
  // Required destination publication sync succeeded; later artifact cleanup may fail.
  bool durability_confirmed = false;
};
// Contents are opaque bytes: no text encoding, parsing, or encryption occurs
// here. Normal storage can pass serialized text, and Vault can pass an already
// encrypted binary envelope to these same operations.
// The parent directory must already exist. Create fails if the destination
// exists; replace fails if it does not. Both reject directories and symlinks.
// Temporary names are .<destination-filename>.tmp-<random-uuid>. A pending temp
// blocks subsequent writes to that entry. Cooperating writers lock the parent
// directory; a busy directory causes an error. External writers must be excluded.
// On POSIX, the temporary file and its directory are synced before publication,
// then the directory is synced again. Create publishes by linking the staged
// file; replace consumes the temporary name during rename. If a sync fails,
// the operation attempts to remove its own temporary file before returning.
// Cleanup can itself fail, and a crash can leave a temporary file for recovery.
// A failure after publication requires caller reconciliation before further
// writes; recovery is outside this API. A successful rename is not rolled back
// by a failed sync.
[[nodiscard]] std::variant<std::monostate, FileError>
create_file_atomic(const std::filesystem::path& path, std::span<const std::byte> contents);
[[nodiscard]] std::variant<std::monostate, FileError>
replace_file_atomic(const std::filesystem::path& path, std::span<const std::byte> contents);

/// Failure cleanup policy for callers whose staged bytes may already carry a
/// durable responsibility. Preserve retains allocated staging on failure (even
/// before durability can be confirmed); explicit owner reconciliation is required.
/// Successful publication still cleans its redundant stage after durability.
enum class StagingFailurePolicy { Cleanup, Preserve };

/// Same atomic no-overwrite protocol, using a borrowed already-locked parent.
/// Caller must hold its exclusive lock throughout, and path must name a child of
/// that exact directory. No second lock is acquired or released by this operation.
[[nodiscard]] std::variant<std::monostate, FileError>
create_file_atomic_locked(const std::filesystem::path& path, std::span<const std::byte> contents,
                          const io::FileHandle& locked_parent,
                          StagingFailurePolicy failure_policy = StagingFailurePolicy::Cleanup);

/// Conservative protocol inspection. Any matching pending stage refuses further
/// publication; does not interpret or delete its contents. Caller coordinates writers.
[[nodiscard]] std::variant<std::monostate, FileError>
check_no_pending_staging(const std::filesystem::path& destination);
/// Atomic create with a caller-persisted exclusive staging identity. Same protocol
/// and conservative refusal as create_file_atomic; never reuses an existing stage.
/// Caller must prevent reuse for another operation; retry requires durable
/// reconciliation of its previous staging allocation.
[[nodiscard]] std::variant<std::monostate, FileError>
create_file_atomic_owned(const std::filesystem::path& path, std::string_view contents,
                         const core::Id& staging_identity);
/// Atomic replacement using a previously persisted staging identity. Ownership
/// and preservation of intended bytes are the caller's responsibility. Existing
/// unrelated staging remains a conservative write refusal.
[[nodiscard]] std::variant<std::monostate, FileError>
replace_file_atomic_owned(const std::filesystem::path& path, std::string_view contents,
                          const core::Id& staging_identity);
/// Explicitly discard only the stage allocated by the above identity, synchronizing
/// its parent even on absence. Caller must establish ownership and independent
/// preservation of protected information first; names/content alone are not authority.
/// Does not publish, inspect or discard any other pending artifact or destination.
/// FileError::replacement_completed refers only to staging removal in this API.
[[nodiscard]] std::variant<std::monostate, FileError>
discard_owned_creation_staging(const std::filesystem::path& path, const core::Id& staging_identity);

// Lifecycle-only durability helpers. Absolute paths without symlink components
// are required; callers exclude concurrent external changes. Directory creation
// syncs every ancestor link on POSIX, including existing links (safe retry after
// a prior failed sync). File sync/removal reject non-regular files and symlinks.
// Removal syncs the parent even if the file is already absent, permitting retry
// after unlink succeeded but its directory sync failed. replacement_completed
// means the unlink happened, not that its durability was confirmed.
// Windows flushes file contents; directory creation/deletion metadata has no
// portable flush guarantee through these APIs. See architecture durability notes.
[[nodiscard]] std::variant<std::monostate, FileError>
create_directories_durable(const std::filesystem::path& path);
// Presence-only files need no staged payload: exclusive creation avoids orphan
// staging files blocking the next lifecycle attempt. Existing files are never
// overwritten. A failed sync leaves the published empty file conservatively.
[[nodiscard]] std::variant<std::monostate, FileError>
create_empty_file_durable(const std::filesystem::path& path);
[[nodiscard]] std::variant<std::monostate, FileError>
sync_regular_file(const std::filesystem::path& path);
[[nodiscard]] std::variant<std::monostate, FileError>
remove_file_durable(const std::filesystem::path& path);

/// Sync an existing safe directory (including its namespace changes). POSIX only;
/// Windows reports DurabilityFailure rather than claiming directory durability.
[[nodiscard]] std::variant<std::monostate, FileError>
sync_directory(const std::filesystem::path& path);
/// Move a directory to an absent destination, then sync both parents. Callers
/// exclusively coordinate both namespaces; concurrent external mutation is unsupported.
/// A post-rename error retains replacement_completed. Never rolls back publication.
[[nodiscard]] std::variant<std::monostate, FileError>
move_directory_durable(const std::filesystem::path& source,
                       const std::filesystem::path& destination);
/// Remove an empty directory, then sync its parent; absence is safely retryable.
[[nodiscard]] std::variant<std::monostate, FileError>
remove_empty_directory_durable(const std::filesystem::path& path);

inline std::variant<std::monostate, FileError> create_file_atomic(const std::filesystem::path& path,
                                                                  std::string_view contents) {
  return create_file_atomic(path, std::as_bytes(std::span{contents.data(), contents.size()}));
}
inline std::variant<std::monostate, FileError>
replace_file_atomic(const std::filesystem::path& path, std::string_view contents) {
  return replace_file_atomic(path, std::as_bytes(std::span{contents.data(), contents.size()}));
}
} // namespace folio::persistence
