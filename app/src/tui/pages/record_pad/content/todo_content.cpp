#include "tui/pages/record_pad/content/todo_content.hpp"
#include "frontend/time/date_time.hpp"
#include <ftxui/dom/elements.hpp>
#include <algorithm>
#include <concepts>
#include <type_traits>

namespace folio::tui {
TodoContent::TodoContent(RecordText::Cursor& state) : RecordText(state) {}
void TodoContent::show(const core::Todo::Snapshot& snapshot) {
  completion_mark_ = snapshot.status == core::TodoStatus::Completed ? "[x] " : "[ ] ";
  const char* priority[] = {"None", "Low", "Medium", "High"};
  priority_ = std::string("Priority: ") + priority[static_cast<int>(snapshot.priority)];
  due_ = "Due: —";
  if (snapshot.due_date)
    due_ = "Due: " +
           std::visit(
               [](const auto& date) {
                 if constexpr (std::same_as<std::decay_t<decltype(date)>, core::DateContext>)
                   return application::time::date_text(date.date).value_or("—");
                 else
                   return application::time::local_timestamp_text(date.timestamp).value_or("—");
               },
               *snapshot.due_date);
  const auto completed = std::count_if(snapshot.checkboxes.begin(), snapshot.checkboxes.end(),
                                       [](const auto& task) { return task.completed; });
  completion_ =
      std::to_string(completed) + " / " + std::to_string(snapshot.checkboxes.size()) + " completed";
  std::string main;
  for (const auto& task : snapshot.checkboxes)
    main += std::string(task.completed ? "[x] " : "[ ] ") + task.content + "\n";
  if (snapshot.checkboxes.empty()) main = "No checkboxes.\n";
  main += "\nNOTES\n\n" + snapshot.notes;
  RecordText::source(snapshot.common.title, std::move(main));
}
ftxui::Element TodoContent::OnRender() {
  using namespace ftxui;
  auto schedule = hbox({text(due_) | flex, text(priority_)});
  auto tasks = hbox({text("SUBTASKS") | bold, filler(), text(completion_) | dim});
  auto heading = hbox({text(completion_mark_) | bold, title() | bold | flex});
  auto body = vbox({heading, unselectable(separator()), text(""), schedule, text(""), tasks,
                    text(""), RecordText::body() | flex});
  return body | flex;
}
} // namespace folio::tui
