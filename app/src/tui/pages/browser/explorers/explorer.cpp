#include "tui/pages/browser/explorers/explorer.hpp"
#include "tui/pages/browser/explorers/logs_explorer.hpp"
#include "tui/pages/browser/explorers/documents_explorer.hpp"
#include "tui/pages/browser/explorers/todos_explorer.hpp"
#include <ftxui/component/event.hpp>
#include "tui/pages/record_pad/record_pad_page.hpp"
namespace folio::tui {
navigation::Anchor Explorer::browser_anchor(BrowserKind browser) {
  switch (browser) {
  case BrowserKind::Logs:
    return navigation::description<LogsExplorer>().anchor;
  case BrowserKind::Documents:
    return navigation::description<DocumentsExplorer>().anchor;
  case BrowserKind::Todos:
    return navigation::description<TodosExplorer>().anchor;
  }
  throw std::invalid_argument("Unknown Browser kind");
}
std::optional<BrowserKind> Explorer::browser_kind(const navigation::Anchor& anchor) {
  if (anchor.is<LogsExplorer>()) return BrowserKind::Logs;
  if (anchor.is<DocumentsExplorer>()) return BrowserKind::Documents;
  if (anchor.is<TodosExplorer>()) return BrowserKind::Todos;
  return {};
}

Explorer::Explorer(BrowserKind kind, BrowserQueryController& queries, const ColorScheme& scheme,
                   const navigation::Description& description,
                   std::shared_ptr<StatePreservation> session,
                   const navigation::UnitDeclaration* unit)
    : NavigableComponent(description, unit), session_(std::move(session)),
      model_(kind, queries, this->unit()), kind_(kind),
      list_(std::make_shared<ListView>(model_.state().list, scheme)) {
  session_->prepare<ExplorerState>(&this->unit());
  Add(list_);
  list_->decorate(
      [this](ftxui::Element row, std::size_t index) { return decorate(std::move(row), index); });
  list_->empty_message("No Records");
  list_->on_select([this](std::size_t index) { model_.choose(index); });
  list_->on_activate([this](std::size_t index) {
    if (model_.activate(index)) return true;
    const auto* records = model_.records();
    if (!manager_ || !records || index < model_.directory_count() ||
        index - model_.directory_count() >= records->size())
      return false;
    model_.choose(index);
    const auto& metadata = (*records)[index - model_.directory_count()];
    const auto id = std::visit([](const auto& value) { return value.id; }, metadata);
    const auto type = kind_ == BrowserKind::Logs        ? core::RecordType::Log
                      : kind_ == BrowserKind::Documents ? core::RecordType::Document
                                                        : core::RecordType::Todo;
    const auto& current = manager_->current_location();
    manager_->cross(
        cross_target(RecordPadPage::destination({type, id}), {current, current.size()},
                     navigation::EntryBehavior::Exact,
                     {navigation::HistoryEdit::Push, navigation::ForwardPolicy::Discard}));
    return true;
  });
}
Explorer::~Explorer() {
  preserve();
}
void Explorer::preserve() noexcept {
  session_->preserve(&this->unit(), std::move(model_.state()));
}
void Explorer::restore() noexcept {
  if (auto value = session_->restore<ExplorerState>(&this->unit()))
    model_.state() = std::move(*value);
}
void Explorer::bind(navigation::Manager* manager, navigation::Location root) {
  manager_ = manager;
  model_.bind(manager, std::move(root));
}
bool Explorer::represents(const navigation::Anchor& anchor,
                          const navigation::Context& context) const {
  return model_.owns_position(anchor) || NavigableComponent::represents(anchor, context);
}
std::shared_ptr<navigation::INavigable> Explorer::resolve_child(const navigation::Anchor& anchor,
                                                                const navigation::Context&) const {
  return model_.owns_position(anchor) ? const_cast<Explorer*>(this)->shared_from_this() : nullptr;
}
std::vector<navigation::Target> Explorer::children(const navigation::Context& context) const {
  return model_.children(context);
}
std::optional<navigation::Location> Explorer::resume(const navigation::Context& context) const {
  return model_.resume(context);
}
void Explorer::location(const navigation::Location& path) {
  model_.location(path);
  list_->items(model_.count(), model_.loading());
}
void Explorer::select_cursor() {
  reconcile();
  if (Focusable() && !model_.state().list.highlighted) model_.choose(model_.state().list.cursor);
}
bool Explorer::Focusable() const {
  return !model_.loading() && model_.count() != 0;
}
ftxui::Component Explorer::ActiveChild() {
  return list_;
}
bool Explorer::OnEvent(ftxui::Event event) {
  reconcile();
  return list_->OnEvent(event);
}
ftxui::Element Explorer::OnRender() {
  reconcile();
  return list_->Render();
}
void Explorer::reconcile() {
  list_->items(model_.count(), model_.loading());
  model_.reconcile();
}
void Explorer::reconcile_navigation() {
  reconcile();
  model_.reconcile_navigation();
}
ftxui::Element Explorer::decorate(ftxui::Element row, std::size_t) const {
  return row;
}
void Explorer::columns(std::vector<ListView::Column> columns) {
  list_->columns(std::move(columns));
}
ListView::Column Explorer::column(std::string name, int width, int number,
                                  ListView::Alignment alignment) {
  return {std::move(name), width, alignment, [this, number](std::size_t index) {
            if (index < model_.directory_count())
              return number == directory_column() ? model_.directory_name(index) + "/"
                                                  : std::string{};
            return record_cell(index - model_.directory_count(), number);
          }};
}
const application::RecordMetadataList& Explorer::record_items() const {
  return *model_.records();
}
std::size_t Explorer::directory_count() const {
  return model_.directory_count();
}
} // namespace folio::tui
