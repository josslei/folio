#include "tui/pages/record_pad/record_pad_page.hpp"
#include "frontend/connection/backend_connection_handle.hpp"
#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>
#include <algorithm>
namespace folio::tui {
namespace {
application::BackendConnectionHandle& require_backend(UiServices& services) {
  if (!services.backend) throw std::logic_error("RecordPad requires a Frontend connection");
  return *services.backend;
}
struct LoadErrorPresentation {
  std::string title;
  std::string message;
};
// Backend reasons describe failures; they do not authorize recovery actions.
LoadErrorPresentation format_load_error(const application::ApplicationError& error, bool previous) {
  using application::ErrorReason;
  LoadErrorPresentation result{previous ? "Couldn't update this view" : "Couldn't open Record", ""};
  switch (error.reason) {
  case ErrorReason::NotFound:
    result = {"Record unavailable", "This Record could not be found."};
    break;
  case ErrorReason::StaleLocation:
    result = {"Record location is out of date",
              "Folio could not load this Record using its recorded location."};
    break;
  case ErrorReason::InvalidData:
    result = {"Couldn't read Record", "The stored Record contains malformed data."};
    break;
  case ErrorReason::UnsupportedVersion:
    result = {"Couldn't read Record", "The stored Record uses an unsupported format version."};
    break;
  case ErrorReason::IdentityConflict:
  case ErrorReason::WrongRecordType:
    result = {"Couldn't read Record",
              "The stored Record's identity or type does not match the requested Record."};
    break;
  case ErrorReason::UnsafePath:
    result = {"Couldn't read Record", "The Record's stored location failed a safety check."};
    break;
  default:
    break;
  }
  if (!error.message.empty()) {
    if (!result.message.empty()) result.message += "\n\n";
    result.message += error.message;
  }
  if (previous)
    result.message += "\n\nPreviously loaded content remains visible and may be outdated.";
  return result;
}
} // namespace

template <> const navigation::Description& navigation::description<RecordPadPage>() {
  static const auto value = navigation::NavigableComponent::describe<RecordPadPage>();
  return value;
}
navigation::Location RecordPadPage::destination(application::RecordRef record, bool metadata) {
  const auto& description = navigation::description<RecordPadPage>();
  navigation::Location path{
      description.anchor,
      navigation::Anchor{Position{record, Position::Part::Content, {}}}.with_unit(
          description.unit)};
  if (metadata)
    path.push_back(navigation::Anchor{Position{record, Position::Part::Metadata, {}}}.with_unit(
        description.unit));
  return path;
}
navigation::Location RecordPadPage::destination(application::RecordRef record,
                                                RecordText::Cursor cursor) {
  auto path = destination(record);
  path.push_back(navigation::Anchor{Position{record, Position::Part::Text, cursor}}.with_unit(
      navigation::description<RecordPadPage>().unit));
  return path;
}

std::shared_ptr<navigation::INavigable>
RecordPadPage::construct(const navigation::ConstructionContext& context) {
  auto page =
      std::make_shared<RecordPadPage>(ConstructionKey{}, ui_services(context), context.unit);
  auto weak = std::weak_ptr<RecordPadPage>(page);
  page->content_ = std::make_shared<RecordPadContent>(
      page->view_, page->metadata_view_,
      [weak] {
        if (auto owner = weak.lock()) owner->open_metadata();
      },
      [weak] {
        if (auto owner = weak.lock(); owner && owner->manager_)
          owner->manager_->up(
              navigation::EntryBehavior::Resume,
              {navigation::HistoryEdit::Replace, navigation::ForwardPolicy::Preserve});
      },
      page->scheme_, page->unit(),
      [weak](RecordText::Cursor cursor) {
        if (auto owner = weak.lock()) owner->view_->locate(cursor);
      });
  page->Add(page->content_);
  page->restore();
  return page;
}
RecordPadPage::RecordPadPage(ConstructionKey, UiServices& services,
                             const navigation::UnitDeclaration* unit)
    : NavigableComponent(navigation::description<RecordPadPage>(), unit),
      preservation_(services.preservation), backend_(require_backend(services)),
      scheme_(services.scheme), view_(std::make_shared<RecordPadView>(content_state_)),
      metadata_view_(std::make_shared<RecordMetadata>(metadata_state_, scheme_)) {
  preservation_->prepare<PreservedState>(&this->unit());
}
RecordPadPage::~RecordPadPage() {
  preserve();
}
RecordPadPage::ReadingState& RecordPadPage::reading() {
  auto it = std::find_if(state_.records.begin(), state_.records.end(),
                         [this](const auto& state) { return state.record == *record_; });
  if (it == state_.records.end()) {
    state_.records.push_back({*record_, {}, {}});
    return state_.records.back();
  }
  return *it;
}
void RecordPadPage::preserve() noexcept {
  // Failed UI construction must not overwrite a Slot that has not been consumed.
  if (!preservation_ready_) return;
  if (record_) {
    // The entry is allocated on activation, never during destructor-time transfer.
    for (auto& entry : state_.records)
      if (entry.record == *record_) {
        entry.content = content_state_;
        entry.metadata = metadata_state_;
        break;
      }
  }
  preservation_->preserve(&unit(), std::move(state_));
  preservation_ready_ = false;
}
void RecordPadPage::restore() noexcept {
  if (auto value = preservation_->restore<PreservedState>(&unit())) {
    state_ = std::move(*value);
    restored_ = true;
  }
  preservation_ready_ = true;
}
bool RecordPadPage::represents(const navigation::Anchor& anchor,
                               const navigation::Context& context) const {
  return content_->navigation().represents(anchor, context) ||
         NavigableComponent::represents(anchor, context);
}
bool RecordPadPage::visitable(const navigation::Context& context) const {
  return context.depth > 1 && context.depth <= context.path.size() &&
         context.path[context.depth - 1].get_if<Position>() &&
         content_->navigation().visitable(context);
}
std::optional<navigation::Location>
RecordPadPage::resume(const navigation::Context& context) const {
  if (context.depth != 2 || !content_->navigation().visitable(context)) return {};
  const auto& target = content_->navigation().position(context).record;
  RecordText::Cursor cursor;
  if (record_ == target)
    cursor = content_state_;
  else {
    // Resolution precedes activation: another Record may still be selected, or
    // restore() may have consumed state before any Record has been selected.
    const auto saved = std::find_if(state_.records.begin(), state_.records.end(),
                                    [&](const auto& entry) { return entry.record == target; });
    if (saved != state_.records.end()) cursor = saved->content;
  }
  return content_->resume(context, cursor);
}

std::shared_ptr<navigation::INavigable>
RecordPadPage::resolve_child(const navigation::Anchor& child,
                             const navigation::Context& context) const {
  if (!child.get_if<Position>()) return {};
  // Keep construction/hosting on the one logical Page unit. Content owns all
  // virtual edge validation and declarations, as Explorers do for browsing positions.
  if (content_->accepts_child(child, context))
    return const_cast<RecordPadPage*>(this)->shared_from_this();
  throw std::logic_error("Invalid Record semantic path");
}
std::vector<navigation::Target> RecordPadPage::children(const navigation::Context& context) const {
  if (context.depth < 2) return {};
  return content_->navigation().children(context);
}
void RecordPadPage::open_metadata() {
  if (!manager_ || metadata_open()) return;
  auto actions = children({manager_->current_location(), 2});
  if (!actions.empty()) manager_->down(actions.front());
}
void RecordPadPage::navigation_changed(const navigation::Location& location) {
  if (location.size() < 2) throw std::logic_error("Record destination has no Record identity");
  const auto* position = location[1].get_if<Position>();
  if (!position) throw std::logic_error("Record destination has another position type");
  if (record_ != position->record) {
    if (record_) {
      reading().content = content_state_;
      reading().metadata = metadata_state_;
    }
    record_ = position->record;
    const auto& saved = reading();
    content_state_ = saved.content;
    metadata_state_ = saved.metadata;
    content_->dismiss_alert();
    select(*record_);
  }
  content_->location(location);
  // An explicit text address becomes live state even while Load is pending.
  // Opening Metadata before completion must not lose that reading intention.
  if (const auto* leaf = location.back().get_if<Position>(); leaf->part == Position::Part::Text)
    content_state_ = *leaf->cursor;
  refresh_view();
  process_completion();
}
void RecordPadPage::select(application::RecordRef record) {
  if (state_.source.record != record) {
    directory_id_.reset();
    directory_name_.reset();
    directory_pending_ = false;
    state_.source = {};
    state_.source.record = record;
    ++generation_;
    loading_ = pending_ = dirty_ = true;
    updated_ = false;
  } else if (restored_) {
    // Restored content remains readable, but must be revalidated after its instance was absent.
    ++generation_;
    state_.source.stale = state_.source.snapshot.has_value();
    state_.source.error.reset();
    loading_ = pending_ = dirty_ = true;
  }
  restored_ = false;
  submit_pending();
}
void RecordPadPage::invalidate(std::optional<core::Id> id) {
  if (!record_ || (id && record_->id != *id && directory_id_ != id)) return;
  ++generation_;
  state_.source.error.reset();
  state_.source.stale = state_.source.snapshot.has_value();
  loading_ = pending_ = dirty_ = true;
  submit_pending();
}
application::RecordLoadCallback RecordPadPage::completion(std::size_t generation) {
  return [weak = weak_from_this(), generation](application::RecordLoadResult result) {
    auto owner = weak.lock();
    if (!owner) return;
    owner->active_ = false;
    if (generation != owner->generation_) return;
    owner->loading_ = false;
    owner->dirty_ = true;
    auto& source = owner->state_.source;
    if (auto* error = std::get_if<application::ApplicationError>(&result)) {
      source.error = std::move(*error);
      return;
    }
    auto value = std::get<application::Annotated<application::RecordSnapshot>>(std::move(result));
    owner->updated_ = source.snapshot.has_value();
    source.snapshot = std::move(value.value);
    owner->directory_id_ = std::visit(
        [](const auto& snapshot) -> std::optional<core::Id> {
          if constexpr (requires { snapshot.directory_id; }) return snapshot.directory_id;
          return {};
        },
        *source.snapshot);
    owner->directory_name_.reset();
    owner->directory_pending_ = owner->directory_id_.has_value();
    source.warnings = std::move(value.annotation);
    source.error.reset();
    source.stale = false;
  };
}
void RecordPadPage::submit_pending() {
  if (active_ || !record_) return;
  if (!pending_ && directory_pending_ && backend_.connected()) {
    const auto kind = record_->type == core::RecordType::Document ? core::DirectoryKind::Document
                                                                  : core::DirectoryKind::Todo;
    const auto generation = generation_;
    if (backend_.list_directories(kind, [weak = weak_from_this(), generation](auto result) {
          auto owner = weak.lock();
          if (!owner) return;
          owner->active_ = false;
          if (generation != owner->generation_) return;
          if (auto* value = std::get_if<application::Annotated<application::DirectoryMetadataList>>(
                  &result)) {
            for (const auto& directory : value->value)
              if (owner->directory_id_ == directory.id) owner->directory_name_ = directory.name;
          }
          // An unavailable name remains an em dash; do not expose IDs or retry forever.
          owner->dirty_ = true;
        })) {
      directory_pending_ = false;
      active_ = true;
    }
    return;
  }
  if (!pending_) return;
  if (!backend_.connected()) {
    state_.source.error =
        application::ApplicationError{application::ErrorCategory::ConnectionFailure,
                                      application::ErrorReason::ConnectionLost,
                                      "The Backend connection is unavailable.",
                                      {}};
    loading_ = pending_ = false;
    dirty_ = true;
    return;
  }
  if (application::load_record(backend_, *record_, completion(generation_))) {
    pending_ = false;
    active_ = true;
  }
}
void RecordPadPage::process_completion() {
  submit_pending();
  if (!record_ || !dirty_) return;
  dirty_ = false;
  refresh_view();
  if (state_.source.error) {
    const auto presentation =
        format_load_error(*state_.source.error, state_.source.snapshot.has_value());
    content_->show_alert(presentation.title, presentation.message);
  } else {
    content_->dismiss_alert();
    if (updated_) {
      notice_ = "Record updated";
      notice_until_ = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    }
  }
  updated_ = false;
}
void RecordPadPage::refresh_view() {
  view_->show(state_.source.snapshot, loading_);
  const auto& presentation = view_->presentation();
  metadata_view_->show(state_.source.snapshot, directory_name_);
  content_->present(
      {presentation.kind, presentation.context, "VIEW", state_.source.snapshot.has_value()});
}
bool RecordPadPage::contextual_back() {
  if (content_->contextual_back()) return true;
  // TODO(ALERT-03): Define Record close/return lifecycle before adding Close or
  // Go Back controls. History return alone does not discard preserved state.
  return false;
}
bool RecordPadPage::OnEvent(ftxui::Event event) {
  return content_->OnEvent(event);
}
ftxui::Element RecordPadPage::OnRender() {
  return content_->Render();
}
std::vector<ColumnLayout::Column> RecordPadPage::status_columns() {
  return content_->status_columns(feedback());
}
ftxui::Element RecordPadPage::feedback() {
  if (state_.source.error)
    return ftxui::text(state_.source.snapshot ? "View may be outdated" : "Record unavailable") |
           ftxui::color(scheme_.error());
  if (loading_) return ftxui::text("Loading Record…");
  if (!state_.source.warnings.empty())
    return ftxui::text(state_.source.warnings.front().message) | ftxui::color(scheme_.warning());
  return ftxui::text(std::chrono::steady_clock::now() < notice_until_ ? notice_ : "");
}
} // namespace folio::tui
