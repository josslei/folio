#pragma once
#include "tui/components/text_view.hpp"

namespace folio::tui {
/// One local title/body cursor surface shared by Record-specific layouts.
/// No Navigation calls, independent logical identity, or extra Tab stop.
class RecordText : public ftxui::ComponentBase {
public:
  enum class Area { Title, Body };
  /// Zero-based terminal-cell address. The Page owns and preserves the live value.
  struct Cursor {
    Area area = Area::Title;
    TextViewState position;
    bool operator==(const Cursor&) const = default;
  };
  /// State must outlive the surface. Inactive controls hold no preserved cursor copy.
  explicit RecordText(Cursor& state);
  /// Apply an explicit address to loaded text without initiating Navigation.
  void locate(Cursor cursor);
  bool Focusable() const override { return true; }
  ftxui::Component ActiveChild() override;
  void SetActiveChild(ftxui::ComponentBase* child) override;
  bool OnEvent(ftxui::Event event) override;
  ftxui::Element OnRender() override = 0;

protected:
  /// Replace source fields and reconcile the caller-owned cursor against their bounds.
  void source(std::string title, std::string body);
  ftxui::Element title();
  ftxui::Element body();

private:
  Cursor& state_;
  TextViewState title_state_, body_state_;
  std::shared_ptr<TextView> title_, body_;
};
} // namespace folio::tui
