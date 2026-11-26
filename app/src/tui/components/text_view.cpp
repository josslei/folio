#include "tui/components/text_view.hpp"
#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/dom/node.hpp>
#include <ftxui/screen/string.hpp>
#include <algorithm>
#include <sstream>
namespace folio::tui {
namespace {
// A DOM wrapper is needed to suppress selection propagation, not just its color.
class Unselectable : public ftxui::Node {
public:
  explicit Unselectable(ftxui::Element child) : Node({std::move(child)}) {}
  void SetBox(ftxui::Box box) override {
    Node::SetBox(box);
    children_[0]->SetBox(box);
  }
  void Select(ftxui::Selection&) override {}
  std::string GetSelectedContent(ftxui::Selection&) override { return {}; }
};
// Keep the scrolling target and visible terminal cursor at the same text cell.
class TextCursor : public ftxui::Node {
public:
  TextCursor(ftxui::Element child, int x, int y) : Node({std::move(child)}), x_(x), y_(y) {}
  void SetBox(ftxui::Box box) override {
    Node::SetBox(box);
    children_[0]->SetBox(box);
  }
  void Render(ftxui::Screen& screen) override {
    Node::Render(screen);
    const int x = box_.x_min + x_, y = box_.y_min + y_;
    if (screen.stencil.Contain(x, y)) screen.SetCursor({x, y, ftxui::Screen::Cursor::Block});
  }

private:
  int x_, y_;
};
class SelectionObserver : public ftxui::Node {
public:
  SelectionObserver(ftxui::Element child, std::function<void(std::string)> callback)
      : Node({std::move(child)}), callback_(std::move(callback)) {}
  void SetBox(ftxui::Box box) override {
    Node::SetBox(box);
    children_[0]->SetBox(box);
  }
  void Select(ftxui::Selection& selection) override {
    Node::Select(selection);
    callback_(selection.GetParts());
  }

private:
  std::function<void(std::string)> callback_;
};
} // namespace
ftxui::Element observe_selection(ftxui::Element child, std::function<void(std::string)> callback) {
  return std::make_shared<SelectionObserver>(std::move(child), std::move(callback));
}
ftxui::Element unselectable(ftxui::Element child) {
  return std::make_shared<Unselectable>(std::move(child));
}
void TextView::content(std::string text) {
  text_ = std::move(text);
  lines_ = 1;
  columns_ = 1;
  std::istringstream stream(text_);
  for (std::string line; std::getline(stream, line);) {
    columns_ = std::max(columns_, ftxui::string_width(line));
  }
  lines_ += static_cast<int>(std::count(text_.begin(), text_.end(), '\n'));
  position(state_);
}
void TextView::position(TextViewState position) {
  state_.y = std::clamp(position.y, 0, lines_ - 1);
  state_.x = std::clamp(position.x, 0, columns_ - 1);
}
bool TextView::OnEvent(ftxui::Event event) {
  using namespace ftxui;
  if (event.is_mouse() && box_.Contain(event.mouse().x, event.mouse().y) &&
      event.mouse().button == Mouse::Left && event.mouse().motion == Mouse::Pressed) {
    TakeFocus();
    position({event.mouse().x - text_box_.x_min, event.mouse().y - text_box_.y_min});
    return false; // FTXUI still starts application selection for this press.
  }
  int dy = 0, dx = 0;
  if (event == Event::ArrowDown)
    dy = 1;
  else if (event == Event::ArrowUp)
    dy = -1;
  else if (event == Event::PageDown)
    dy = std::max(1, box_.y_max - box_.y_min);
  else if (event == Event::PageUp)
    dy = -std::max(1, box_.y_max - box_.y_min);
  else if (event == Event::ArrowLeft)
    dx = -1;
  else if (event == Event::ArrowRight)
    dx = 1;
  else if (event == Event::Home) {
    state_.x = state_.y = 0;
    return true;
  } else if (event == Event::End) {
    state_.y = lines_ - 1;
    return true;
  } else if (event.is_mouse() && box_.Contain(event.mouse().x, event.mouse().y) &&
             event.mouse().button == Mouse::WheelUp)
    dy = -3;
  else if (event.is_mouse() && box_.Contain(event.mouse().x, event.mouse().y) &&
           event.mouse().button == Mouse::WheelDown)
    dy = 3;
  else
    return false; // Leave left mouse dragging to FTXUI's selection handling.
  if (event.is_mouse()) TakeFocus();
  state_.y = std::clamp(state_.y + dy, 0, lines_ - 1);
  state_.x = std::clamp(state_.x + dx, 0, columns_ - 1);
  return true;
}
ftxui::Element TextView::OnRender() {
  using namespace ftxui;
  Element content = text(text_) | reflect(text_box_);
  if (Focused()) content = std::make_shared<TextCursor>(std::move(content), state_.x, state_.y);
  return content | focusPosition(state_.x, state_.y) | vscroll_indicator | frame | flex |
         reflect(box_);
}
} // namespace folio::tui
