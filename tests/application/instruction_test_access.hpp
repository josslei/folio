#pragma once
#include "operations/access_orchestrator.hpp"
#include "operations/mutation_orchestrator.hpp"
#include "operations/catalog_maintenance.hpp"
#include "execution/request_coordinator.hpp"

namespace folio::application::internal {
// Test-only facades preserve low-level isolated orchestration/scheduler tests.
// Production Command authors have only checked IR execution.
class TestAccessOrchestrator : public AccessOrchestrator {
public:
  using AccessOrchestrator::AccessOrchestrator;
  using AccessOrchestrator::handle;
  using AccessOrchestrator::prepare;
};
class TestMutationOrchestrator : public MutationOrchestrator {
public:
  using MutationOrchestrator::handle;
  using MutationOrchestrator::MutationOrchestrator;
  using MutationOrchestrator::prepare;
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
  static OperationResponse check(CatalogMaintenance& owner,
                                 core::storage::CatalogCoordinator& coordinator,
                                 const DirectoryRef& scope) {
    return owner.check(coordinator, scope);
  }
  static OperationResponse refresh(CatalogMaintenance& owner,
                                   core::storage::CatalogCoordinator& coordinator,
                                   const RefreshScope& scope) {
    return owner.refresh(coordinator, scope);
  }
};
} // namespace folio::application::internal
