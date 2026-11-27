#include "folio/core/log.hpp"
#include "internal/validation.hpp"

#include <stdexcept>
#include <utility>

namespace folio::core {

Log::Log(std::string title, std::string content, TimestampContext created,
         DateContext local_creation_date, Privacy privacy)
    : common_(RecordProperties::create(std::move(title), std::move(created), privacy)),
      content_(std::move(content)), log_date_(std::move(local_creation_date)) {
  if (!log_date_.date.ok()) {
    throw std::invalid_argument("Log date must be a valid calendar date");
  }
}

Log::Log(const Snapshot& snapshot)
    : common_(snapshot.common), content_(snapshot.content), log_date_(snapshot.log_date) {
  if (!log_date_.date.ok()) {
    throw std::invalid_argument("Log snapshot date must be a valid calendar date");
  }
  if (!detail::is_valid_privacy(common_.values().privacy)) {
    throw std::invalid_argument("Log snapshot privacy is invalid");
  }
}

Log::Snapshot Log::snapshot() const {
  return Snapshot{common_.values().id,
                  common_.values().created,
                  common_.values().modified,
                  common_.values().title,
                  content_,
                  log_date_,
                  common_.values().tags,
                  common_.values().privacy,
                  root_owned()};
}

Log Log::restore(const Snapshot& snapshot) {
  return Log(snapshot);
}

const Id& Log::id() const noexcept {
  return common_.values().id;
}
const std::string& Log::title() const noexcept {
  return common_.values().title;
}
const std::string& Log::content() const noexcept {
  return content_;
}
const TimestampContext& Log::created() const noexcept {
  return common_.values().created;
}
const TimestampContext& Log::modified() const noexcept {
  return common_.values().modified;
}
const DateContext& Log::log_date() const noexcept {
  return log_date_;
}
const std::vector<Tag>& Log::tags() const noexcept {
  return common_.values().tags;
}
Privacy Log::privacy() const noexcept {
  return common_.values().privacy;
}

void Log::edit(std::string title, std::string content, TimestampContext modified) {
  common_.edit_title(std::move(title), modified);
  content_ = std::move(content);
}

void Log::set_log_date(DateContext date, TimestampContext modified) {
  if (!date.date.ok()) {
    throw std::invalid_argument("Log date must be a valid calendar date");
  }
  log_date_ = std::move(date);
  common_.touch(std::move(modified));
}

void Log::set_tags(std::vector<Tag> tags, TimestampContext modified) {
  common_.set_tags(std::move(tags), modified);
}

bool Log::root_owned() const noexcept {
  return common_.values().root_owned;
}

} // namespace folio::core
