#include "tui/pages/record_pad/content/record_text.hpp"
#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>

namespace folio::tui {
RecordText::RecordText(Cursor& state)
    : state_(state), title_(std::make_shared<TextView>(title_state_)),
      body_(std::make_shared<TextView>(body_state_)) {
  Add(title_);
  Add(body_);
}
void RecordText::source(std::string title, std::string body) {
  title_->content(std::move(title));
  body_->content(std::move(body));
  locate(state_);
}
void RecordText::locate(Cursor cursor) {
  state_ = cursor;
  if (state_.area == Area::Title) {
    title_->position(state_.position);
    state_.position = title_state_;
  } else {
    body_->position(state_.position);
    state_.position = body_state_;
  }
}
ftxui::Component RecordText::ActiveChild() {
  return state_.area == Area::Title ? title_ : body_;
}
void RecordText::SetActiveChild(ftxui::ComponentBase* child) {
  if (child == title_.get() && state_.area != Area::Title)
    locate({Area::Title, {state_.position.x, 0}});
  else if (child == body_.get() && state_.area != Area::Body)
    locate({Area::Body, {state_.position.x, 0}});
}
bool RecordText::OnEvent(ftxui::Event event) {
  using namespace ftxui;
  if (event.is_mouse()) {
    // Each control accepts only presses inside its box. Focus remains one content surface.
    const bool title_handled = title_->OnEvent(event);
    const bool body_handled = body_->OnEvent(event);
    state_.position = state_.area == Area::Title ? title_state_ : body_state_;
    return title_handled || body_handled;
  } else if (event == Event::Home) {
    locate({Area::Title, {}});
    return true;
  } else if (event == Event::End) {
    locate({Area::Body, state_.position});
    body_->OnEvent(event);
  } else if (state_.area == Area::Title &&
             (event == Event::ArrowDown || event == Event::PageDown)) {
    locate({Area::Body, {state_.position.x, 0}});
    return true;
  } else if (state_.area == Area::Body && state_.position.y == 0 && event == Event::ArrowUp) {
    locate({Area::Title, {state_.position.x, 0}});
    return true;
  } else if (!ActiveChild()->OnEvent(event)) {
    return false;
  }
  state_.position = state_.area == Area::Title ? title_state_ : body_state_;
  return true;
}
ftxui::Element RecordText::title() {
  return title_->Render() | ftxui::size(ftxui::HEIGHT, ftxui::EQUAL, 1);
}
ftxui::Element RecordText::body() {
  return body_->Render();
}
} // namespace folio::tui
