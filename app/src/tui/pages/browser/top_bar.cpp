#include "tui/pages/browser/top_bar.hpp"
#include "tui/pages/browser/explorers/explorer.hpp"
#include <ftxui/component/event.hpp>
#include <ftxui/component/mouse.hpp>
#include <ftxui/dom/elements.hpp>
namespace folio::tui {
TopBar::~TopBar() {
  preserve();
}
void TopBar::preserve() noexcept {
  if (!preservation_ready_) return;
  state_->preserve(identity_, std::move(saved_));
  preservation_ready_ = false;
}
void TopBar::restore() noexcept {
  if (auto value = state_->restore<TopBarState>(identity_)) saved_ = std::move(*value);
  preservation_ready_ = true;
}
void TopBar::set_browser_context(std::function<void(BrowserKind)> select,
                                 std::function<std::optional<BrowserKind>()> active) {
  select_ = std::move(select);
  active_ = std::move(active);
}
TopBar::TopBar(const void* identity, std::function<void(BrowserKind)> select,
               std::function<std::optional<BrowserKind>()> active, const ColorScheme& scheme,
               std::shared_ptr<StatePreservation> state)
    : identity_(identity), scheme_(scheme), select_(std::move(select)), active_(std::move(active)),
      state_(state ? std::move(state) : std::make_shared<StatePreservation>()) {
  if (!identity_) throw std::invalid_argument("TopBar requires a stable logical identity");
  state_->prepare<TopBarState>(identity_);
}

std::shared_ptr<Explorer> TopBar::browser(BrowserKind kind) const {
  return browsers_.at(static_cast<std::size_t>(kind));
}
bool TopBar::adopt_browser(const std::shared_ptr<Explorer>& browser) {
  if (!browser) return false;
  auto& slot = browsers_.at(static_cast<std::size_t>(browser->kind()));
  if (slot) return slot == browser;
  slot = browser;
  return true;
}
void TopBar::activate(int index) {
  if (!active_()) return; // Detached child has no Page navigation context.
  const auto section = static_cast<BrowserKind>(index);
  select_(section);
}
ftxui::Element TopBar::OnRender() {
  using namespace ftxui;
  const std::array<const char*, 3> labels{"LOGS", "DOCUMENTS", "TODOS"};
  Elements items;
  for (int i = 0; i < 3; ++i) {
    const bool focused = i == saved_.cursor && Focused();
    auto item = text(std::string(focused ? "[     " : "      ") + labels[i] +
                     (focused ? "     ]" : "      "));
    if (static_cast<BrowserKind>(i) == active_())
      item = item | bgcolor(scheme_.primary_container()) | color(scheme_.on_primary_container());
    else
      item = item | color(scheme_.text_muted());
    items.push_back(item | reflect(boxes_[i]));
  }
  Elements line;
  for (int i = 0; i < 3; ++i) {
    const auto width = std::string_view(labels[i]).size() + 12;
    std::string segment;
    for (std::size_t j = 0; j < width; ++j)
      segment += "▔";
    auto part = text(segment);
    part = part | color(scheme_.primary_container());
    line.push_back(part);
  }
  line.push_back(separatorCharacter("▔") | color(scheme_.primary_container()) | flex);
  return vbox({hbox(std::move(items)), hbox(std::move(line))});
}
bool TopBar::OnEvent(ftxui::Event event) {
  using namespace ftxui;
  if (event.is_mouse()) {
    if (event.mouse().button != Mouse::Left || event.mouse().motion != Mouse::Pressed) return false;
    for (int i = 0; i < 3; ++i)
      if (boxes_[i].Contain(event.mouse().x, event.mouse().y)) {
        const auto cursor = saved_.cursor;
        activate(i);
        saved_.cursor = cursor; // Mouse activation does not move the keyboard cursor.
        return true;
      }
    return false;
  }
  if (!Focused()) return false;
  if (event == Event::ArrowRight)
    saved_.cursor = (saved_.cursor + 1) % 3;
  else if (event == Event::ArrowLeft)
    saved_.cursor = (saved_.cursor + 2) % 3;
  else if (event == Event::Return)
    activate(saved_.cursor);
  else
    return false;
  return true;
}
} // namespace folio::tui
