#include "tui/pages/browser/top_bar.hpp"
#include "tui/logic/ui_services.hpp"
#include "tui/logic/navigation/navigation_manager.hpp"
#include "tui/pages/browser/explorers/logs_explorer.hpp"
#include "tui/pages/browser/explorers/memos_explorer.hpp"
#include "tui/pages/browser/explorers/todos_explorer.hpp"
#include <ftxui/component/event.hpp>
#include <ftxui/component/mouse.hpp>
#include <ftxui/dom/elements.hpp>
namespace folio::tui {
template <> const navigation::Description& navigation::description<TopBar>() {
  static const auto description = navigation::NavigableComponent::describe<TopBar>();
  return description;
}
std::shared_ptr<navigation::INavigable>
TopBar::construct(const navigation::ConstructionContext& context) {
  auto& services = ui_services(context);
  auto top = std::make_shared<TopBar>([](BrowserKind) {}, [] { return BrowserKind::Logs; },
                                      services.scheme, services.preservation, context.unit);
  if (auto explorer = std::dynamic_pointer_cast<Explorer>(context.prepared)) {
    if (!top->adopt_browser(explorer->description().anchor.with_unit(explorer->unit()), explorer))
      throw std::logic_error("Top Bar could not retain prepared Explorer");
  }
  top->restore();
  return top;
}
TopBar::~TopBar() {
  preserve();
}
void TopBar::preserve() noexcept {
  state_->preserve(&this->unit(), std::move(saved_));
}
void TopBar::restore() noexcept {
  if (auto value = state_->restore<TopBarState>(&this->unit())) saved_ = std::move(*value);
}
std::vector<navigation::Target> TopBar::children(const navigation::Context& context) const {
  return {target(BrowserKind::Logs, context), target(BrowserKind::Memos, context),
          target(BrowserKind::Todos, context)};
}
std::optional<navigation::Location> TopBar::resume(const navigation::Context& context) const {
  return target(displayed(), context).destination();
}
void TopBar::set_browser_context(std::function<void(BrowserKind)> select,
                                 std::function<std::optional<BrowserKind>()> active,
                                 std::function<bool()> content_focused,
                                 std::function<void()> focus_content) {
  select_ = std::move(select);
  active_ = std::move(active);
  content_focused_ = std::move(content_focused);
  focus_content_ = std::move(focus_content);
}
TopBar::TopBar(std::function<void(BrowserKind)> select,
               std::function<std::optional<BrowserKind>()> active, const ColorScheme& scheme,
               std::shared_ptr<StatePreservation> state, const navigation::UnitDeclaration* unit)
    : navigation::NavigableComponent(folio::tui::navigation::description<TopBar>(), unit),
      scheme_(scheme), select_(std::move(select)), active_(std::move(active)),
      state_(state ? std::move(state) : std::make_shared<StatePreservation>()) {
  state_->prepare<TopBarState>(&this->unit());
}

std::shared_ptr<navigation::INavigable> TopBar::resolve_child(const navigation::Anchor& child,
                                                              const navigation::Context&) const {
  const auto browser = Explorer::browser_kind(child);
  return browser ? this->browser(*browser) : nullptr;
}
std::shared_ptr<Explorer> TopBar::browser(BrowserKind kind) const {
  return browsers_.at(static_cast<std::size_t>(kind));
}
bool TopBar::adopt_browser(const navigation::Anchor& anchor,
                           const std::shared_ptr<navigation::INavigable>& browser) {
  const auto kind = Explorer::browser_kind(anchor);
  auto explorer = std::dynamic_pointer_cast<Explorer>(browser);
  if (!kind || !explorer || !browser->represents(anchor, {{anchor}, 1})) return false;
  auto& slot = browsers_.at(static_cast<std::size_t>(*kind));
  if (slot) return slot == explorer;
  slot = std::move(explorer);
  return true;
}
navigation::Target TopBar::target(BrowserKind browser, const navigation::Context& context) const {
  switch (browser) {
  case BrowserKind::Logs:
    return NavigableComponent::target<TopBar, LogsExplorer>(context,
                                                            navigation::EntryBehavior::Resume);
  case BrowserKind::Memos:
    return NavigableComponent::target<TopBar, MemosExplorer>(context,
                                                             navigation::EntryBehavior::Resume);
  case BrowserKind::Todos:
    return NavigableComponent::target<TopBar, TodosExplorer>(context,
                                                             navigation::EntryBehavior::Resume);
  }
  throw std::logic_error("Unknown Browser kind");
}
void TopBar::host(const std::shared_ptr<navigation::INavigable>& destination,
                  const navigation::Context& context) {
  if (context.depth != 2 || context.path.size() < 3)
    throw std::logic_error("Top Bar cannot host this path");
  if (!adopt_browser(context.path[2], destination))
    throw std::logic_error("Top Bar could not retain its declared browser");
}
void TopBar::activate(int index) {
  if (!active_()) return; // Detached child has no Page navigation context.
  const auto section = static_cast<BrowserKind>(index);
  if (active_() == section) return;
  const bool content_focused = content_focused_ && content_focused_();
  if (!manager_) {
    select_(section);
    displayed(section);
    return;
  }
  const auto& location = manager_->current_location();
  // The owner declares sibling switching directly, without intermediate Up.
  navigation::Location prefix(location.begin(), location.begin() + 2);
  auto destination = target(section, {prefix, prefix.size()}).destination();
  manager_->cross(NavigableComponent::target(std::move(destination), navigation::CrossMode::Switch,
                                             {location, location.size()},
                                             navigation::EntryBehavior::Resume));
  if (content_focused && focus_content_) focus_content_();
}
ftxui::Element TopBar::OnRender() {
  using namespace ftxui;
  const std::array<const char*, 3> labels{"LOGS", "MEMOS", "TODOS"};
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
        activate(i);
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
