#include "tui/components/list_view.hpp"
#include "tui/layouts/virtual_rows.hpp"
#include <ftxui/component/event.hpp>
#include <algorithm>
namespace folio::tui {
ListView::ListView(State& state, const ColorScheme& scheme) : state_(state), scheme_(scheme) {}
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
  std::vector<ColumnLayout::Column> cells;
  cells.reserve(columns_.size());
  for (const auto& column : columns_)
    cells.push_back(
        {ftxui::text(header ? column.title : column.cell(index)), column.width, column.alignment});
  return std::make_shared<ColumnLayout>(std::move(cells));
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
