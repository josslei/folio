#pragma once
#include "tui/logic/state/state_preservable.hpp"
#include "tui/theme/color_scheme.hpp"
#include "tui/pages/browser/browse_position.hpp"
#include "tui/logic/state/state_preservation.hpp"
#include <ftxui/component/component_base.hpp>
#include <ftxui/screen/box.hpp>
#include <array>
#include <functional>
#include <memory>
#include <optional>
namespace folio::tui {
class Explorer;
/// Preserved interaction state of BrowserPage's TopBar.
struct TopBarState {
  int cursor = 0;
  int displayed = 0;
};
/// Presentation owner of Explorer instances; no semantic Location of its own.
class TopBar : public ftxui::ComponentBase, public IStatePreservable {
public:
  /// The owner supplies a nonnull stable logical identity and calls restore once
  /// before interaction. Neither restoration nor ownership creates a Location.
  TopBar(const void* identity, std::function<void(BrowserKind)> select,
         std::function<std::optional<BrowserKind>()> active,
         const ColorScheme& scheme = default_color_scheme(),
         std::shared_ptr<StatePreservation> state = {});
  ~TopBar() override;
  void preserve() noexcept override;
  void restore() noexcept override;
  std::shared_ptr<Explorer> browser(BrowserKind kind) const;
  /// Retain a logical Explorer instance without selecting or mounting it.
  bool adopt_browser(const std::shared_ptr<Explorer>& browser);
  std::shared_ptr<StatePreservation> state() const { return state_; }
  BrowserKind displayed() const { return static_cast<BrowserKind>(saved_.displayed); }
  void displayed(BrowserKind kind) { saved_.displayed = static_cast<int>(kind); }
  ftxui::Element OnRender() override;
  bool OnEvent(ftxui::Event event) override;
  /// Bind weak Page-owned actions after shared Page construction.
  void set_browser_context(std::function<void(BrowserKind)> select,
                           std::function<std::optional<BrowserKind>()> active);
  bool Focusable() const override { return true; }
  /// Returning from browser content targets its corresponding tab, without activation.
  void focus_browser(BrowserKind browser) { saved_.cursor = static_cast<int>(browser); }

private:
  const void* identity_;
  // Logical children may exist before BrowserPage mounts them visually.
  std::array<std::shared_ptr<Explorer>, 3> browsers_;
  const ColorScheme& scheme_;
  void activate(int index);
  std::function<void(BrowserKind)> select_;
  std::function<std::optional<BrowserKind>()> active_;
  std::shared_ptr<StatePreservation> state_;
  TopBarState saved_;
  bool preservation_ready_ = false;
  std::array<ftxui::Box, 3> boxes_{};
};
} // namespace folio::tui
