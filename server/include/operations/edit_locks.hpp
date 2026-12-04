#pragma once
#include "ipc/connection_session.hpp"
#include "storage/catalog_coordinator.hpp"
#include <functional>
#include <memory>
namespace folio::application::internal {
/// Backend-owned editing authorization across Processes, distinct from Reservations.
/// Weak Session owners survive disconnect while accepted execution retains the Session.
/// Install observers with execution drained; sinks enqueue only and never perform I/O.
class EditLocks {
public:
  EditLocks();
  ~EditLocks();
  EditLocks(const EditLocks&) = delete;
  EditLocks& operator=(const EditLocks&) = delete;
  void set_lock_observer(std::function<void(const core::Id&)> sink);
  void prune();
  std::optional<ApplicationError> authorize(const core::Id&, const Session&, bool required);
  core::Result<std::monostate, ApplicationError> acquire(const core::Id&, const Session&,
                                                         core::storage::CatalogCoordinator&);
  core::Result<std::monostate, ApplicationError> release(const core::Id&, const Session&);

private:
  struct State;
  std::shared_ptr<State> state_;
};
} // namespace folio::application::internal
