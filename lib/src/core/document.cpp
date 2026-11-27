#include "folio/core/document.hpp"
#include "internal/validation.hpp"

#include <stdexcept>
#include <utility>

namespace folio::core {

Document::Document(std::string title, std::string content, TimestampContext created,
                   Privacy privacy)
    : common_(RecordProperties::create(std::move(title), std::move(created), privacy)),
      content_(std::move(content)) {}

Document::Document(const Snapshot& snapshot)
    : common_(snapshot.common), content_(snapshot.content), directory_id_(snapshot.directory_id) {
  if (!detail::is_valid_privacy(common_.values().privacy)) {
    throw std::invalid_argument("Document snapshot privacy is invalid");
  }
}

Document::Snapshot Document::snapshot() const {
  return Snapshot{common_.values().id,
                  common_.values().created,
                  common_.values().modified,
                  common_.values().title,
                  content_,
                  common_.values().tags,
                  directory_id_,
                  common_.values().privacy,
                  root_owned()};
}

Document Document::restore(const Snapshot& snapshot) {
  return Document(snapshot);
}

const Id& Document::id() const noexcept {
  return common_.values().id;
}
const std::string& Document::title() const noexcept {
  return common_.values().title;
}
const std::string& Document::content() const noexcept {
  return content_;
}
const TimestampContext& Document::created() const noexcept {
  return common_.values().created;
}
const TimestampContext& Document::modified() const noexcept {
  return common_.values().modified;
}
const std::vector<Tag>& Document::tags() const noexcept {
  return common_.values().tags;
}
const std::optional<Id>& Document::directory_id() const noexcept {
  return directory_id_;
}
Privacy Document::privacy() const noexcept {
  return common_.values().privacy;
}

void Document::edit(std::string title, std::string content, TimestampContext modified) {
  common_.edit_title(std::move(title), modified);
  content_ = std::move(content);
}

void Document::set_tags(std::vector<Tag> tags, TimestampContext modified) {
  common_.set_tags(std::move(tags), modified);
}

void Document::set_directory_id(std::optional<Id> directory_id, TimestampContext modified) {
  directory_id_ = std::move(directory_id);
  common_.touch(std::move(modified));
}

bool Document::root_owned() const noexcept {
  return common_.values().root_owned;
}

} // namespace folio::core
