#include "folio/core/todo.hpp"
#include "internal/validation.hpp"

#include <stdexcept>
#include <utility>

namespace folio::core {
namespace {

bool is_valid_status(TodoStatus status) {
  return status == TodoStatus::Pending || status == TodoStatus::Completed;
}

bool is_valid_priority(TodoPriority priority) {
  switch (priority) {
  case TodoPriority::None:
  case TodoPriority::Low:
  case TodoPriority::Medium:
  case TodoPriority::High:
    return true;
  }
  return false;
}

void validate_snapshot(const Todo::Snapshot& snapshot) {
  if (!detail::is_valid_privacy(snapshot.common.privacy)) {
    throw std::invalid_argument("Todo snapshot privacy is invalid");
  }
  if (!is_valid_status(snapshot.status)) {
    throw std::invalid_argument("Todo snapshot status is invalid");
  }
  if (!is_valid_priority(snapshot.priority)) {
    throw std::invalid_argument("Todo snapshot priority is invalid");
  }
  if (snapshot.due_date && std::holds_alternative<DateContext>(*snapshot.due_date) &&
      !std::get<DateContext>(*snapshot.due_date).date.ok()) {
    throw std::invalid_argument("Todo snapshot due date must be a valid calendar date");
  }
}

} // namespace

Todo::Todo(std::string title, std::string notes, TimestampContext created, Privacy privacy)
    : common_(RecordProperties::create(std::move(title), std::move(created), privacy)),
      notes_(std::move(notes)) {}

Todo::Todo(const Snapshot& snapshot)
    : common_(snapshot.common), notes_(snapshot.notes), status_(snapshot.status),
      priority_(snapshot.priority), due_date_(snapshot.due_date),
      directory_id_(snapshot.directory_id), checkboxes_(snapshot.checkboxes) {
  validate_snapshot(snapshot);
}

Todo::Snapshot Todo::snapshot() const {
  return Snapshot{common_.values().id,
                  common_.values().created,
                  common_.values().modified,
                  common_.values().title,
                  notes_,
                  status_,
                  priority_,
                  due_date_,
                  directory_id_,
                  common_.values().privacy,
                  checkboxes_,
                  tags(),
                  root_owned()};
}

Todo Todo::restore(const Snapshot& snapshot) {
  return Todo(snapshot);
}

const Id& Todo::id() const noexcept {
  return common_.values().id;
}
const std::string& Todo::title() const noexcept {
  return common_.values().title;
}
const std::string& Todo::notes() const noexcept {
  return notes_;
}
const TimestampContext& Todo::created() const noexcept {
  return common_.values().created;
}
const TimestampContext& Todo::modified() const noexcept {
  return common_.values().modified;
}
TodoStatus Todo::status() const noexcept {
  return status_;
}
TodoPriority Todo::priority() const noexcept {
  return priority_;
}
const std::optional<DueDate>& Todo::due_date() const noexcept {
  return due_date_;
}
const std::optional<Id>& Todo::directory_id() const noexcept {
  return directory_id_;
}
Privacy Todo::privacy() const noexcept {
  return common_.values().privacy;
}
const std::vector<Checkbox>& Todo::checkboxes() const noexcept {
  return checkboxes_;
}

void Todo::set_title(std::string title, TimestampContext modified) {
  common_.edit_title(std::move(title), modified);
}

void Todo::set_notes(std::string notes, TimestampContext modified) {
  notes_ = std::move(notes);
  common_.touch(std::move(modified));
}

void Todo::set_status(TodoStatus status, TimestampContext modified) {
  status_ = status;
  common_.touch(std::move(modified));
}

void Todo::set_priority(TodoPriority priority, TimestampContext modified) {
  priority_ = priority;
  common_.touch(std::move(modified));
}

void Todo::set_due_date(std::optional<DueDate> due_date, TimestampContext modified) {
  if (due_date && std::holds_alternative<DateContext>(*due_date) &&
      !std::get<DateContext>(*due_date).date.ok()) {
    throw std::invalid_argument("Todo due date must be a valid calendar date");
  }
  due_date_ = std::move(due_date);
  common_.touch(std::move(modified));
}

void Todo::set_directory_id(std::optional<Id> directory_id, TimestampContext modified) {
  directory_id_ = std::move(directory_id);
  common_.touch(std::move(modified));
}

void Todo::add_checkbox(std::string content, TimestampContext modified) {
  checkboxes_.push_back(Checkbox{std::move(content)});
  common_.touch(std::move(modified));
}

void Todo::set_checkbox_content(std::size_t index, std::string content, TimestampContext modified) {
  checkboxes_.at(index).content = std::move(content);
  common_.touch(std::move(modified));
}

void Todo::set_checkbox_completed(std::size_t index, bool completed, TimestampContext modified) {
  checkboxes_.at(index).completed = completed;
  common_.touch(std::move(modified));
}

void Todo::remove_checkbox(std::size_t index, TimestampContext modified) {
  if (index >= checkboxes_.size()) {
    throw std::out_of_range("Checkbox index is out of range");
  }
  checkboxes_.erase(checkboxes_.begin() + static_cast<std::ptrdiff_t>(index));
  common_.touch(std::move(modified));
}

bool Todo::root_owned() const noexcept {
  return common_.values().root_owned;
}
const std::vector<Tag>& Todo::tags() const noexcept {
  return common_.values().tags;
}
void Todo::set_tags(std::vector<Tag> tags, TimestampContext modified) {
  common_.set_tags(std::move(tags), std::move(modified));
}

} // namespace folio::core
