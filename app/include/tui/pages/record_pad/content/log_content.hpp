#pragma once
#include "tui/pages/record_pad/content/record_text.hpp"
#include <folio/core/log.hpp>

namespace folio::tui {
/// RecordPad's Log content and type-specific layout composition.
/// Currently uses read-only controls; editable controls remain future work.
/// No logical-unit identity or Slot; the Page owns the borrowed reading state.
class LogContent : public RecordText {
public:
  /// State must outlive this component. Rendering and input delegate to its children.
  explicit LogContent(RecordText::Cursor& state);
  /// Borrow the source for this call; update presentation without navigating.
  void show(const core::Log::Snapshot& snapshot);

  ftxui::Element OnRender() override;

private:
  std::string date_, weekday_;
};
} // namespace folio::tui
