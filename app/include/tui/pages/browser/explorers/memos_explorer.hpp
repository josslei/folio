#pragma once
#include "tui/pages/browser/explorers/explorer.hpp"
namespace folio::tui {
/// Memos-specific browsing UI, Navigation identity and list presentation.
class MemosExplorer final : public Explorer {
public:
  using NavigationChildren = navigation::Children<>;
  static std::shared_ptr<navigation::INavigable>
  construct(const navigation::ConstructionContext& context);
  MemosExplorer(BrowserQueryController& queries, const ColorScheme& scheme,
                std::shared_ptr<StatePreservation> state,
                const navigation::UnitDeclaration* unit = nullptr);

private:
  std::string record_cell(std::size_t index, int column) const override;
  int directory_column() const override { return 0; }
};
template <> const navigation::Description& navigation::description<MemosExplorer>();
} // namespace folio::tui
