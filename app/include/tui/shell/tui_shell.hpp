#pragma once
#include <folio/core/types.hpp>
#include "tui/theme/color_scheme.hpp"
#include "tui/shell/ui_services.hpp"
#include "tui/logic/state/state_preservation.hpp"
#include "tui/logic/navigation/navigation_manager.hpp"
#include "tui/logic/navigation/navigable_component.hpp"
#include "tui/shell/bottom_bar.hpp"
#include "tui/pages/page.hpp"
#include <ftxui/component/component_base.hpp>
#include <functional>
#include <iosfwd>
#include <string_view>
#include <string>
namespace folio::tui {
class BrowserPage;
class RecordPadPage;
class BrowserQueryController;
/// Application-wide composition and Quit handling. Hosts a page and the Bottom
/// Bar. Pages supply status columns through Page, independently of Navigation.
/// Optional global notices augment Page content; callbacks must outlive Shell.
class TuiShell : public navigation::NavigableComponent {
public:
  using NavigationChildren = navigation::Children<BrowserPage, RecordPadPage>;
  TuiShell(ftxui::Component page, std::function<void()> quit,
           const ColorScheme& scheme = default_color_scheme(),
           std::shared_ptr<UiServices> services = {}, navigation::Location initial_location = {},
           std::function<ftxui::Element()> global_status = {});
  /// Runtime composition: Shell creates the single preservation facility before UI factories.
  TuiShell(BrowserQueryController& queries, std::function<void()> wake, std::function<void()> quit,
           const ColorScheme& scheme = default_color_scheme(),
           application::BackendConnectionHandle* backend = nullptr,
           std::function<ftxui::Element()> global_status = {});
  ~TuiShell() override;
  std::shared_ptr<navigation::INavigable>
  resolve_child(const navigation::Anchor& child, const navigation::Context& context) const override;
  StatePreservation& state_preservation() { return *preservation_; }
  ftxui::Component page() const { return page_; }
  navigation::Manager* navigation_manager() { return navigation_ ? &*navigation_ : nullptr; }
  void host(const std::shared_ptr<navigation::INavigable>& destination,
            const navigation::Context& context) override;
  ftxui::Element OnRender() override;
  void process_completion();
  /// Route an invalidation to the retained RecordPad without creating another unit.
  void invalidate_record(std::optional<core::Id> id = {});
  /// Emit an automatic clipboard write for completed application text selection.
  /// No navigation or clipboard acknowledgment; terminal policy may ignore OSC52.
  /// output is the terminal stream, supplied by the TUI entry point.
  void copy_selection(std::string_view selected, std::ostream& output) const;
  bool OnEvent(ftxui::Event event) override;

private:
  void initialize_navigation(navigation::Location initial_location);
  std::shared_ptr<StatePreservation> preservation_;
  std::shared_ptr<UiServices> services_;
  std::optional<navigation::Manager> navigation_;
  const ColorScheme& scheme_;
  ftxui::Component page_;
  std::shared_ptr<Page> active_page_;
  std::shared_ptr<BrowserPage> browser_page_;
  std::shared_ptr<RecordPadPage> record_pad_;
  std::function<ftxui::Element()> global_status_;
  std::function<void()> quit_;
  std::shared_ptr<BottomBar> bottom_bar_;
};
template <> const navigation::Description& navigation::description<TuiShell>();
} // namespace folio::tui
