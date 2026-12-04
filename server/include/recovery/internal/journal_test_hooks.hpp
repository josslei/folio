#pragma once
#include <folio/io/handle.hpp>
#include <string_view>
namespace folio::recovery::internal {
/// Thread-local test seam. Null callbacks use real I/O; caller restores prior value.
struct JournalHooks {
  std::error_code (*write)(io::FileHandle&, std::string_view) = nullptr;
  std::error_code (*truncate)(io::FileHandle&, std::uint64_t) = nullptr;
  void (*read)() = nullptr;
};
JournalHooks set_journal_hooks_for_testing(JournalHooks hooks) noexcept;
} // namespace folio::recovery::internal
