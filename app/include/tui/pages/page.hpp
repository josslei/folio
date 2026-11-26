#pragma once
#include "tui/layouts/column_layout.hpp"
#include <vector>

namespace folio::tui {
/// Page presentation contract, independent of Navigation and preservation.
/// Shell requests columns after rendering the Page. The Page retains ownership
/// of displayed state, controls and their input/focus handling.
class Page {
public:
  virtual ~Page() = default;
  virtual std::vector<ColumnLayout::Column> status_columns() = 0;
};
} // namespace folio::tui
