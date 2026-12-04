#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <system_error>
#include <variant>

namespace folio::io {
/// Move-only native file/directory access. Destruction releases runtime resources
/// only; it provides no persistence, cleanup, or recovery policy. All child names
/// must be single safe components. Callers exclude external namespace changes.
class FileHandle {
public:
  FileHandle(FileHandle&&) noexcept;
  FileHandle& operator=(FileHandle&&) noexcept;
  ~FileHandle();
  /// Open directory access; optionally reject a symlink/reparse target.
  static std::variant<FileHandle, std::error_code> directory(const std::filesystem::path& path,
                                                             bool no_follow = false);
  /// Open an existing regular file without following its final symlink.
  static std::variant<FileHandle, std::error_code> regular(const std::filesystem::path& path);
  /// Open existing no-follow regular file for append and truncation. No sync.
  /// Callers serialize writers; Windows positions at EOF on acquisition.
  static std::variant<FileHandle, std::error_code> appendable(const std::filesystem::path& path);
  /// Change file length without synchronization. Caller owns truncation policy.
  std::error_code truncate(std::uint64_t length) const;
  /// Exclusively create a child file, never replace. POSIX mode is 0600.
  /// share_read permits Windows readers while the handle is live.
  std::variant<FileHandle, std::error_code> create_file(const std::filesystem::path& name,
                                                        bool share_read = false) const;
  /// Open a no-follow child directory, relative to the directory handle on POSIX.
  std::variant<FileHandle, std::error_code>
  child_directory(const std::filesystem::path& name) const;
  /// Create a child directory (0700 on POSIX); existing names return an error.
  std::error_code create_directory(const std::filesystem::path& name) const;
  /// Inspect a child without following its final symlink.
  std::variant<std::filesystem::file_type, std::error_code>
  inspect(const std::filesystem::path& name) const;
  /// Write all supplied opaque bytes; does not synchronize.
  std::error_code write(std::span<const std::byte> bytes) const;
  /// Synchronize this handle. Windows directory synchronization is unsupported.
  std::error_code sync() const;
  /// Release explicitly, reporting close errors; never retries an interrupted close.
  std::error_code close();
  /// Nonblocking exclusive cooperating directory lock. Windows uses a directory-
  /// identity named mutex; POSIX uses flock. Released on close/destruction.
  /// On Windows, acquire and release on the same thread (mutex ownership).
  std::error_code lock_directory();
  /// Publish a child: POSIX hard link without replacement, or atomic rename for
  /// replacement; Windows MoveFileExW with WRITE_THROUGH. No directory sync.
  std::error_code publish(const std::filesystem::path& staged,
                          const std::filesystem::path& destination, bool replace) const;
  /// Remove a child file; no synchronization or implicit retry.
  std::error_code remove_file(const std::filesystem::path& name) const;
  /// Borrowed native handle, solely for platform integration/testing. Never close.
  std::intptr_t native_handle() const noexcept;

private:
  struct State;
  explicit FileHandle(std::unique_ptr<State> state);
  std::unique_ptr<State> state_;
};

/// Platform directory durability availability; not a filesystem/hardware guarantee.
bool supports_directory_sync() noexcept;
/// Reject symlink/reparse directory targets. Does not validate ancestors.
std::error_code check_directory(const std::filesystem::path& path);
/// Rename namespace primitive; may replace an existing destination. Callers supply
/// destination policy and coordination. No synchronization or recovery protocol.
std::error_code rename_path(const std::filesystem::path& source,
                            const std::filesystem::path& destination);
/// Remove an empty directory, without synchronization; absence is an error.
std::error_code remove_empty_directory(const std::filesystem::path& path);
} // namespace folio::io
