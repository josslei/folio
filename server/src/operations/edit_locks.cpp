#include "operations/edit_locks.hpp"
#include "operations/mutation_errors.hpp"
#include <map>
#include <mutex>
namespace folio::application::internal {
struct EditLocks::State {
  std::mutex mutex;
  std::map<std::string, std::weak_ptr<ConnectionSession>> owners;
  std::function<void(const core::Id&)> observer;
  void prune() {
    for (auto it = owners.begin(); it != owners.end();) {
      if (it->second.expired()) {
        auto id = core::Id::parse(it->first);
        it = owners.erase(it);
        if (id && observer) observer(*id);
      } else
        ++it;
    }
  }
  std::optional<ApplicationError> check(const core::Id& id, const Session& session, bool required) {
    const auto found = owners.find(id.to_string());
    if (found != owners.end()) {
      if (found->second.lock() != session)
        return mutation_error(ErrorReason::LockConflict,
                              "Entry is being edited by another Frontend",
                              ErrorCategory::TargetUnavailable);
      return std::nullopt;
    }
    if (required)
      return mutation_error(ErrorReason::EditLockRequired,
                            "This connection must acquire the Entry edit lock");
    return std::nullopt;
  }
};
EditLocks::EditLocks() : state_(std::make_shared<State>()) {}
EditLocks::~EditLocks() = default;
void EditLocks::set_lock_observer(std::function<void(const core::Id&)> sink) {
  std::lock_guard lock(state_->mutex);
  state_->observer = std::move(sink);
}
void EditLocks::prune() {
  std::lock_guard lock(state_->mutex);
  state_->prune();
}
std::optional<ApplicationError> EditLocks::authorize(const core::Id& id, const Session& session,
                                                     bool required) {
  std::lock_guard lock(state_->mutex);
  state_->prune();
  return state_->check(id, session, required);
}
core::Result<std::monostate, ApplicationError>
EditLocks::acquire(const core::Id& id, const Session& session,
                   core::storage::CatalogCoordinator& coordinator) {
  if (!session)
    return mutation_error(ErrorReason::EditLockRequired, "Editing requires a real session");
  std::lock_guard lock(state_->mutex);
  state_->prune();
  const auto captured = coordinator.read_state();
  if (captured.status != core::storage::CatalogStatus::Ready)
    return mutation_error(ErrorReason::MetadataUnavailable, "Editing requires a Ready Catalog",
                          ErrorCategory::ApplicationUnavailable);
  if (auto error = state_->check(id, session, false)) return *error;
  if (!captured.view.contains_entry(id))
    return mutation_error(ErrorReason::NotFound, "Entry not found",
                          ErrorCategory::TargetUnavailable);
  if (!session->released) {
    session->released = [weak = std::weak_ptr<State>(state_)] {
      if (auto state = weak.lock()) {
        std::lock_guard lock(state->mutex);
        state->prune();
      }
    };
  }
  const bool changed = !state_->owners.contains(id.to_string());
  state_->owners.insert_or_assign(id.to_string(), session);
  if (changed && state_->observer) state_->observer(id);
  return std::monostate{};
}
core::Result<std::monostate, ApplicationError> EditLocks::release(const core::Id& id,
                                                                  const Session& session) {
  if (!session)
    return mutation_error(ErrorReason::EditLockRequired, "Editing requires a real session");
  std::lock_guard lock(state_->mutex);
  state_->prune();
  if (auto error = state_->check(id, session, false)) return *error;
  if (state_->owners.erase(id.to_string()) && state_->observer) state_->observer(id);
  return std::monostate{};
}
} // namespace folio::application::internal
