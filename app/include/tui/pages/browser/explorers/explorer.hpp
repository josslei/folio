#pragma once
#include "tui/components/list_view.hpp"
#include "tui/pages/browser/explorers/explorer_model.hpp"
#include "tui/logic/navigation/navigable_component.hpp"
#include "tui/logic/state/state_preservable.hpp"
#include "tui/logic/state/state_preservation.hpp"
namespace folio::tui {
/// Page-local UI composition and capability bridge for concrete Explorers.
/// Nonvisual browsing behavior is delegated to the owned ExplorerModel.
class Explorer : public navigation::NavigableComponent,
                 public IStatePreservable,
                 public std::enable_shared_from_this<Explorer> {
public:
  /// Concrete UI registration adapters; the browsing model knows no UI classes.
  BrowserKind kind() const { return kind_; }
  static navigation::Anchor browser_anchor(BrowserKind browser);
  static std::optional<BrowserKind> browser_kind(const navigation::Anchor& anchor);
  Explorer(BrowserKind kind, BrowserQueryController& queries, const ColorScheme& scheme,
           const navigation::Description& description, std::shared_ptr<StatePreservation> session,
           const navigation::UnitDeclaration* unit);
  ~Explorer() override;
  void preserve() noexcept override;
  void restore() noexcept override;
  void bind(navigation::Manager* manager, navigation::Location root);
  bool represents(const navigation::Anchor& anchor,
                  const navigation::Context& context) const override;
  std::shared_ptr<navigation::INavigable> resolve_child(const navigation::Anchor& anchor,
                                                        const navigation::Context&) const override;
  std::vector<navigation::Target> children(const navigation::Context& context) const override;
  std::optional<navigation::Location> resume(const navigation::Context& context) const override;
  void location(const navigation::Location& path);
  /// Explicit focus entry selects the retained cursor row if no entry is selected.
  /// Uses ordinary cursor navigation; rendering and Exact destinations stay passive.
  void select_cursor();
  bool Focusable() const override;
  ftxui::Component ActiveChild() override;
  bool OnEvent(ftxui::Event event) override;
  ftxui::Element OnRender() override;
  void reconcile();
  /// Explicit idle reconciliation, never from rendering or a transition callback.
  /// A successful replacement result can prove a remembered entry is missing.
  void reconcile_navigation();

protected:
  virtual std::string record_cell(std::size_t index, int column) const = 0;
  virtual int directory_column() const = 0;
  virtual ftxui::Element decorate(ftxui::Element row, std::size_t) const;
  void columns(std::vector<ListView::Column> columns);
  ListView::Column column(std::string name, int width, int number,
                          ListView::Alignment alignment = ListView::Alignment::Left);
  const application::RecordMetadataList& record_items() const;
  std::size_t directory_count() const;

private:
  std::shared_ptr<StatePreservation> session_;
  ExplorerModel model_;
  navigation::Manager* manager_ = nullptr;
  BrowserKind kind_;
  std::shared_ptr<ListView> list_;
};
} // namespace folio::tui
