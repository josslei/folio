#pragma once
#include "tui/pages/page.hpp"
#include "tui/logic/state/state_preservable.hpp"
#include "tui/theme/color_scheme.hpp"
#include "tui/shell/ui_services.hpp"
#include "tui/logic/navigation/navigation_manager.hpp"
#include "tui/logic/navigation/navigable_component.hpp"
#include "tui/pages/browser/browser_query_controller.hpp"
#include "tui/pages/browser/top_bar.hpp"
#include "tui/pages/browser/explorers/explorer.hpp"
#include "tui/components/loading_status.hpp"
#include <ftxui/component/component_base.hpp>
#include <functional>
namespace folio::tui {
class LogsExplorer;
class DocumentsExplorer;
class TodosExplorer;
/// Browser-specific header, content and feedback. Borrows query state;
/// caller keeps it alive beyond the page and its child components.
class BrowserPage : public navigation::NavigableComponent, public Page, public IStatePreservable {
  // Factory-only construction ensures weak parent callbacks are always bound.
  struct ConstructionKey {};

public:
  using NavigationChildren = navigation::Children<LogsExplorer, DocumentsExplorer, TodosExplorer>;
  static std::shared_ptr<navigation::INavigable>
  construct(const navigation::ConstructionContext& context);
  static std::shared_ptr<BrowserPage> create(UiServices& services,
                                             std::shared_ptr<navigation::INavigable> prepared = {});
  static navigation::Location initial_location();

  static constexpr bool navigation_visitable = false;
  BrowserPage(ConstructionKey, BrowserQueryController& queries, std::function<void()> wake,
              std::chrono::milliseconds loading_delay = std::chrono::milliseconds(100),
              std::chrono::milliseconds loaded_duration = std::chrono::seconds(1),
              const ColorScheme& scheme = default_color_scheme(),
              std::shared_ptr<navigation::INavigable> prepared = {},
              std::shared_ptr<StatePreservation> state = {},
              const navigation::UnitDeclaration* unit = nullptr);
  void preserve() noexcept override;
  void restore() noexcept override;
  std::optional<navigation::Location> resume(const navigation::Context& context) const override;
  std::shared_ptr<StatePreservation> state() const { return state_; }
  ftxui::Element OnRender() override;
  bool OnEvent(ftxui::Event event) override;
  std::vector<ColumnLayout::Column> status_columns() override;
  std::shared_ptr<navigation::INavigable>
  resolve_child(const navigation::Anchor& child, const navigation::Context& context) const override;
  /// Shell binds its manager; unbind before Shell destruction.
  void set_navigation_manager(navigation::Manager* manager);
  void navigation_changed(const navigation::Location& location);
  void reconcile_navigation();
  /// Declare a Section Root below this Page; Exact focuses its TopBar section.
  navigation::Target
  target(BrowserKind browser, const navigation::Context& context,
         navigation::EntryBehavior entry = navigation::EntryBehavior::Exact) const;
  void host(const std::shared_ptr<navigation::INavigable>& destination,
            const navigation::Context& context) override;
  /// BrowserPage owns this distinct logical UI unit, though it is not Navigable.
  static const void* top_bar_identity() { return &top_bar_identity_; }
  BrowserKind active_browser() const;
  ~BrowserPage() override;

private:
  ftxui::Element feedback();
  /// Bind weak parent callbacks only after shared ownership is established.
  void bind_browser_context(std::weak_ptr<BrowserPage> owner);
  void activate_browser(BrowserKind browser);
  inline static const char top_bar_identity_ = 0;
  struct PreservedState {
    BrowserKind browser = BrowserKind::Logs;
  };
  std::shared_ptr<StatePreservation> state_;
  PreservedState saved_;
  const ColorScheme& scheme_;
  void select(BrowserKind section, std::optional<core::Id> directory);
  navigation::Manager* manager_ = nullptr;
  BrowserQueryController& queries_;
  std::shared_ptr<LoadingStatus> loading_status_;
  std::size_t feedback_generation_ = 0;
  bool awaiting_result_ = false;
  std::string feedback_;
  ftxui::Component navigation_;
  /// Mounts the selected Explorer; semantic child ownership remains with TopBar.
  void mount_browser();
  ftxui::Component content_;
  std::shared_ptr<TopBar> top_bar_;
};
template <> const navigation::Description& navigation::description<BrowserPage>();
} // namespace folio::tui
