#pragma once
#include "tui/pages/record_pad/content/record_text.hpp"
#include <folio/core/todo.hpp>

namespace folio::tui {
/// RecordPad's Todo content and type-specific layout composition.
/// Currently uses read-only controls; editable controls remain future work.
/// No logical-unit identity or Slot; the Page owns the borrowed reading state.
class TodoContent : public RecordText {
public:
  /// State must outlive this component. Rendering and input delegate to its children.
  explicit TodoContent(RecordText::Cursor& state);
  /// Borrow the source for this call; update presentation without navigating.
  void show(const core::Todo::Snapshot& snapshot);

  ftxui::Element OnRender() override;

private:
  std::string completion_mark_, due_, priority_, completion_;
};
} // namespace folio::tui
