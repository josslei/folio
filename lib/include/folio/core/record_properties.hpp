#pragma once

#include <folio/core/types.hpp>
#include <utility>
#include <vector>
#include <stdexcept>

namespace folio::core {

// Shared local behavior. Global ownership validity belongs to the whole-tree validator.
class RecordProperties {
public:
  struct Values {
    Id id;
    TimestampContext created;
    TimestampContext modified;
    std::string title;
    std::vector<Tag> tags;
    Privacy privacy;
    bool root_owned;
  };
  explicit RecordProperties(Values values) : values_(std::move(values)) {
    if (values_.privacy != Privacy::Normal && values_.privacy != Privacy::Protected &&
        values_.privacy != Privacy::Hidden)
      throw std::invalid_argument("Invalid Record privacy");
  }
  static RecordProperties create(std::string title, TimestampContext created, Privacy privacy) {
    return RecordProperties{
        {Id::generate(), created, created, std::move(title), {}, privacy, true}};
  }
  const Values& values() const noexcept { return values_; }
  void edit_title(std::string title, TimestampContext modified) {
    values_.title = std::move(title);
    touch(std::move(modified));
  }
  void set_tags(std::vector<Tag> tags, TimestampContext modified) {
    values_.tags = std::move(tags);
    touch(std::move(modified));
  }
  void touch(TimestampContext modified) { values_.modified = std::move(modified); }

private:
  Values values_;
};
} // namespace folio::core
