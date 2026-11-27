#pragma once

#include "folio/core/types.hpp"
#include "folio/core/record_properties.hpp"

#include <string>
#include <vector>

namespace folio::core {

class Log {
public:
  /// Complete owning domain value for persistence and transfer, not an editing
  /// permission or concurrency token. Restoring does not generate a new identity.
  struct Snapshot {
    RecordProperties::Values common;
    std::string content;
    DateContext log_date;
    Snapshot(Id id, TimestampContext created, TimestampContext modified, std::string title,
             std::string content, DateContext date, std::vector<Tag> tags, Privacy privacy,
             bool root_owned = true)
        : common{std::move(id),    std::move(created), std::move(modified),
                 std::move(title), std::move(tags),    privacy,
                 root_owned},
          content(std::move(content)), log_date(std::move(date)) {}
  };

  Log(std::string title, std::string content, TimestampContext created,
      DateContext local_creation_date, Privacy privacy = Privacy::Protected);

  [[nodiscard]] Snapshot snapshot() const;
  [[nodiscard]] static Log restore(const Snapshot& snapshot);

  [[nodiscard]] const Id& id() const noexcept;
  [[nodiscard]] const std::string& title() const noexcept;
  [[nodiscard]] const std::string& content() const noexcept;
  [[nodiscard]] const TimestampContext& created() const noexcept;
  [[nodiscard]] const TimestampContext& modified() const noexcept;
  [[nodiscard]] const DateContext& log_date() const noexcept;
  [[nodiscard]] const std::vector<Tag>& tags() const noexcept;
  [[nodiscard]] Privacy privacy() const noexcept;
  [[nodiscard]] bool root_owned() const noexcept;

  void edit(std::string title, std::string content, TimestampContext modified);
  void set_log_date(DateContext date, TimestampContext modified);
  void set_tags(std::vector<Tag> tags, TimestampContext modified);

private:
  explicit Log(const Snapshot& snapshot);

  RecordProperties common_;

  std::string content_;
  DateContext log_date_;
};

} // namespace folio::core
