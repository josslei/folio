#pragma once
#include "tui/logic/navigation/navigation.hpp"
#include "tui/logic/state/state_preservation.hpp"
#include "tui/theme/color_scheme.hpp"
#include <chrono>
namespace folio::application {
class BackendConnectionHandle;
}
namespace folio::tui {
class BrowserQueryController;
/// Shell-composed dependencies borrowed by UI construction factories.
/// This bundle wires controllers, preservation and presentation settings; it owns
/// no navigation or query policy. Static declarations retain none of it.
struct UiServices : navigation::ConstructionServices {
  BrowserQueryController& queries;
  /// Borrowed Frontend API; required only when constructing RecordPad.
  application::BackendConnectionHandle* backend = nullptr;
  std::function<void()> wake;
  const ColorScheme& scheme;
  std::shared_ptr<StatePreservation> preservation;
  std::chrono::milliseconds loading_delay;
  std::chrono::milliseconds loaded_duration;
  UiServices(
      BrowserQueryController& queries, std::function<void()> wake,
      const ColorScheme& scheme = default_color_scheme(),
      std::shared_ptr<StatePreservation> preservation = std::make_shared<StatePreservation>(),
      std::chrono::milliseconds delay = std::chrono::milliseconds(100),
      std::chrono::milliseconds duration = std::chrono::seconds(1))
      : queries(queries), wake(std::move(wake)), scheme(scheme),
        preservation(std::move(preservation)), loading_delay(delay), loaded_duration(duration) {}
};
inline UiServices& ui_services(const navigation::ConstructionContext& context) {
  auto* services = dynamic_cast<UiServices*>(context.services);
  if (!services || !context.unit) throw std::logic_error("Missing UI construction context");
  return *services;
}
} // namespace folio::tui
