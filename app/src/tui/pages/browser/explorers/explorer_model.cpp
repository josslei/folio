#include "tui/pages/browser/explorers/explorer_model.hpp"
#include "tui/logic/navigation/navigation_manager.hpp"
#include <algorithm>
namespace folio::tui {
ExplorerModel::ExplorerModel(BrowserKind kind, BrowserQueryController& queries,
                             const navigation::UnitDeclaration& unit)
    : kind_(kind), queries_(queries), unit_(unit), subtree_(unit) {}
bool ExplorerModel::owns_position(const navigation::Anchor& anchor) const {
  const auto* position = anchor.get_if<BrowsePosition>();
  return position && position->browser == kind_;
}
bool ExplorerModel::loading() const {
  return queries_.loading();
}
const std::string& ExplorerModel::directory_name(std::size_t index) const {
  return queries_.directories()[index].name;
}
void ExplorerModel::bind(navigation::Manager* manager, navigation::Location root) {
  manager_ = manager;
  root_ = std::move(root);
}

std::vector<navigation::Target> ExplorerModel::children(const navigation::Context& context) const {
  if (context.depth == 0 || context.depth > context.path.size()) return {};
  const auto* position = context.path[context.depth - 1].get_if<BrowsePosition>();
  if (position && position->kind == BrowsePosition::Kind::DirectoryEntry) {
    auto opened = *position;
    opened.kind = BrowsePosition::Kind::Directory;
    return {subtree_.child(opened, context)};
  }
  if (position && position->kind == BrowsePosition::Kind::RecordEntry) return {};
  std::optional<core::Id> directory;
  if (position) directory = position->id;
  const auto type = kind_ == BrowserKind::Logs        ? core::RecordType::Log
                    : kind_ == BrowserKind::Documents ? core::RecordType::Document
                                                      : core::RecordType::Todo;
  if (queries_.loading() || queries_.query_type() != type || queries_.directory() != directory)
    return {};
  std::vector<navigation::Target> result;
  result.reserve(count());
  for (std::size_t i = 0; i < count(); ++i)
    result.push_back(subtree_.child(item(i), context));
  return result;
}

std::optional<navigation::Location>
ExplorerModel::resume(const navigation::Context& context) const {
  if (state_.last.size() > context.path.size() &&
      std::equal(context.path.begin(), context.path.end(), state_.last.begin())) {
    auto result = context.path;
    for (auto i = context.path.size(); i < state_.last.size(); ++i)
      result.push_back(state_.last[i].with_unit(unit_));
    return result;
  }
  // With no remembered descendant, an already loaded Root can enter its cursor
  // row. Empty/pending contents remain at the Root; rendering never navigates.
  const auto type = kind_ == BrowserKind::Logs        ? core::RecordType::Log
                    : kind_ == BrowserKind::Documents ? core::RecordType::Document
                                                      : core::RecordType::Todo;
  if (!context.path.empty() && !context.path.back().get_if<BrowsePosition>() &&
      !queries_.loading() && queries_.query_type() == type && !queries_.directory() && count()) {
    auto result = context.path;
    result.push_back(anchor(item(std::min(state_.list.cursor, count() - 1))));
    return result;
  }
  return {};
}

void ExplorerModel::location(const navigation::Location& path) {
  // Explicit destinations override remembered navigation state, but retain
  // ordinary presentation state. Exact Root may retain the exited Directory row.
  if (!state_.last.empty() && path.size() < state_.last.size()) {
    for (const auto& anchor : state_.last)
      if (const auto* p = anchor.get_if<BrowsePosition>();
          p && p->kind == BrowsePosition::Kind::Directory)
        state_.selected = p->id;
  }
  state_.list.highlighted = false;
  path_ = path;
  if (path.size() > root_.size()) {
    state_.last.clear();
    state_.last.reserve(path.size());
    for (const auto& anchor : path)
      state_.last.push_back(anchor.identity());
  }
  if (const auto* p = path.back().get_if<BrowsePosition>();
      p && p->kind != BrowsePosition::Kind::Directory) {
    state_.selected = p->id;
    state_.list.highlighted = true;
  } else if (path.size() > root_.size())
    state_.selected.reset();
  reconcile();
}

void ExplorerModel::reconcile() {
  if (queries_.loading() || !queries_.result() || !records()) return;
  if (state_.selected) {
    if (state_.list.cursor < count() && item(state_.list.cursor).id == *state_.selected) return;
    for (std::size_t i = 0; i < count(); ++i)
      if (item(i).id == *state_.selected) {
        state_.list.cursor = i;
        return;
      }
    state_.selected.reset();
    state_.list.highlighted = false;
  }
  state_.list.cursor = count() ? std::min(state_.list.cursor, count() - 1) : 0;
}

void ExplorerModel::reconcile_navigation() {
  reconcile();
  if (!manager_ || path_.empty() || queries_.loading() || !queries_.result()) return;
  bool missing_scope = false;
  if (const auto* error = std::get_if<application::ApplicationError>(&*queries_.result())) {
    missing_scope = error->reason == application::ErrorReason::NotFound;
    if (!missing_scope) return;
  }
  const auto* position = path_.back().get_if<BrowsePosition>();
  if (!position) return;
  bool found = false;
  if (!missing_scope && position->kind != BrowsePosition::Kind::Directory) {
    for (std::size_t i = 0; i < count(); ++i)
      if (item(i).id == position->id) found = true;
    if (found) return;
  } else if (!missing_scope)
    return;
  auto fallback = missing_scope ? root_ : scope();
  manager_->cross(subtree_.cross(
      std::move(fallback), {manager_->current_location(), manager_->current_location().size()},
      navigation::EntryBehavior::Exact,
      {navigation::HistoryEdit::Replace, navigation::ForwardPolicy::Preserve}));
  state_.last = manager_->current_location(); // Forget the proven-invalid preference too.
}

const application::RecordMetadataList* ExplorerModel::records() const {
  if (!queries_.result()) return nullptr;
  const auto* result =
      std::get_if<application::Annotated<application::RecordMetadataList>>(&*queries_.result());
  return result ? &result->value : nullptr;
}

std::size_t ExplorerModel::count() const {
  const auto* r = records();
  return r ? queries_.directories().size() + r->size() : 0;
}

BrowsePosition ExplorerModel::item(std::size_t index) const {
  if (index < queries_.directories().size())
    return {kind_, BrowsePosition::Kind::DirectoryEntry, queries_.directories()[index].id};
  const auto& record = (*records())[index - queries_.directories().size()];
  return {kind_, BrowsePosition::Kind::RecordEntry,
          std::visit([](const auto& value) { return value.id; }, record)};
}

navigation::Location ExplorerModel::scope() const {
  auto result = root_;
  for (std::size_t i = root_.size(); i < path_.size(); ++i)
    if (const auto* p = path_[i].get_if<BrowsePosition>();
        p && p->kind == BrowsePosition::Kind::Directory)
      result.assign(path_.begin(), path_.begin() + static_cast<std::ptrdiff_t>(i + 1));
  return result;
}

navigation::Anchor ExplorerModel::anchor(BrowsePosition position) const {
  return navigation::Anchor{position}.with_unit(unit_);
}

void ExplorerModel::choose(std::size_t index) {
  if (!manager_) {
    state_.list.cursor = index;
    state_.list.highlighted = true;
    state_.selected = item(index).id;
    return;
  }
  const auto previous = state_.list.cursor;
  state_.list.cursor = index;
  auto destination = scope();
  destination.push_back(anchor(item(index)));
  try {
    manager_->cross(subtree_.cross(
        std::move(destination), {manager_->current_location(), manager_->current_location().size()},
        navigation::EntryBehavior::Exact,
        {navigation::HistoryEdit::Replace, navigation::ForwardPolicy::Preserve}));
  } catch (...) {
    state_.list.cursor = previous;
    throw;
  }
}

bool ExplorerModel::activate(std::size_t index) {
  auto position = item(index);
  if (position.kind != BrowsePosition::Kind::DirectoryEntry || !manager_) return false;
  choose(index);
  position.kind = BrowsePosition::Kind::Directory;
  const auto& current = manager_->current_location();
  manager_->down(subtree_.child(position, {current, current.size()}));
  return true;
}

std::size_t ExplorerModel::directory_count() const {
  return queries_.directories().size();
}

} // namespace folio::tui
