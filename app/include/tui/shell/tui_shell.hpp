#pragma once
#include "tui/theme/color_scheme.hpp"
#include "tui/logic/ui_services.hpp"
#include "tui/logic/state/state_preservation.hpp"
#include "tui/logic/navigation/navigation_manager.hpp"
#include "tui/logic/navigation/navigable_component.hpp"
#include "tui/shell/bottom_bar.hpp"
#include <ftxui/component/component_base.hpp>
#include <functional>
#include <string>
namespace folio::tui {
class BrowserPage;
class BrowserQueryController;
/// Application-wide composition and Quit handling. Hosts a page and the Bottom
/// Bar. Feedback is read after page rendering; callback must outlive the Shell.
class TuiShell : public navigation::NavigableComponent {
public:
  using NavigationChildren = navigation::Children<BrowserPage>;
  TuiShell(ftxui::Component page, std::function<ftxui::Element()> feedback,
           std::function<void()> quit, const ColorScheme& scheme = default_color_scheme(),
           std::shared_ptr<UiServices> services = {}, navigation::Location initial_location = {});
  /// Runtime composition: Shell creates the single preservation facility before UI factories.
  TuiShell(BrowserQueryController& queries, std::function<void()> wake,
           std::function<ftxui::Element()> feedback, std::function<void()> quit,
           const ColorScheme& scheme = default_color_scheme());
  ~TuiShell() override;
  std::shared_ptr<navigation::INavigable>
  resolve_child(const navigation::Anchor& child, const navigation::Context& context) const override;
  StatePreservation& state_preservation() { return *preservation_; }
  ftxui::Component page() const { return page_; }
  navigation::Manager* navigation_manager() { return navigation_ ? &*navigation_ : nullptr; }
  void host(const std::shared_ptr<navigation::INavigable>& destination,
            const navigation::Context& context) override;
  ftxui::Element OnRender() override;
  bool OnEvent(ftxui::Event event) override;

private:
  void initialize_navigation(navigation::Location initial_location);
  std::shared_ptr<StatePreservation> preservation_;
  std::shared_ptr<UiServices> services_;
  std::optional<navigation::Manager> navigation_;
  const ColorScheme& scheme_;
  ftxui::Component page_;
  std::function<ftxui::Element()> feedback_;
  std::function<void()> quit_;
  std::shared_ptr<BottomBar> bottom_bar_;
};
template <> const navigation::Description& navigation::description<TuiShell>();
} // namespace folio::tui
