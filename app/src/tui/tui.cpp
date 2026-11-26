#include "tui/tui.hpp"
#include "frontend/connection/backend_connection_handle.hpp"
#include "tui/pages/browser/browser_query_controller.hpp"
#include "tui/pages/browser/browser_page.hpp"
#include "tui/shell/tui_shell.hpp"
#include "tui/components/text_view.hpp"
#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>
#include <iostream>
#include <folio/config/configuration.hpp>

int folio::tui::run() {
  using namespace ftxui;
  auto settings = config::load_configuration();
  if (auto* error = std::get_if<config::ConfigurationError>(&settings)) {
    std::cerr << error->message << '\n';
    return 1;
  }
  const auto& id = std::get<config::EffectiveConfig>(settings).tui_theme;
  const auto* theme = find_theme(id);
  if (!theme) {
    std::cerr << "Unknown TUI Theme ID: " << id << '\n';
    return 1;
  }
  const auto& scheme = theme->scheme;
  auto connection = application::connect_or_start_backend();
  if (auto* error = std::get_if<application::internal::IpcError>(&connection)) {
    std::cerr << error->message << '\n';
    return 1;
  }
  auto& session = std::get<std::unique_ptr<application::ConnectionSession>>(connection);
  auto screen = ScreenInteractive::Fullscreen();
  const auto frontend_work = Event::Special("folio.frontend.work");
  application::BackendConnectionHandle backend(std::move(session),
                                               [&] { screen.PostEvent(frontend_work); });
  auto query_owner = std::make_shared<folio::tui::BrowserQueryController>(backend);
  auto& queries = *query_owner;
  bool available = true;
  auto component = std::make_shared<TuiShell>(
      queries, [&] { screen.PostEvent(Event::Custom); }, [&] { screen.Exit(); }, scheme, &backend,
      [&backend, &available, &scheme]() -> Element {
        if (!backend.connected()) return text("Disconnected") | color(scheme.error());
        if (!available) return text("Backend unavailable") | color(scheme.error());
        return {};
      });
  bool selecting = false;
  bool selection_finished = false;
  auto events = CatchEvent(component, [&](Event event) {
    if (event.is_mouse() && event.mouse().button == Mouse::Left) {
      if (event.mouse().motion == Mouse::Pressed) {
        selecting = true;
        selection_finished = false;
      }
      if (event.mouse().motion == Mouse::Released && selecting) {
        selecting = false;
        selection_finished = true;
      }
    }
    if (event != frontend_work) return false;
    const auto work = backend.take_pending_work();
    if (work.completion) {
      try {
        backend.process_completion();
      } catch (...) {
        available = false;
      }
    }
    if (work.session_changed) available = backend.connected();
    bool reload = false;
    if (work.push_notifications)
      for (const auto& notification : backend.take_push_notifications()) {
        std::visit(
            [&](const auto& notice) {
              using Notice = std::decay_t<decltype(notice)>;
              if constexpr (std::is_same_v<Notice, application::RecordChangeNotice>) {
                reload |= notice.metadata;
                if (notice.metadata || notice.content) component->invalidate_record(notice.id);
              } else if constexpr (std::is_same_v<Notice, application::CatalogChangeNotice>) {
                reload = true;
                // Refresh/uncertain effects invalidate loaded content. Scope is
                // conservative until the Viewer owns Directory membership data.
                if (notice.content) component->invalidate_record();
              } else if constexpr (std::is_same_v<Notice, application::AvailabilityChangeNotice>) {
                available = notice.state == application::SharedAvailability::Ready;
                reload |= available;
              }
            },
            notification);
      }
    if (reload) queries.invalidate();
    component->process_completion();
    queries.resume_pending();
    return true;
  });
  auto selectable = Renderer(events, [&] {
    return observe_selection(events->Render(), [&](std::string selected) {
      if (!selection_finished) return;
      selection_finished = false;
      component->copy_selection(selected, std::cout);
    });
  });
  screen.Loop(selectable);
  try {
    backend.finish_requests();
  } catch (...) {
    return 1;
  }
  return 0;
}
