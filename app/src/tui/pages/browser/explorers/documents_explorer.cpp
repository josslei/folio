#include "tui/pages/browser/explorers/documents_explorer.hpp"
#include "tui/shell/ui_services.hpp"
#include "frontend/time/date_time.hpp"
namespace folio::tui {
std::shared_ptr<navigation::INavigable>
DocumentsExplorer::construct(const navigation::ConstructionContext& context) {
  auto& services = ui_services(context);
  auto result = std::make_shared<DocumentsExplorer>(services.queries, services.scheme,
                                                    services.preservation, context.unit);
  result->restore();
  return result;
}
DocumentsExplorer::DocumentsExplorer(BrowserQueryController& queries, const ColorScheme& scheme,
                                     std::shared_ptr<StatePreservation> state,
                                     const navigation::UnitDeclaration* unit)
    : Explorer(BrowserKind::Documents, queries, scheme,
               navigation::description<DocumentsExplorer>(), std::move(state), unit) {
  columns({column("NAME / TITLE", 0, 0), column("TAGS", 24, 1), column("MODIFIED", 16, 2)});
}
template <> const navigation::Description& navigation::description<DocumentsExplorer>() {
  static const auto value = navigation::NavigableComponent::describe<DocumentsExplorer>();
  return value;
}
std::string DocumentsExplorer::record_cell(std::size_t index, int column) const {
  const auto& value = std::get<core::DocumentMetadata>(record_items()[index]);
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
