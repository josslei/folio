#include "tui/components/drawer.hpp"
#include "tui/components/text_view.hpp"
#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/dom/node.hpp>
#include <algorithm>
#include <stdexcept>
namespace folio::tui {
namespace {
// Private geometry for Drawer. Interaction and visibility belong to Components.
class Overlay final : public ftxui::Node {
public:
  Overlay(ftxui::Element document, ftxui::Element panel, int width, int full_width_below)
      : Node({std::move(document), std::move(panel)}), width_(width),
        full_width_below_(full_width_below) {}
  void SetBox(ftxui::Box box) override {
    Node::SetBox(box);
    children_[0]->SetBox(box);
    if (box.x_max - box.x_min + 1 >= full_width_below_)
      box.x_min = std::max(box.x_min, box.x_max - width_ + 1);
    children_[1]->SetBox(box);
  }
  void Select(ftxui::Selection& selection) override { children_[1]->Select(selection); }

private:
  int width_, full_width_below_;
};
} // namespace
Drawer::Drawer(ftxui::Component content, std::function<void()> close, Options options,
               const ColorScheme& scheme)
    : content_(std::move(content)), close_(std::move(close)), options_(std::move(options)),
      scheme_(scheme) {
  if (!content_ || options_.width <= 0 || options_.full_width_below < 0)
    throw std::invalid_argument("Drawer requires content and valid dimensions");
  auto close_option = ftxui::ButtonOption::Simple();
  close_option.transform = [](const ftxui::EntryState& state) {
    auto label = ftxui::text("[ " + state.label + " ]");
    if (state.focused) label |= ftxui::inverted;
    return label;
  };
  controls_ = ftxui::Container::Horizontal({ftxui::Button(
      options_.close_label,
      [this] {
        if (close_) close_();
      },
      std::move(close_option))});
  Add(controls_);
  Add(content_);
}
ftxui::Element Drawer::overlay(ftxui::Element document) {
  return std::make_shared<Overlay>(std::move(document), Render(), options_.width,
                                   options_.full_width_below);
}
void Drawer::focus_content() {
  content_->TakeFocus();
}
ftxui::Component Drawer::ActiveChild() {
  return content_focus_ ? content_ : controls_;
}
void Drawer::SetActiveChild(ftxui::ComponentBase* child) {
  if (child == content_.get())
    content_focus_ = true;
  else if (child == controls_.get())
    content_focus_ = false;
}
bool Drawer::OnEvent(ftxui::Event event) {
  if (event == ftxui::Event::Escape) {
    if (close_) close_();
    return true;
  }
  if (event == ftxui::Event::Tab || event == ftxui::Event::TabReverse) {
    (content_focus_ ? controls_ : content_)->TakeFocus();
    return true;
  }
  if (event.is_mouse()) {
    if (controls_->OnEvent(event)) return true;
    return content_->OnEvent(event);
  }
  return ActiveChild()->OnEvent(event);
}
ftxui::Element Drawer::OnRender() {
  using namespace ftxui;
  auto panel = vbox({unselectable(hbox({text(options_.title) | bold | flex,
                                       controls_->Render()})),
                     unselectable(separator()), content_->Render() | flex});
  return vbox({text(""), hbox({text(" "), panel | flex, text(" ")}) | flex, text("")}) |
         color(scheme_.on_surface()) | bgcolor(scheme_.surface_container_high()) |
         clear_under;
}
} // namespace folio::tui
