#pragma once
#include "tui/theme/color_scheme.hpp"
#include <ftxui/component/component_base.hpp>
#include <functional>
namespace folio::tui {
/// General, non-Navigable alert. Owner supplies actions; Escape only dismisses this alert.
class Alert : public ftxui::ComponentBase {
public:
  struct Action {
    std::string label;
    std::function<void()> invoke;
    bool preferred = false;
    bool destructive = false;
  };
  Alert(std::string title, std::string message, std::vector<Action> actions,
        std::function<void()> cancel, const ColorScheme& scheme = default_color_scheme());
  bool Focusable() const override { return true; }
  bool OnEvent(ftxui::Event event) override;
  ftxui::Element OnRender() override;

private:
  std::string title_, message_;
  std::function<void()> cancel_;
  const ColorScheme& scheme_;
  ftxui::Component buttons_;
};
} // namespace folio::tui
