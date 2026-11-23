#include "tui/logic/browser/browser_query_controller.hpp"

namespace folio::tui {
/// Main-thread callback; locking pins a live controller only during delivery.
class BrowserQueryController::QueryCompletion {
public:
  QueryCompletion(std::weak_ptr<BrowserQueryController> owner, std::size_t generation)
      : owner_(std::move(owner)), generation_(generation) {}

  void operator()(
      application::AccessResult<application::Annotated<application::BrowseResult>> result) const {
    auto owner = owner_.lock();
    if (!owner) return;
    owner->request_active_ = false;
    if (generation_ != owner->generation_) return;
    owner->directories_.clear();
    if (auto* value = std::get_if<application::Annotated<application::BrowseResult>>(&result)) {
      owner->directories_ = std::move(value->value.directories);
      owner->result_ = application::Annotated<application::RecordMetadataList>{
          std::move(value->value.records), std::move(value->annotation)};
    } else
      owner->result_ = std::get<application::ApplicationError>(std::move(result));
    owner->loading_ = false;
  }

private:
  std::weak_ptr<BrowserQueryController> owner_;
  std::size_t generation_;
};

void BrowserQueryController::select(core::RecordType type, std::optional<core::Id> directory) {
  ++generation_;
  loading_ = true;
  query_type_ = type;
  directory_ = directory;
  result_.reset();
  directories_.clear();
  reload_pending_ = true;
  submit_pending();
}
void BrowserQueryController::invalidate() {
  ++generation_;
  reload_pending_ = true;
  loading_ = true;
  submit_pending();
}
void BrowserQueryController::submit_pending() {
  if (!reload_pending_ || request_active_) return;
  const auto generation = generation_;
  application::DirectoryRef scope =
      directory_ ? application::DirectoryRef{*directory_} : application::DirectoryRef{query_type_};
  if (backend_.browse(scope, {}, QueryCompletion{shared_from_this(), generation})) {
    reload_pending_ = false;
    request_active_ = true;
  }
}
void BrowserQueryController::resume_pending() {
  submit_pending();
}
} // namespace folio::tui
