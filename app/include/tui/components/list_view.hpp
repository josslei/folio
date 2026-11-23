#pragma once
#include "tui/logic/list_view_state.hpp"
#include "tui/theme/color_scheme.hpp"
#include <ftxui/component/component_base.hpp>
#include <functional>
#include <string>
#include <vector>
namespace folio::tui {
/// Generic list mechanisms only. Callbacks borrow the owning consumer and are
/// invoked synchronously on the TUI thread. This component is not Navigable.
class ListView final : public ftxui::ComponentBase {
public:
  enum class Alignment { Left, Center, Right };
  struct Column {
    std::string title;
    int width = 0; // Zero absorbs remaining width; positive values are preferred widths.
    Alignment alignment = Alignment::Left;
    std::function<std::string(std::size_t)> cell;
  };
  ListView(ListViewState& state, const ColorScheme& scheme = default_color_scheme());
  void empty_message(std::string text) { empty_ = std::move(text); }
  void columns(std::vector<Column> columns) { columns_ = std::move(columns); }
  void items(std::size_t count, bool pending = false) {
    count_ = count;
    pending_ = pending;
  }
  void on_select(std::function<void(std::size_t)> callback) { select_ = std::move(callback); }
  void on_activate(std::function<bool(std::size_t)> callback) { activate_ = std::move(callback); }
  void decorate(std::function<ftxui::Element(ftxui::Element, std::size_t)> callback) {
    decorate_ = std::move(callback);
  }
  bool Focusable() const override { return !pending_ && count_ != 0; }
  bool OnEvent(ftxui::Event event) override;
  ftxui::Element OnRender() override;

private:
  ftxui::Element row(std::size_t index, bool header);
  ListViewState& state_;
  const ColorScheme& scheme_;
  std::vector<Column> columns_;
  std::size_t count_ = 0;
  bool pending_ = false;
  std::string empty_ = "No items";
  std::function<void(std::size_t)> select_;
  std::function<bool(std::size_t)> activate_;
  std::function<ftxui::Element(ftxui::Element, std::size_t)> decorate_;
};
} // namespace folio::tui
