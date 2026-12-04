#pragma once

#include <folio/persistence/persistence.hpp>

namespace folio::persistence::internal {

// Internal syscall seam for deterministic POSIX durability failure tests.
// Windows does not use the sync callback.
using SyncFile = bool (*)(int);
std::variant<std::monostate, FileError>
write_file_atomic(const std::filesystem::path& path, std::span<const std::byte> contents,
                  bool create_only, SyncFile sync, const io::FileHandle* locked_parent = nullptr,
                  std::string_view staging_identity = {},
                  StagingFailurePolicy failure_policy = StagingFailurePolicy::Cleanup);

} // namespace folio::persistence::internal
