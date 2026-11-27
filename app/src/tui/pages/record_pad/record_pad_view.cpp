#include "tui/pages/record_pad/record_pad_view.hpp"
#include "frontend/time/date_time.hpp"
#include "tui/pages/record_pad/content/log_content.hpp"
#include "tui/pages/record_pad/content/document_content.hpp"
#include "tui/pages/record_pad/content/todo_content.hpp"
#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>
#include <concepts>
#include <type_traits>

namespace folio::tui {
RecordPadView::RecordPadView(RecordText::Cursor& state) : state_(state) {}
void RecordPadView::show_body(const application::RecordSnapshot& snapshot) {
  std::visit(
      [this](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        using Body =
            std::conditional_t<std::same_as<T, core::Log::Snapshot>, LogContent,
                               std::conditional_t<std::same_as<T, core::Document::Snapshot>,
                                                  DocumentContent, TodoContent>>;
        auto body = std::dynamic_pointer_cast<Body>(body_);
        if (!body) {
          body = std::make_shared<Body>(state_);
          if (body_) body_->Detach();
          body_ = body;
          Add(body_);
        }
        body->show(value);
      },
      snapshot);
}
void RecordPadView::show(const std::optional<application::RecordSnapshot>& snapshot, bool loading) {
  available_ = snapshot.has_value();
  loading_ = loading;
  presentation_ = {};
  // A placeholder cannot establish valid scroll bounds for preserved reading state.
  if (!snapshot) return;
  show_body(*snapshot);
  std::visit(
      [this](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        presentation_.title = value.common.title;
        if constexpr (std::same_as<T, core::Log::Snapshot>) {
          presentation_.kind = "LOG";
          presentation_.log_date = application::time::date_text(value.log_date.date).value_or("—");
          presentation_.context = presentation_.log_date;
        }
        if constexpr (std::same_as<T, core::Document::Snapshot>) {
          presentation_.kind = "DOCUMENT";
          presentation_.context = value.directory_id ? "Directory" : "Root";
        }
        if constexpr (std::same_as<T, core::Todo::Snapshot>) {
          presentation_.kind = "TODO";
          presentation_.context =
              value.status == core::TodoStatus::Completed ? "COMPLETED" : "ACTIVE";
        }
      },
      *snapshot);
}

void RecordPadView::locate(RecordText::Cursor cursor) {
  if (available_) body_->locate(cursor);
}

bool RecordPadView::OnEvent(ftxui::Event event) {
  return available_ && body_->OnEvent(event);
}
ftxui::Element RecordPadView::OnRender() {
  if (available_) return body_->Render();
  return ftxui::text(loading_ ? "Loading Record…" : "Record could not be loaded.");
}
} // namespace folio::tui
