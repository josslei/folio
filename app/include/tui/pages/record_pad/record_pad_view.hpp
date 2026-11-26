#pragma once
#include "frontend/access/record_loader.hpp"
#include "tui/pages/record_pad/content/record_text.hpp"
#include <optional>
#include <string>
#include <vector>

namespace folio::tui {
/// Selects the type-specific read-only body and supplies shared presentation fields;
/// owns no Navigation identity, source loading, draft or preservation Slot.
class RecordPadView : public ftxui::ComponentBase {
public:
  /// Read-only fields supplied to the Page header and Status Bar.
  struct Presentation {
    std::string title = "Record";
    std::string log_date;
    std::string kind = "RECORD";
    std::string context;
  };
  /// The Page owns state and must keep it alive until this component is destroyed.
  explicit RecordPadView(RecordText::Cursor& state);
  /// Format source content; unavailable placeholders leave reading offsets intact.
  /// The snapshot is borrowed only for this call, never retained.
  void show(const std::optional<application::RecordSnapshot>& snapshot, bool loading);
  /// Apply a loaded content address; unavailable placeholders leave it unapplied.
  void locate(RecordText::Cursor cursor);
  const Presentation& presentation() const { return presentation_; }
  bool Focusable() const override { return true; }
  bool OnEvent(ftxui::Event event) override;
  ftxui::Element OnRender() override;

private:
  /// Replace only when the Record type changes; repeated Loads retain body interaction state.
  void show_body(const application::RecordSnapshot& snapshot);
  RecordText::Cursor& state_;
  std::shared_ptr<RecordText> body_;
  Presentation presentation_;
  bool available_ = false;
  bool loading_ = false;
};
} // namespace folio::tui
