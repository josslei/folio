#pragma once
#include "frontend/access/record_loader.hpp"
#include "tui/theme/color_scheme.hpp"
#include <ftxui/component/component_base.hpp>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace folio::tui {
/// Read-only Record-specific metadata composition shared by the Drawer framework.
/// The Page owns scroll state and resolves Directory names; no Navigation identity.
class RecordMetadata : public ftxui::ComponentBase {
public:
  struct State {
    int row = 0;
  };
  /// Borrowed state and scheme must outlive this component.
  RecordMetadata(State& state, const ColorScheme& scheme);
  /// Replace display fields without resetting scroll. Missing Directory names are unavailable.
  void show(const std::optional<application::RecordSnapshot>& snapshot,
            const std::optional<std::string>& directory_name = {});
  bool Focusable() const override { return true; }
  bool OnEvent(ftxui::Event event) override;
  ftxui::Element OnRender() override;

private:
  struct Section {
    std::string title;
    std::vector<std::pair<std::string, std::string>> fields;
    std::vector<std::string> tags;
  };
  State& state_;
  const ColorScheme& scheme_;
  std::vector<Section> sections_;
  ftxui::Box viewport_;
  int rows_ = 1;
};
} // namespace folio::tui
