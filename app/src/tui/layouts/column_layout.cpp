#include "tui/layouts/column_layout.hpp"
#include <ftxui/dom/elements.hpp>
#include <ftxui/util/autoreset.hpp>
#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <utility>
namespace folio::tui {
ColumnLayout::ColumnLayout(std::vector<Column> columns) {
  children_.reserve(columns.size());
  slots_.reserve(columns.size());
  for (auto& column : columns) {
    if (!column.content) throw std::invalid_argument("ColumnLayout requires nonnull elements");
    auto content = std::move(column.content);
    if (column.alignment == Alignment::Center) content = content | ftxui::hcenter;
    if (column.alignment == Alignment::Right) content = content | ftxui::align_right;
    children_.push_back(std::move(content));
    slots_.push_back({column.width, {}});
  }
}
void ColumnLayout::ComputeRequirement() {
  requirement_ = {};
  requirement_.min_y = 1;
  for (auto& child : children_) {
    child->ComputeRequirement();
    requirement_.min_y = std::max(requirement_.min_y, child->requirement().min_y);
  }
}
void ColumnLayout::SetBox(ftxui::Box box) {
  Node::SetBox(box);
  if (children_.empty()) return;
  const int available = std::max(0, box.x_max - box.x_min + 1);
  const int gap = static_cast<std::size_t>(available / 3) >= children_.size() ? 2 : 0;
  int remaining = available - gap * static_cast<int>(children_.size() - 1);
  std::int64_t preferred = 0;
  int flexible = 0;
  for (const auto& slot : slots_) {
    preferred += std::max(0, slot.preferred);
    flexible += slot.preferred <= 0;
  }
  const int budget = remaining;
  int x = box.x_min;
  for (std::size_t i = 0; i < children_.size(); ++i) {
    const auto desired = slots_[i].preferred;
    int width = desired > 0 ? desired
                            : static_cast<int>(std::max<std::int64_t>(0, budget - preferred) /
                                               std::max(1, flexible));
    if (preferred > budget && desired > 0)
      width = static_cast<int>(static_cast<std::int64_t>(desired) * budget / preferred);
    width = std::min(width, remaining);
    if (i + 1 == children_.size()) width = remaining;
    auto& allocated = slots_[i].box;
    allocated = {x, x + width - 1, box.y_min, box.y_max};
    children_[i]->SetBox(allocated);
    x += width + gap;
    remaining -= width;
  }
}
void ColumnLayout::Render(ftxui::Screen& screen) {
  for (std::size_t i = 0; i < children_.size(); ++i) {
    const auto clip = ftxui::Box::Intersection(screen.stencil, slots_[i].box);
    if (clip.IsEmpty()) continue;
    const ftxui::AutoReset<ftxui::Box> stencil(&screen.stencil, clip);
    children_[i]->Render(screen);
  }
}
} // namespace folio::tui
