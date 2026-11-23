#pragma once
#include "tui/pages/browser/explorers/explorer.hpp"
namespace folio::tui {
/// Todos-specific browsing UI, Navigation identity and list presentation.
class TodosExplorer final : public Explorer {
public:
  using NavigationChildren = navigation::Children<>;
  static std::shared_ptr<navigation::INavigable>
  construct(const navigation::ConstructionContext& context);
  TodosExplorer(BrowserQueryController& queries, const ColorScheme& scheme,
                std::shared_ptr<StatePreservation> state,
                const navigation::UnitDeclaration* unit = nullptr);

private:
  std::string record_cell(std::size_t index, int column) const override;
  int directory_column() const override { return 1; }
  ftxui::Element decorate(ftxui::Element row, std::size_t index) const override;
};
template <> const navigation::Description& navigation::description<TodosExplorer>();
} // namespace folio::tui
