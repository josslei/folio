#pragma once
#include "operations/access_instructions.hpp"
#include "operations/write_instructions.hpp"
#include "operations/catalog_instructions.hpp"
#include "execution/request_coordinator.hpp"

namespace folio::application::internal {
// Test-only facades preserve low-level isolated orchestration/scheduler tests.
// Production Command authors have only checked IR execution.
template <class T> OperationResponse test_response(core::Result<T, ApplicationError> result) {
  return std::visit(
      [](auto&& value) -> OperationResponse { return std::forward<decltype(value)>(value); },
      std::move(result));
}
// Test-only request adapters exercise typed native handlers without production dispatch facades.
class TestAccessInstructions {
  core::storage::NormalRepository& repository_;
  core::storage::CatalogCoordinator& coordinator_;

public:
  TestAccessInstructions(core::storage::MetadataCatalog&,
                         core::storage::NormalRepository& repository,
                         core::storage::CatalogCoordinator& coordinator)
      : repository_(repository), coordinator_(coordinator) {}
  auto prepare(OperationRequest request) const {
    auto state = coordinator_.read_state();
    return [this, request = std::move(request), state = std::move(state)] {
      return std::visit(
          [&](const auto& value) -> OperationResponse {
            if constexpr (requires { access_record(value, repository_, state); })
              return test_response(access_record(value, repository_, state));
            else
              return ApplicationError{ErrorCategory::InvalidRequest,
                                      ErrorReason::NotImplemented,
                                      "Not an Access Operation",
                                      {ErrorAction::Dismiss}};
          },
          request);
    };
  }
  OperationResponse handle(const OperationRequest& request) const { return prepare(request)(); }
};
class TestMutationInstructions {
  core::storage::NormalRepository& repository_;
  core::storage::CatalogCoordinator& coordinator_;

public:
  EditLocks edit_locks;
  TestMutationInstructions(core::storage::MetadataCatalog&,
                           core::storage::NormalRepository& repository,
                           core::storage::CatalogCoordinator& coordinator)
      : repository_(repository), coordinator_(coordinator) {}
  void set_lock_observer(std::function<void(const core::Id&)> sink) {
    edit_locks.set_lock_observer(std::move(sink));
  }
  OperationResponse handle(const OperationRequest& request, const Session& session = {}) {
    if (auto* mutation = std::get_if<MutationRequest>(&request))
      return std::visit(
          [&](const auto& value) -> OperationResponse {
            if constexpr (requires {
                            persist_entry(value, mutation->mutation_id, session,
                                          std::optional<core::Id>{}, nullptr, nullptr, repository_,
                                          coordinator_, edit_locks);
                          })
              return persist_entry(value, mutation->mutation_id, session, {}, nullptr, nullptr,
                                   repository_, coordinator_, edit_locks);
            else
              throw std::logic_error("Move requires its Composite Command");
          },
          mutation->payload);
    if (auto* acquire = std::get_if<AcquireEditRequest>(&request))
      return test_response(edit_locks.acquire(acquire->id, session, coordinator_));
    if (auto* release = std::get_if<ReleaseEditRequest>(&request))
      return test_response(edit_locks.release(release->id, session));
    throw std::logic_error("Unexpected test mutation");
  }
  auto prepare(OperationRequest request, Session session) {
    return [this, request = std::move(request), session = std::move(session)] {
      return handle(request, session);
    };
  }
};
class TestRequestCoordinator : public RequestCoordinator {
public:
  using RequestCoordinator::admit;
  using RequestCoordinator::RequestCoordinator;
};
struct HandlerTestAccess {
  static InstructionPlanner& plan(InstructionContracts& contracts) { return contracts.plan; }
  static InstructionHandler& execute(InstructionContracts& contracts) { return contracts.execute; }
  static const InstructionHandler& execute(const InstructionContracts& contracts) {
    return contracts.execute;
  }
  static auto admit(RequestCoordinator& coordinator, RequestCoordinator::Action action) {
    return coordinator.admit(std::move(action));
  }
  static OperationResponse check(core::storage::CatalogMaintenance& owner,
                                 core::storage::CatalogCoordinator& coordinator,
                                 const DirectoryRef& scope) {
    return test_response(check_catalog(owner, coordinator, scope));
  }
  static OperationResponse refresh(core::storage::CatalogMaintenance& owner,
                                   core::storage::CatalogCoordinator& coordinator,
                                   const RefreshScope& scope) {
    return test_response(refresh_catalog(owner, coordinator, scope));
  }
};
} // namespace folio::application::internal
