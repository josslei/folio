#pragma once
#include "tui/theme/color_scheme.hpp"
#include "tui/layouts/column_layout.hpp"
#include <ftxui/component/component_base.hpp>
#include <functional>
#include <string>
namespace folio::tui {
/// Shared status region. The active Page supplies columns and owns their actions;
/// this component arranges them and adds the persistent Quit reminder.
class BottomBar : public ftxui::ComponentBase {
public:
  using Columns = std::vector<ColumnLayout::Column>;
  explicit BottomBar(std::function<Columns()> columns,
                     const ColorScheme& scheme = default_color_scheme())
      : scheme_(scheme), columns_(std::move(columns)) {}
  ftxui::Element OnRender() override;

private:
  const ColorScheme& scheme_;
  std::function<Columns()> columns_;
};
} // namespace folio::tui
