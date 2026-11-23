#pragma once
#include "tui/logic/state/state_preservable.hpp"
#include "tui/theme/color_scheme.hpp"
#include "tui/logic/browser/browse_position.hpp"
#include "tui/logic/state/state_preservation.hpp"
#include "tui/logic/navigation/navigable_component.hpp"
#include <ftxui/component/component_base.hpp>
#include <ftxui/screen/box.hpp>
#include <array>
#include <functional>
namespace folio::tui {
namespace navigation {
class Manager;
}
class Explorer;
class BrowserQueryController;
class LogsExplorer;
class MemosExplorer;
class TodosExplorer;
/// Structural parent of the three browsers; tab activation and keyboard cursor.
struct TopBarState {
  int cursor = 0;
  int displayed = 0;
};
class TopBar : public navigation::NavigableComponent, public IStatePreservable {
public:
  using NavigationChildren = navigation::Children<LogsExplorer, MemosExplorer, TodosExplorer>;
  static std::shared_ptr<navigation::INavigable>
  construct(const navigation::ConstructionContext& context);

  TopBar(std::function<void(BrowserKind)> select,
         std::function<std::optional<BrowserKind>()> active,
         const ColorScheme& scheme = default_color_scheme(),
         std::shared_ptr<StatePreservation> state = {},
         const navigation::UnitDeclaration* unit = nullptr);
  ~TopBar() override;
  void preserve() noexcept override;
  void restore() noexcept override;
  std::shared_ptr<Explorer> browser(BrowserKind kind) const;
  bool adopt_browser(const navigation::Anchor& anchor,
                     const std::shared_ptr<navigation::INavigable>& browser);
  std::shared_ptr<StatePreservation> state() const { return state_; }
  BrowserKind displayed() const { return static_cast<BrowserKind>(saved_.displayed); }
  void displayed(BrowserKind kind) { saved_.displayed = static_cast<int>(kind); }
  std::vector<navigation::Target> children(const navigation::Context& context) const override;
  std::optional<navigation::Location> resume(const navigation::Context& context) const override;
  std::shared_ptr<navigation::INavigable>
  resolve_child(const navigation::Anchor& child, const navigation::Context& context) const override;
  void host(const std::shared_ptr<navigation::INavigable>& destination,
            const navigation::Context& context) override;
  ftxui::Element OnRender() override;
  bool OnEvent(ftxui::Event event) override;
  /// Bind Page-owned composition after independent factory construction.
  void set_browser_context(std::function<void(BrowserKind)> select,
                           std::function<std::optional<BrowserKind>()> active,
                           std::function<bool()> content_focused = {},
                           std::function<void()> focus_content = {});
  void set_navigation_manager(navigation::Manager* manager) { manager_ = manager; }
  bool Focusable() const override { return true; }
  /// Returning from browser content targets its corresponding tab, without activation.
  void focus_browser(BrowserKind browser) { saved_.cursor = static_cast<int>(browser); }
  navigation::Target target(BrowserKind browser, const navigation::Context& context) const;

private:
  navigation::Manager* manager_ = nullptr;
  // Logical children may exist before BrowserPage mounts them visually.
  std::array<std::shared_ptr<Explorer>, 3> browsers_;
  std::function<bool()> content_focused_;
  std::function<void()> focus_content_;
  const ColorScheme& scheme_;
  void activate(int index);
  std::function<void(BrowserKind)> select_;
  std::function<std::optional<BrowserKind>()> active_;
  std::shared_ptr<StatePreservation> state_;
  TopBarState saved_;
  std::array<ftxui::Box, 3> boxes_{};
};
template <> const navigation::Description& navigation::description<TopBar>();
} // namespace folio::tui
