#pragma once

#include "folio/core/types.hpp"
#include "folio/core/record_properties.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace folio::core {

enum class TodoStatus { Pending, Completed };
enum class TodoPriority { None, Low, Medium, High };

using DueDate = std::variant<DateContext, TimestampContext>;

struct Checkbox {
  std::string content; // UTF-8.
  bool completed = false;
};

class Todo {
public:
  /// Complete owning domain value for persistence and transfer, not an editing
  /// permission or concurrency token. Restoring does not generate a new identity.
  struct Snapshot {
    RecordProperties::Values common;
    std::string notes;
    TodoStatus status;
    TodoPriority priority;
    std::optional<DueDate> due_date;
    std::optional<Id> directory_id;
    std::vector<Checkbox> checkboxes;
    Snapshot(Id id, TimestampContext created, TimestampContext modified, std::string title,
             std::string notes, TodoStatus status, TodoPriority priority,
             std::optional<DueDate> due, std::optional<Id> directory, Privacy privacy,
             std::vector<Checkbox> checkboxes, std::vector<Tag> tags = {}, bool root_owned = true)
        : common{std::move(id),    std::move(created), std::move(modified),
                 std::move(title), std::move(tags),    privacy,
                 root_owned},
          notes(std::move(notes)), status(status), priority(priority), due_date(std::move(due)),
          directory_id(std::move(directory)), checkboxes(std::move(checkboxes)) {}
  };

  Todo(std::string title, std::string notes, TimestampContext created,
       Privacy privacy = Privacy::Normal);

  [[nodiscard]] Snapshot snapshot() const;
  [[nodiscard]] static Todo restore(const Snapshot& snapshot);

  [[nodiscard]] const Id& id() const noexcept;
  [[nodiscard]] const std::string& title() const noexcept;
  [[nodiscard]] const std::vector<Tag>& tags() const noexcept;
  [[nodiscard]] const std::string& notes() const noexcept;
  [[nodiscard]] const TimestampContext& created() const noexcept;
  [[nodiscard]] const TimestampContext& modified() const noexcept;
  [[nodiscard]] TodoStatus status() const noexcept;
  [[nodiscard]] TodoPriority priority() const noexcept;
  [[nodiscard]] const std::optional<DueDate>& due_date() const noexcept;
  [[nodiscard]] const std::optional<Id>& directory_id() const noexcept;
  [[nodiscard]] Privacy privacy() const noexcept;
  [[nodiscard]] bool root_owned() const noexcept;
  [[nodiscard]] const std::vector<Checkbox>& checkboxes() const noexcept;

  void set_title(std::string title, TimestampContext modified);
  void set_tags(std::vector<Tag> tags, TimestampContext modified);
  void set_notes(std::string notes, TimestampContext modified);
  void set_status(TodoStatus status, TimestampContext modified);
  void set_priority(TodoPriority priority, TimestampContext modified);
  void set_due_date(std::optional<DueDate> due_date, TimestampContext modified);
  void set_directory_id(std::optional<Id> directory_id, TimestampContext modified);

  void add_checkbox(std::string content, TimestampContext modified);
  void set_checkbox_content(std::size_t index, std::string content, TimestampContext modified);
  void set_checkbox_completed(std::size_t index, bool completed, TimestampContext modified);
  void remove_checkbox(std::size_t index, TimestampContext modified);

private:
  explicit Todo(const Snapshot& snapshot);

  RecordProperties common_;

  std::string notes_;
  TodoStatus status_ = TodoStatus::Pending;
  TodoPriority priority_ = TodoPriority::None;
  std::optional<DueDate> due_date_;
  std::optional<Id> directory_id_;
  std::vector<Checkbox> checkboxes_;
};

} // namespace folio::core
