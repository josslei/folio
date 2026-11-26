#pragma once
#include <ftxui/component/component_base.hpp>
#include <functional>
namespace folio::tui {
struct TextViewState {
  int x = 0;
  int y = 0;
  bool operator==(const TextViewState&) const = default;
};
/// Read-only source text with scrolling and FTXUI mouse selection. State belongs to the caller.
class TextView : public ftxui::ComponentBase {
public:
  explicit TextView(TextViewState& state) : state_(state) {}
  void content(std::string text);
  /// Apply a cell address, clamped to the loaded text. Does not navigate or take focus.
  void position(TextViewState position);
  bool Focusable() const override { return true; }
  bool OnEvent(ftxui::Event event) override;
  ftxui::Element OnRender() override;

private:
  TextViewState& state_;
  std::string text_;
  int lines_ = 1, columns_ = 1;
  ftxui::Box box_, text_box_;
};
/// DOM wrapper excludes controls/decorations from application text selection.
ftxui::Element unselectable(ftxui::Element child);
/// Observe fully collected text after DOM selection; callback must not navigate.
ftxui::Element observe_selection(ftxui::Element child, std::function<void(std::string)> callback);
} // namespace folio::tui
