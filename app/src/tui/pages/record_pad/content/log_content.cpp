#include "tui/pages/record_pad/content/log_content.hpp"
#include "frontend/time/date_time.hpp"
#include <ftxui/dom/elements.hpp>

namespace folio::tui {
LogContent::LogContent(RecordText::Cursor& state) : RecordText(state) {}
void LogContent::show(const core::Log::Snapshot& snapshot) {
  date_ = application::time::date_text(snapshot.log_date.date).value_or("—");
  weekday_.clear();
  if (snapshot.log_date.date.ok()) {
    constexpr const char* days[] = {"SUNDAY",   "MONDAY", "TUESDAY", "WEDNESDAY",
                                    "THURSDAY", "FRIDAY", "SATURDAY"};
    weekday_ =
        days[std::chrono::weekday{std::chrono::sys_days{snapshot.log_date.date}}.c_encoding()];
    // Spacious calendar presentation; the shared status bar retains the compact ISO date.
    date_.replace(7, 1, " / ");
    date_.replace(4, 1, " / ");
  }
  RecordText::source(snapshot.common.title, snapshot.content);
}
ftxui::Element LogContent::OnRender() {
  using namespace ftxui;
  auto date = hbox({text(date_) | bold, filler(), text(weekday_) | dim});
  auto body = vbox({date, text(""), title() | bold, unselectable(separator()), text(""),
                    RecordText::body() | flex});
  return body | flex;
}
} // namespace folio::tui
