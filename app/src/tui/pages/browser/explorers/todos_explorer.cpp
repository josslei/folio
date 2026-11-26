#include "tui/pages/browser/explorers/todos_explorer.hpp"
#include "tui/shell/ui_services.hpp"
#include "frontend/time/date_time.hpp"
namespace folio::tui {
std::shared_ptr<navigation::INavigable>
TodosExplorer::construct(const navigation::ConstructionContext& context) {
  auto& services = ui_services(context);
  auto result = std::make_shared<TodosExplorer>(services.queries, services.scheme,
                                                services.preservation, context.unit);
  result->restore();
  return result;
}
TodosExplorer::TodosExplorer(BrowserQueryController& queries, const ColorScheme& scheme,
                             std::shared_ptr<StatePreservation> state,
                             const navigation::UnitDeclaration* unit)
    : Explorer(BrowserKind::Todos, queries, scheme, navigation::description<TodosExplorer>(),
               std::move(state), unit) {
  columns({column("", 3, 0, ListView::Alignment::Center), column("TITLE", 0, 1),
           column("PRIORITY", 8, 2), column("DUE DATE", 16, 3),
           column("SUBTASKS", 8, 4, ListView::Alignment::Right)});
}
template <> const navigation::Description& navigation::description<TodosExplorer>() {
  static const auto value = navigation::NavigableComponent::describe<TodosExplorer>();
  return value;
}
std::string TodosExplorer::record_cell(std::size_t index, int column) const {
  const auto& value = std::get<core::TodoMetadata>(record_items()[index]);
  if (column == 0) return value.status == core::TodoStatus::Completed ? "[x]" : "[ ]";
  if (column == 1) return value.title;
  if (column == 2) {
    switch (value.priority) {
    case core::TodoPriority::None:
      return "None";
    case core::TodoPriority::Low:
      return "Low";
    case core::TodoPriority::Medium:
      return "Medium";
    case core::TodoPriority::High:
      return "High";
    }
  }
  if (column == 3 && value.due_date)
    return std::visit(
        [](const auto& due) {
          if constexpr (std::is_same_v<std::decay_t<decltype(due)>, core::DateContext>)
            return application::time::date_text(due.date).value_or("—");
          else
            return application::time::local_timestamp_text(due.timestamp).value_or("—");
        },
        *value.due_date);
  return "—";
}
ftxui::Element TodosExplorer::decorate(ftxui::Element row, std::size_t index) const {
  if (index >= directory_count() &&
      std::get<core::TodoMetadata>(record_items()[index - directory_count()]).status ==
          core::TodoStatus::Completed)
    return row | ftxui::dim;
  return row;
}
} // namespace folio::tui
