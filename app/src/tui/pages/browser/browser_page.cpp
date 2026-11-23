#include "tui/pages/browser/browser_page.hpp"
#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <stdexcept>
namespace folio::tui {
navigation::Location BrowserPage::initial_location() {
  // TODO(Navigation): Revisit Browser/Logs/Root History Start when Main Page is designed.
  return {navigation::description<BrowserPage>().anchor, navigation::description<TopBar>().anchor,
          Explorer::browser_anchor(BrowserKind::Logs)};
}
template <> const navigation::Description& navigation::description<BrowserPage>() {
  static const auto description = navigation::NavigableComponent::describe<BrowserPage>();
  return description;
}
std::shared_ptr<navigation::INavigable>
BrowserPage::construct(const navigation::ConstructionContext& context) {
  auto& services = ui_services(context);
  auto page = std::make_shared<BrowserPage>(ConstructionKey{}, services.queries, services.wake,
                                            services.loading_delay, services.loaded_duration,
                                            services.scheme, context.prepared,
                                            services.preservation, context.unit);
  page->restore();
  page->bind_browser_context(page);
  return page;
}
std::shared_ptr<BrowserPage> BrowserPage::create(UiServices& services,
                                                 std::shared_ptr<navigation::INavigable> prepared) {
  return std::dynamic_pointer_cast<BrowserPage>(
      navigation::description<BrowserPage>().anchor.construct(&services, std::move(prepared)));
}
BrowserPage::BrowserPage(ConstructionKey, BrowserQueryController& queries,
                         std::function<void()> wake, std::chrono::milliseconds loading_delay,
                         std::chrono::milliseconds loaded_duration, const ColorScheme& scheme,
                         std::shared_ptr<navigation::INavigable> prepared,
                         std::shared_ptr<StatePreservation> state,
                         const navigation::UnitDeclaration* unit)
    : navigation::NavigableComponent(folio::tui::navigation::description<BrowserPage>(), unit),
      state_(state ? std::move(state) : std::make_shared<StatePreservation>()), scheme_(scheme),
      queries_(queries), loading_status_(std::make_shared<LoadingStatus>(
                             std::move(wake), loading_delay, loaded_duration)),
      top_bar_(std::dynamic_pointer_cast<TopBar>(prepared)) {
  state_->prepare<PreservedState>(&this->unit());
  if (!top_bar_) {
    UiServices services(queries, [] {}, scheme, state_);
    top_bar_ = std::dynamic_pointer_cast<TopBar>(
        navigation::description<TopBar>().anchor.construct(&services, prepared));
  }
  content_ = ftxui::Container::Vertical({});
  navigation_ = ftxui::Container::Vertical({top_bar_, content_});
  mount_browser();
  Add(navigation_);
}
void BrowserPage::preserve() noexcept {
  state_->preserve(&this->unit(), std::move(saved_));
}
void BrowserPage::restore() noexcept {
  if (auto value = state_->restore<PreservedState>(&this->unit())) saved_ = std::move(*value);
}
std::optional<navigation::Location> BrowserPage::resume(const navigation::Context& context) const {
  auto path = navigation::Location(context.path.begin(), context.path.begin() + context.depth);
  path.push_back(navigation::description<TopBar>().anchor);
  path.push_back(Explorer::browser_anchor(saved_.browser));
  return path;
}
BrowserPage::~BrowserPage() {
  preserve();
  for (auto kind : {BrowserKind::Logs, BrowserKind::Memos, BrowserKind::Todos})
    if (auto explorer = top_bar_->browser(kind)) explorer->bind(nullptr, {});
  top_bar_->set_navigation_manager(nullptr);
}
void BrowserPage::bind_browser_context(std::weak_ptr<BrowserPage> weak) {
  auto active = [weak]() -> std::optional<BrowserKind> {
    if (auto owner = weak.lock()) return owner->active_browser();
    return std::nullopt;
  };
  top_bar_->set_browser_context([](BrowserKind) {}, active,
                                [weak] {
                                  auto page = weak.lock();
                                  return page && page->content_->Focused();
                                },
                                [weak] {
                                  if (auto page = weak.lock()) {
                                    page->content_->TakeFocus();
                                    if (auto explorer =
                                            page->top_bar_->browser(page->active_browser()))
                                      explorer->select_cursor();
                                  }
                                });
}
ftxui::Element BrowserPage::feedback() {
  if (awaiting_result_ && !queries_.loading()) {
    loading_status_->received(feedback_generation_);
    loading_status_->complete(feedback_generation_);
    awaiting_result_ = false;
  }
  if (!feedback_.empty()) {
    const bool failed = queries_.result() &&
                        std::holds_alternative<application::ApplicationError>(*queries_.result());
    return ftxui::text(feedback_) | ftxui::color(failed ? scheme_.error() : scheme_.warning());
  }
  return loading_status_->Render();
}
namespace {
core::RecordType query_type(BrowserKind section) {
  switch (section) {
  case BrowserKind::Logs:
    return core::RecordType::Log;
  case BrowserKind::Memos:
    return core::RecordType::Memo;
  case BrowserKind::Todos:
    return core::RecordType::Todo;
  }
  throw std::logic_error("Unknown Browser Section");
}
} // namespace

std::shared_ptr<navigation::INavigable>
BrowserPage::resolve_child(const navigation::Anchor& child, const navigation::Context&) const {
  if (!child.is<TopBar>()) return {};
  return top_bar_;
}
void BrowserPage::set_navigation_manager(navigation::Manager* manager) {
  if (manager_ == manager) return;
  manager_ = manager;
  top_bar_->set_navigation_manager(manager);
}
BrowserKind BrowserPage::active_browser() const {
  if (manager_ && manager_->current_location().size() >= 3)
    if (auto browser = Explorer::browser_kind(manager_->current_location()[2])) return *browser;
  return top_bar_->displayed();
}
void BrowserPage::navigation_changed(const navigation::Location& location) {
  const auto browser = location.size() >= 3
                           ? Explorer::browser_kind(location[2]).value_or(top_bar_->displayed())
                           : top_bar_->displayed();
  saved_.browser = browser;
  top_bar_->displayed(browser);
  std::optional<core::Id> directory;
  for (const auto& anchor : location)
    if (const auto* p = anchor.get_if<BrowsePosition>();
        p && p->kind == BrowsePosition::Kind::Directory)
      directory = p->id;
  if (queries_.query_type() != query_type(browser) || queries_.directory() != directory ||
      (!queries_.loading() && !queries_.result()))
    select(browser, directory);
  mount_browser();
  if (location.size() >= 3) {
    auto explorer = top_bar_->browser(browser);
    explorer->bind(manager_, navigation::Location(location.begin(), location.begin() + 3));
    explorer->location(location);
  } else {
    top_bar_->focus_browser(browser);
    navigation_->SetActiveChild(top_bar_.get());
  }
}
void BrowserPage::mount_browser() {
  const auto kind = active_browser();
  auto explorer = top_bar_->browser(kind);
  if (!explorer) {
    UiServices services(queries_, [] {}, scheme_, state_);
    auto anchor = Explorer::browser_anchor(kind);
    if (!top_bar_->adopt_browser(anchor, anchor.construct(&services)))
      throw std::logic_error("Browser Page could not retain Explorer");
    explorer = top_bar_->browser(kind);
  }
  if (content_->ChildCount() && content_->ChildAt(0) == explorer) return;
  content_->DetachAllChildren();
  content_->Add(explorer);
}
void BrowserPage::reconcile_navigation() {
  if (auto explorer = top_bar_->browser(active_browser())) explorer->reconcile_navigation();
}
void BrowserPage::select(BrowserKind section, std::optional<core::Id> directory) {
  ++feedback_generation_;
  awaiting_result_ = true;
  loading_status_->begin(feedback_generation_);
  queries_.select(query_type(section), directory);
}
bool BrowserPage::OnEvent(ftxui::Event event) {
  // Mouse activation does not move the Logical Cursor.
  if (event.is_mouse()) return top_bar_->OnEvent(event);
  if (!content_->Focusable()) navigation_->SetActiveChild(top_bar_.get());
  const bool was_content = navigation_->ActiveChild() == content_;
  const bool handled = navigation_->OnEvent(event);
  const bool is_content = navigation_->ActiveChild() == content_;
  if (manager_ && was_content != is_content) {
    if (is_content) {
      if (manager_->current_location().back().is<TopBar>())
        manager_->down(top_bar_->target(
            active_browser(), {manager_->current_location(), manager_->current_location().size()}));
      top_bar_->browser(active_browser())->select_cursor();
    } else {
      top_bar_->focus_browser(active_browser());
      const auto& current = manager_->current_location();
      navigation::Location top(current.begin(), current.begin() + 2);
      manager_->cross(NavigableComponent::target(std::move(top), navigation::CrossMode::Switch,
                                                 {current, current.size()}));
    }
  }
  return handled;
}
ftxui::Element BrowserPage::OnRender() {
  using namespace ftxui;
  feedback_.clear();
  auto& message = feedback_;
  if (queries_.result()) {
    if (const auto* error = std::get_if<application::ApplicationError>(&*queries_.result()))
      message = error->message;
    else {
      const auto& value =
          std::get<application::Annotated<std::vector<core::RecordMetadata>>>(*queries_.result());
      if (!value.annotation.empty()) message = value.annotation.front().message;
    }
  }

  if (!content_->Focusable()) navigation_->SetActiveChild(top_bar_.get());
  // Container::Vertical does not propagate its child's flex requirement. Mark
  // content explicitly so long lists scroll instead of squeezing the Top Bar.
  return vbox({top_bar_->Render(), content_->Render() | flex}) | flex;
}
} // namespace folio::tui
