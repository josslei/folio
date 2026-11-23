#include "tui/components/list_view.hpp"
#include "tui/layouts/virtual_rows.hpp"
#include <ftxui/component/event.hpp>
#include <algorithm>
namespace folio::tui {
namespace {
/// Allocate columns using the actual assigned terminal box, including on the
/// first frame. Narrow terminals compress preferred widths instead of overflowing.
class Columns final : public ftxui::Node {
public:
  Columns(std::vector<ListView::Column> columns, std::vector<std::string> values)
      : columns_(std::move(columns)), values_(std::move(values)) {}
  void ComputeRequirement() override {
    requirement_ = {};
    requirement_.min_y = 1;
  }
  void Render(ftxui::Screen& screen) override {
    using namespace ftxui;
    if (columns_.empty()) return;
    const int available = std::max(0, box_.x_max - box_.x_min + 1);
    const int gap = available >= static_cast<int>(columns_.size() * 3) ? 2 : 0;
    int remaining = std::max(0, available - gap * static_cast<int>(columns_.size() - 1));
    int preferred = 0, flexible = 0;
    for (const auto& column : columns_) {
      preferred += std::max(0, column.width);
      flexible += column.width <= 0;
    }
    int x = box_.x_min;
    const int budget = remaining;
    for (std::size_t i = 0; i < columns_.size(); ++i) {
      const auto& column = columns_[i];
      int width =
          column.width > 0 ? column.width : std::max(0, budget - preferred) / std::max(1, flexible);
      if (preferred > budget && column.width > 0) width = column.width * budget / preferred;
      width = std::min(width, remaining);
      if (i + 1 == columns_.size()) width = remaining;
      if (width > 0) {
        auto value = text(values_[i]);
        if (column.alignment == ListView::Alignment::Center) value = value | hcenter;
        if (column.alignment == ListView::Alignment::Right) value = value | align_right;
        value->ComputeRequirement();
        value->SetBox({x, x + width - 1, box_.y_min, box_.y_max});
        const auto old = screen.stencil;
        screen.stencil = Box::Intersection(old, {x, x + width - 1, box_.y_min, box_.y_max});
        value->Render(screen);
        screen.stencil = old;
      }
      x += width + gap;
      remaining -= width;
    }
  }

private:
  std::vector<ListView::Column> columns_;
  std::vector<std::string> values_;
};
} // namespace
ListView::ListView(ListViewState& state, const ColorScheme& scheme)
    : state_(state), scheme_(scheme) {}
bool ListView::OnEvent(ftxui::Event event) {
  using namespace ftxui;
  if (!Focused() || !Focusable()) return false;
  const auto cursor = std::min(state_.cursor, count_ - 1);
  if (event == Event::Return) return activate_ && activate_(cursor);
  auto next = cursor;
  if (event == Event::ArrowUp) {
    if (!cursor) return false;
    --next;
  } else if (event == Event::ArrowDown)
    next = state_.highlighted ? std::min(cursor + 1, count_ - 1) : cursor;
  else
    return false;
  if (next != cursor || !state_.highlighted) {
    if (select_)
      select_(next);
    else {
      state_.cursor = next;
      state_.highlighted = true;
    }
  }
  return true;
}
ftxui::Element ListView::row(std::size_t index, bool header) {
  std::vector<std::string> values;
  values.reserve(columns_.size());
  for (const auto& column : columns_)
    values.push_back(header ? column.title : column.cell(index));
  return std::make_shared<Columns>(columns_, std::move(values));
}
ftxui::Element ListView::OnRender() {
  using namespace ftxui;
  Element body = text("");
  if (!pending_) {
    if (!count_)
      body = text(empty_) | color(scheme_.text_muted());
    else
      body = std::make_shared<VirtualRows>(
          static_cast<int>(count_), static_cast<int>(std::min(state_.cursor, count_ - 1)),
          [this](int index) {
            auto result = row(index, false);
            if (decorate_) result = decorate_(result, index);
            if (static_cast<std::size_t>(index) == state_.cursor && state_.highlighted && Focused())
              result = result | bgcolor(scheme_.primary_container()) |
                       color(scheme_.on_primary_container());
            return result;
          });
  }
  return vbox({hbox({row(0, true) | xflex | color(scheme_.on_surface_variant()), text(" ")}),
               body | vscroll_indicator | frame | flex}) |
         flex;
}
} // namespace folio::tui
