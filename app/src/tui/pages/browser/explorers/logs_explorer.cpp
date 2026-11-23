#include "tui/pages/browser/explorers/logs_explorer.hpp"
#include "tui/logic/ui_services.hpp"
#include "tui/formatting/date_time.hpp"
namespace folio::tui {
std::shared_ptr<navigation::INavigable>
LogsExplorer::construct(const navigation::ConstructionContext& context) {
  auto& services = ui_services(context);
  auto result = std::make_shared<LogsExplorer>(services.queries, services.scheme,
                                               services.preservation, context.unit);
  result->restore();
  return result;
}
LogsExplorer::LogsExplorer(BrowserQueryController& queries, const ColorScheme& scheme,
                           std::shared_ptr<StatePreservation> state,
                           const navigation::UnitDeclaration* unit)
    : Explorer(BrowserKind::Logs, queries, scheme, navigation::description<LogsExplorer>(),
               std::move(state), unit) {
  columns({column("DATE", 10, 0), column("TIME", 5, 1), column("TITLE", 0, 2)});
}
template <> const navigation::Description& navigation::description<LogsExplorer>() {
  static const auto value = navigation::NavigableComponent::describe<LogsExplorer>();
  return value;
}
std::string LogsExplorer::record_cell(std::size_t index, int column) const {
  const auto& value = std::get<core::LogMetadata>(record_items()[index]);
  if (column == 0) {
    if (index &&
        std::get<core::LogMetadata>(record_items()[index - 1]).log_date.date == value.log_date.date)
      return "";
    return formatting::date_text(value.log_date.date);
  }
  return column == 1 ? formatting::time_text(value.created.timestamp) : value.title;
}
} // namespace folio::tui
