#pragma once
#include <folio/core/types.hpp>

namespace folio::tui {
/// Browser presentation/query context; static navigation uses the UI class type.
enum class BrowserKind { Logs, Documents, Todos };
/// Explorer-owned virtual positions distinguish an opened Directory scope from
/// a highlighted entry in its parent list. No object is allocated per position.
struct BrowsePosition {
  BrowserKind browser;
  enum class Kind { Directory, RecordEntry, DirectoryEntry } kind;
  core::Id id;
  bool operator==(const BrowsePosition&) const = default;
};
} // namespace folio::tui
