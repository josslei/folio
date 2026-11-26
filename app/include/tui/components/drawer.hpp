#pragma once
#include "tui/theme/color_scheme.hpp"
#include <ftxui/component/component_base.hpp>
#include <functional>
#include <string>
namespace folio::tui {
/// Reusable interaction surface above an unchanged underlying document.
/// The owner decides visibility and what a close request means; this component
/// owns local focus and presentation, with no Navigation or preservation identity.
class Drawer final : public ftxui::ComponentBase {
public:
  struct Options {
    std::string title;
    std::string close_label = "Close";
    int width = 48;
    int full_width_below = 100;
  };
  /// content is mounted here. The scheme and objects borrowed by the close
  /// callback must outlive the Drawer.
  /// Width must be positive and full_width_below nonnegative.
  Drawer(ftxui::Component content, std::function<void()> close, Options options,
         const ColorScheme& scheme = default_color_scheme());
  /// Render above document without changing its allocated width. Only the panel
  /// participates in text selection. Call while the owner considers the Drawer open.
  ftxui::Element overlay(ftxui::Element document);
  void focus_content();
  bool Focusable() const override { return true; }
  ftxui::Component ActiveChild() override;
  void SetActiveChild(ftxui::ComponentBase* child) override;
  bool OnEvent(ftxui::Event event) override;
  ftxui::Element OnRender() override;

private:
  ftxui::Component content_, controls_;
  std::function<void()> close_;
  Options options_;
  const ColorScheme& scheme_;
  bool content_focus_ = true;
};
} // namespace folio::tui
