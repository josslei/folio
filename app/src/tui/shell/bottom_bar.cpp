#include "tui/shell/bottom_bar.hpp"
namespace folio::tui {
ftxui::Element BottomBar::OnRender() {
  using namespace ftxui;
  auto columns = columns_();
  columns.push_back({text("C-q Quit"), 10, ColumnLayout::Alignment::Right});
  return hbox({text(" "), std::make_shared<ColumnLayout>(std::move(columns)) | flex, text(" ")}) |
         bgcolor(scheme_.surface_container()) | color(scheme_.on_surface());
}
} // namespace folio::tui
