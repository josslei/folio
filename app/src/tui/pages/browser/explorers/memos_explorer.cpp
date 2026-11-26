#include "tui/pages/browser/explorers/memos_explorer.hpp"
#include "tui/shell/ui_services.hpp"
#include "frontend/time/date_time.hpp"
namespace folio::tui {
std::shared_ptr<navigation::INavigable>
MemosExplorer::construct(const navigation::ConstructionContext& context) {
  auto& services = ui_services(context);
  auto result = std::make_shared<MemosExplorer>(services.queries, services.scheme,
                                                services.preservation, context.unit);
  result->restore();
  return result;
}
MemosExplorer::MemosExplorer(BrowserQueryController& queries, const ColorScheme& scheme,
                             std::shared_ptr<StatePreservation> state,
                             const navigation::UnitDeclaration* unit)
    : Explorer(BrowserKind::Memos, queries, scheme, navigation::description<MemosExplorer>(),
               std::move(state), unit) {
  columns({column("NAME / TITLE", 0, 0), column("TAGS", 24, 1), column("MODIFIED", 16, 2)});
}
template <> const navigation::Description& navigation::description<MemosExplorer>() {
  static const auto value = navigation::NavigableComponent::describe<MemosExplorer>();
  return value;
}
std::string MemosExplorer::record_cell(std::size_t index, int column) const {
  const auto& value = std::get<core::MemoMetadata>(record_items()[index]);
  if (column == 0) return value.title;
  if (column == 2)
    return application::time::local_timestamp_text(value.modified.timestamp).value_or("—");
  std::string tags;
  for (const auto& tag : value.tags) {
    if (!tags.empty()) tags += ", ";
    tags += tag.value;
  }
  return tags;
}
} // namespace folio::tui
