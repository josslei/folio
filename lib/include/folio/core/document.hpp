#pragma once

#include "folio/core/types.hpp"
#include "folio/core/record_properties.hpp"

#include <optional>
#include <string>
#include <vector>

namespace folio::core {

class Document {
public:
  /// Complete owning domain value for persistence and transfer, not an editing
  /// permission or concurrency token. Restoring does not generate a new identity.
  struct Snapshot {
    RecordProperties::Values common;
    std::string content;
    std::optional<Id> directory_id;
    Snapshot(Id id, TimestampContext created, TimestampContext modified, std::string title,
             std::string content, std::vector<Tag> tags, std::optional<Id> directory,
             Privacy privacy, bool root_owned = true)
        : common{std::move(id),    std::move(created), std::move(modified),
                 std::move(title), std::move(tags),    privacy,
                 root_owned},
          content(std::move(content)), directory_id(std::move(directory)) {}
  };

  Document(std::string title, std::string content, TimestampContext created,
           Privacy privacy = Privacy::Normal);

  [[nodiscard]] Snapshot snapshot() const;
  [[nodiscard]] static Document restore(const Snapshot& snapshot);

  [[nodiscard]] const Id& id() const noexcept;
  [[nodiscard]] const std::string& title() const noexcept;
  [[nodiscard]] const std::string& content() const noexcept;
  [[nodiscard]] const TimestampContext& created() const noexcept;
  [[nodiscard]] const TimestampContext& modified() const noexcept;
  [[nodiscard]] const std::vector<Tag>& tags() const noexcept;
  [[nodiscard]] const std::optional<Id>& directory_id() const noexcept;
  [[nodiscard]] Privacy privacy() const noexcept;
  [[nodiscard]] bool root_owned() const noexcept;

  void edit(std::string title, std::string content, TimestampContext modified);
  void set_tags(std::vector<Tag> tags, TimestampContext modified);
  void set_directory_id(std::optional<Id> directory_id, TimestampContext modified);

private:
  explicit Document(const Snapshot& snapshot);

  RecordProperties common_;

  std::string content_;
  std::optional<Id> directory_id_;
};

} // namespace folio::core
