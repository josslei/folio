#include <folio/io/handle.hpp>
#include <folio/io/path.hpp>

#include <algorithm>
#include <limits>
#include <utility>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace folio::io {
namespace fs = std::filesystem;
namespace {
std::error_code last_error() {
#ifdef _WIN32
  return {static_cast<int>(GetLastError()), std::system_category()};
#else
  return {errno, std::generic_category()};
#endif
}
bool child_name(const fs::path& name) {
  return !name.empty() && !has_nul(name) && name == name.filename() && name != "." && name != "..";
}
std::error_code invalid() {
  return std::make_error_code(std::errc::invalid_argument);
}
} // namespace
struct FileHandle::State {
  fs::path path;
  bool directory = false;
#ifdef _WIN32
  HANDLE value = INVALID_HANDLE_VALUE;
  HANDLE mutex = nullptr;
  bool locked = false;
  ~State() {
    if (locked) ReleaseMutex(mutex);
    if (mutex) CloseHandle(mutex);
    if (value != INVALID_HANDLE_VALUE) CloseHandle(value);
  }
#else
  int value = -1;
  ~State() {
    if (value != -1) ::close(value);
  }
#endif
};
FileHandle::FileHandle(std::unique_ptr<State> state) : state_(std::move(state)) {}
FileHandle::~FileHandle() = default;
FileHandle::FileHandle(FileHandle&&) noexcept = default;
FileHandle& FileHandle::operator=(FileHandle&&) noexcept = default;
std::variant<FileHandle, std::error_code> FileHandle::directory(const fs::path& path,
                                                                bool no_follow) {
  if (path.empty() || has_nul(path)) return invalid();
  auto state = std::make_unique<State>();
  state->path = path;
  state->directory = true;
#ifdef _WIN32
  state->value = CreateFileW(
      path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
      nullptr, OPEN_EXISTING,
      FILE_FLAG_BACKUP_SEMANTICS | (no_follow ? FILE_FLAG_OPEN_REPARSE_POINT : 0), nullptr);
  if (state->value == INVALID_HANDLE_VALUE) return last_error();
  BY_HANDLE_FILE_INFORMATION info{};
  if (!GetFileInformationByHandle(state->value, &info)) return last_error();
  if (!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
      (no_follow && (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)))
    return invalid();
#else
  state->value =
      ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | (no_follow ? O_NOFOLLOW : 0));
  if (state->value == -1) return last_error();
#endif
  return FileHandle{std::move(state)};
}
std::variant<FileHandle, std::error_code> FileHandle::regular(const fs::path& path) {
  if (path.empty() || has_nul(path)) return invalid();
  auto state = std::make_unique<State>();
  state->path = path;
#ifdef _WIN32
  state->value = CreateFileW(path.c_str(), GENERIC_WRITE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                             OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  if (state->value == INVALID_HANDLE_VALUE) return last_error();
  BY_HANDLE_FILE_INFORMATION info{};
  if (!GetFileInformationByHandle(state->value, &info)) return last_error();
  if (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
    return invalid();
#else
  state->value = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
  if (state->value == -1) return last_error();
  struct stat info{};
  if (fstat(state->value, &info) != 0) return last_error();
  if (!S_ISREG(info.st_mode)) return invalid();
#endif
  return FileHandle{std::move(state)};
}
std::variant<FileHandle, std::error_code> FileHandle::appendable(const fs::path& path) {
  if (path.empty() || has_nul(path)) return invalid();
  auto state = std::make_unique<State>();
  state->path = path;
#ifdef _WIN32
  state->value = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                             FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  if (state->value == INVALID_HANDLE_VALUE) return last_error();
  BY_HANDLE_FILE_INFORMATION info{};
  if (!GetFileInformationByHandle(state->value, &info)) return last_error();
  if (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
    return invalid();
  LARGE_INTEGER end{};
  if (!SetFilePointerEx(state->value, end, nullptr, FILE_END)) return last_error();
#else
  state->value = ::open(path.c_str(), O_WRONLY | O_APPEND | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
  if (state->value == -1) return last_error();
  struct stat info{};
  if (fstat(state->value, &info) != 0) return last_error();
  if (!S_ISREG(info.st_mode)) return invalid();
#endif
  return FileHandle{std::move(state)};
}
std::error_code FileHandle::truncate(std::uint64_t length) const {
  if (length > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
    return invalid();
#ifdef _WIN32
  LARGE_INTEGER position{};
  position.QuadPart = static_cast<LONGLONG>(length);
  if (!SetFilePointerEx(state_->value, position, nullptr, FILE_BEGIN) ||
      !SetEndOfFile(state_->value))
    return last_error();
#else
  if (length > static_cast<std::uint64_t>(std::numeric_limits<off_t>::max())) return invalid();
  if (ftruncate(state_->value, static_cast<off_t>(length)) != 0) return last_error();
#endif
  return {};
}
std::variant<FileHandle, std::error_code> FileHandle::create_file(const fs::path& name,
                                                                  bool share_read) const {
  if (!child_name(name)) return invalid();
  auto child = std::make_unique<State>();
  child->path = state_->path / name;
#ifdef _WIN32
  child->value = CreateFileW(child->path.c_str(), GENERIC_WRITE, share_read ? FILE_SHARE_READ : 0,
                             nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (child->value == INVALID_HANDLE_VALUE) return last_error();
#else
  child->value = openat(state_->value, name.c_str(),
                        O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (child->value == -1) return last_error();
#endif
  return FileHandle{std::move(child)};
}
std::variant<FileHandle, std::error_code> FileHandle::child_directory(const fs::path& name) const {
  if (!child_name(name)) return invalid();
#ifdef _WIN32
  return directory(state_->path / name, true);
#else
  auto child = std::make_unique<State>();
  child->path = state_->path / name;
  child->directory = true;
  child->value =
      openat(state_->value, name.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
  if (child->value == -1) return last_error();
  return FileHandle{std::move(child)};
#endif
}
std::error_code FileHandle::create_directory(const fs::path& name) const {
  if (!child_name(name)) return invalid();
#ifdef _WIN32
  if (!CreateDirectoryW((state_->path / name).c_str(), nullptr)) return last_error();
#else
  if (mkdirat(state_->value, name.c_str(), 0700) != 0) return last_error();
#endif
  return {};
}
std::variant<fs::file_type, std::error_code> FileHandle::inspect(const fs::path& name) const {
  if (!child_name(name)) return invalid();
#ifdef _WIN32
  const auto attributes = GetFileAttributesW((state_->path / name).c_str());
  if (attributes == INVALID_FILE_ATTRIBUTES) {
    if (GetLastError() == ERROR_FILE_NOT_FOUND) return fs::file_type::not_found;
    return last_error();
  }
  if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) return fs::file_type::symlink;
  return attributes & FILE_ATTRIBUTE_DIRECTORY ? fs::file_type::directory : fs::file_type::regular;
#else
  struct stat info{};
  if (fstatat(state_->value, name.c_str(), &info, AT_SYMLINK_NOFOLLOW) != 0) {
    if (errno == ENOENT) return fs::file_type::not_found;
    return last_error();
  }
  if (S_ISREG(info.st_mode)) return fs::file_type::regular;
  if (S_ISDIR(info.st_mode)) return fs::file_type::directory;
  if (S_ISLNK(info.st_mode)) return fs::file_type::symlink;
  return fs::file_type::unknown;
#endif
}
std::error_code FileHandle::write(std::span<const std::byte> bytes) const {
  while (!bytes.empty()) {
#ifdef _WIN32
    auto count =
        static_cast<DWORD>(std::min<std::size_t>(bytes.size(), std::numeric_limits<DWORD>::max()));
    DWORD written = 0;
    if (!WriteFile(state_->value, bytes.data(), count, &written, nullptr)) return last_error();
#else
    auto count = std::min<std::size_t>(
        bytes.size(), static_cast<std::size_t>(std::numeric_limits<ssize_t>::max()));
    auto written = ::write(state_->value, bytes.data(), count);
    if (written == -1) {
      if (errno == EINTR) continue;
      return last_error();
    }
#endif
    if (written == 0) return std::make_error_code(std::errc::io_error);
    bytes = bytes.subspan(static_cast<std::size_t>(written));
  }
  return {};
}
std::error_code FileHandle::sync() const {
#ifdef _WIN32
  if (state_->directory) return std::make_error_code(std::errc::operation_not_supported);
  if (!FlushFileBuffers(state_->value)) return last_error();
#else
  int status;
  do {
    status = fsync(state_->value);
  } while (status == -1 && errno == EINTR);
  if (status == -1) return last_error();
#endif
  return {};
}
std::error_code FileHandle::close() {
#ifdef _WIN32
  if (state_->locked) {
    if (!ReleaseMutex(state_->mutex)) return last_error();
    state_->locked = false;
  }
  auto value = std::exchange(state_->value, INVALID_HANDLE_VALUE);
  if (value != INVALID_HANDLE_VALUE && !CloseHandle(value)) return last_error();
#else
  auto value = std::exchange(state_->value, -1);
  if (value != -1 && ::close(value) == -1) return last_error();
#endif
  return {};
}
std::error_code FileHandle::lock_directory() {
  if (!state_->directory) return invalid();
#ifdef _WIN32
  if (state_->locked) return {};
  BY_HANDLE_FILE_INFORMATION identity{};
  if (!GetFileInformationByHandle(state_->value, &identity)) return last_error();
  auto name = L"Global\\FolioDirectoryWrite-" + std::to_wstring(identity.dwVolumeSerialNumber) +
              L"-" + std::to_wstring(identity.nFileIndexHigh) + L"-" +
              std::to_wstring(identity.nFileIndexLow);
  if (!state_->mutex) state_->mutex = CreateMutexW(nullptr, FALSE, name.c_str());
  if (!state_->mutex) return last_error();
  auto wait = WaitForSingleObject(state_->mutex, 0);
  state_->locked = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
  if (!state_->locked)
    return wait == WAIT_TIMEOUT ? std::make_error_code(std::errc::device_or_resource_busy)
                                : last_error();
#else
  int status;
  do {
    status = flock(state_->value, LOCK_EX | LOCK_NB);
  } while (status == -1 && errno == EINTR);
  if (status == -1) return last_error();
#endif
  return {};
}
std::error_code FileHandle::publish(const fs::path& staged, const fs::path& destination,
                                    bool replace) const {
  if (!child_name(staged) || !child_name(destination)) return invalid();
#ifdef _WIN32
  if (!MoveFileExW((state_->path / staged).c_str(), (state_->path / destination).c_str(),
                   MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0)))
    return last_error();
#else
  auto status = replace
                    ? renameat(state_->value, staged.c_str(), state_->value, destination.c_str())
                    : linkat(state_->value, staged.c_str(), state_->value, destination.c_str(), 0);
  if (status == -1) return last_error();
#endif
  return {};
}
std::error_code FileHandle::remove_file(const fs::path& name) const {
  if (!child_name(name)) return invalid();
#ifdef _WIN32
  if (!DeleteFileW((state_->path / name).c_str())) return last_error();
#else
  if (unlinkat(state_->value, name.c_str(), 0) == -1) return last_error();
#endif
  return {};
}
std::intptr_t FileHandle::native_handle() const noexcept {
#ifdef _WIN32
  return reinterpret_cast<std::intptr_t>(state_->value);
#else
  return state_->value;
#endif
}
bool supports_directory_sync() noexcept {
#ifdef _WIN32
  return false;
#else
  return true;
#endif
}
std::error_code check_directory(const fs::path& path) {
  auto opened = FileHandle::directory(path, true);
  if (auto* ec = std::get_if<std::error_code>(&opened)) return *ec;
  return {};
}
std::error_code rename_path(const fs::path& source, const fs::path& destination) {
  if (source.empty() || destination.empty() || has_nul(source) || has_nul(destination))
    return invalid();
  std::error_code ec;
  fs::rename(source, destination, ec);
  return ec;
}
std::error_code remove_empty_directory(const fs::path& path) {
  if (path.empty() || has_nul(path)) return invalid();
#ifdef _WIN32
  if (!RemoveDirectoryW(path.c_str())) return last_error();
#else
  if (rmdir(path.c_str()) == -1) return last_error();
#endif
  return {};
}
} // namespace folio::io
