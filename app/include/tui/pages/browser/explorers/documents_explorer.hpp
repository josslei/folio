#pragma once
#include "tui/pages/browser/explorers/explorer.hpp"
namespace folio::tui {
/// Documents-specific browsing UI, Navigation identity and list presentation.
class DocumentsExplorer final : public Explorer {
public:
  using NavigationChildren = navigation::Children<>;
  static std::shared_ptr<navigation::INavigable>
  construct(const navigation::ConstructionContext& context);
  DocumentsExplorer(BrowserQueryController& queries, const ColorScheme& scheme,
                    std::shared_ptr<StatePreservation> state,
                    const navigation::UnitDeclaration* unit = nullptr);

private:
  std::string record_cell(std::size_t index, int column) const override;
  int directory_column() const override { return 0; }
};
template <> const navigation::Description& navigation::description<DocumentsExplorer>();
} // namespace folio::tui
