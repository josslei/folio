#pragma once
#include <cstddef>
namespace folio::tui {
/// Portable interaction state, owned/preserved by the consumer, not by navigation.
struct ListViewState {
  std::size_t cursor = 0;
  bool highlighted = true;
};
} // namespace folio::tui
