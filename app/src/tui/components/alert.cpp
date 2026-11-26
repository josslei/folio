#include "tui/components/alert.hpp"
#include "tui/components/text_view.hpp"
#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>
namespace folio::tui {
Alert::Alert(std::string title, std::string message, std::vector<Action> actions,
             std::function<void()> cancel, const ColorScheme& scheme)
    : title_(std::move(title)), message_(std::move(message)), cancel_(std::move(cancel)),
      scheme_(scheme) {
  using namespace ftxui;
  buttons_ = Container::Horizontal({});
  for (auto& action : actions) {
    auto option = ButtonOption::Simple();
    option.transform = [this, preferred = action.preferred,
                        danger = action.destructive](const EntryState& entry) {
      auto label = text((entry.focused ? "[" : " ") + entry.label + (entry.focused ? "]" : " "));
      if (danger)
        label = label | color(scheme_.error());
      else if (preferred)
        label = label | bold | color(scheme_.primary());
      if (entry.focused) label = label | inverted;
      return label;
    };
    auto button = Button(action.label, std::move(action.invoke), option);
    buttons_->Add(button);
    if (action.preferred) buttons_->SetActiveChild(button.get());
  }
  Add(buttons_);
}
bool Alert::OnEvent(ftxui::Event event) {
  if (event == ftxui::Event::Escape) {
    if (cancel_) cancel_();
    return true;
  }
  buttons_->OnEvent(event);
  return true; // Modal interaction must never fall through to the triggering UI.
}
ftxui::Element Alert::OnRender() {
  using namespace ftxui;
  return unselectable(vbox({text(title_) | bold | color(scheme_.error()), separator(),
                            paragraph(message_), separator(), buttons_->Render()}) |
                      border | bgcolor(scheme_.surface_container_high()) |
                      size(WIDTH, LESS_THAN, 64));
}
} // namespace folio::tui
