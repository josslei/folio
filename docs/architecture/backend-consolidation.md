# Backend architecture consolidation — D35

**Status:** implemented, behavior-preserving consolidation after the Record
Move/Save/Create Recovery review. [D35](decisions.md#d35--backend-architecture-consolidation)
resolves REC-REPOSITORY-01. D31–D34, the normative RC Catalog/model, public mutation
responses and IPC representations remain unchanged.

## Ownership and dependency boundaries

| Owner | Implemented responsibility |
| --- | --- |
| Composite Commands | Business inspection, scoped Reservations, ordering, required-success propagation and result composition |
| Typed trusted Instructions | Mandatory execution-time authorization, Revision/Ownership and placement checks, Snapshot construction, application errors/warnings and result adaptation |
| Backend-owned EditLocks | Synchronized weak Session editing authorization, conflict checks, cleanup and availability notifications across Processes |
| NormalRepository | Authoritative Normal Entry access, physical layout and locator safety, identity/compatibility/immutable fields, exact encoding/Revision correspondence, persistence adaptation, scans, receipts and continuation evidence |
| CatalogCoordinator | Coherent status/view capture, synchronized managed publication, consistency transitions, callbacks and explicit session finalization |
| CatalogMaintenance | Native Check/Refresh, isolated candidate construction, Index and Session Marker persistence and per-session Check history |
| Operation-specific Recovery support | Move context and Save/Create envelopes, association, validated continuation support, retirement and explicit closure |
| RecoverySystem | Journal provisioning, automatic discovery/dispatch integration, active claims, bounded progress and service restrictions |
| Shared Persistence / I/O | Generic persistence protocols / cross-platform OS and filesystem capabilities |

There is no AccessOrchestrator, MutationOrchestrator, replacement general dispatcher
component, Native Operation Layer or universal Repository interface. Production
`make_instruction_contracts(EditLocks&, NormalRepository&, CatalogCoordinator&)`
binds the existing checked interpreter directly to typed implementations. Broad
OperationRequest/OperationResponse adapters remain only in isolated test harnesses;
production public response composition stays at the Command boundary.

## Implementation units and APIs

- [access_instructions.hpp](../../server/include/operations/access_instructions.hpp):
  overloaded `access_record(request, repository, captured_state)` returns the actual
  typed Result for Query, Browse, List and Load. Capture is explicit and immutable;
  application query rules and warnings remain outside Repository.
- [write_instructions.hpp](../../server/include/operations/write_instructions.hpp):
  typed `persist_entry` overloads implement Record writes, Directory writes and TODO
  status changes. Shared compile-time Snapshot handling is private to the source;
  there is no request-variant native dispatcher or preparation closure.
- [move_instructions.hpp](../../server/include/operations/move_instructions.hpp):
  `validate_move`, `inspect_move` and `publish_move` borrow native Storage explicitly.
  They retain mandatory application revalidation; Repository receipts still enforce
  durability before removal and one consumption under Process protection.
- [edit_locks.hpp](../../server/include/operations/edit_locks.hpp):
  `acquire`, `release`, `authorize`, `prune` and observer installation. No threads,
  filesystem mutation, business dispatch or persistent responsibility ownership.
- [catalog_maintenance.hpp](../../server/include/storage/catalog_maintenance.hpp):
  `folio::core::storage::CatalogMaintenance` remains Coordinator-owned. Native
  maintenance returns typed Results with CoordinatorError; application maintenance
  handlers translate these into the established reasons, actions and diagnostics.
- [catalog_instructions.hpp](../../server/include/operations/catalog_instructions.hpp):
  typed `check_catalog` and `refresh_catalog` retain application adaptation.
- [mutation_errors.hpp](../../server/include/operations/mutation_errors.hpp):
  shared application translation of native failure cause and authoritative evidence,
  reused on ordinary and fatal paths.

Pure Entry/Index/business payload codecs and locator/metadata helpers retain their
existing independent organization. Repository receives no Session, Journal instance,
dispatch-key interpreter or Command dependency from this consolidation.

## Lifecycle and authorization

Serve constructs one EditLocks instance before installing instruction contracts and
admitting work. Bootstrap's bounded Recovery execution has a local registry with no
fabricated Session. Finish drains/closes runtime execution before releasing the
RequestCoordinator and EditLocks, then finalizes Recovery and eligible Catalog
state before releasing RepositoryOwnership.

The registry stores weak Session references. Accepted execution retains a strong
Session; disconnect alone cannot revoke its authorization. Acquire checks Catalog
readiness and membership without loading authoritative content. Same-owner acquire
is idempotent; conflicts reject. Editor Saves require the owning Session under the
existing checked Instruction Reservation. Immediate-operation policy is unchanged.

Cleanup callbacks capture registry state weakly. Final Session release prunes and
notifies while the registry is alive; late cleanup after registry destruction is
inert. Notifications run under the existing short registry mutex and only enqueue.
No cleanup closes a Journal Ticket, releases a durable responsibility or performs
Storage I/O. Observer installation/removal remains a drained-execution action.

Edit Locks authorize editing across Processes. Reservations protect execution
resources within a Process; neither mechanism replaces the other.

## Resulting execution paths

```text
Load/query → checked typed Instruction → captured Catalog state
           → reserved Repository load when required → typed result

Move Composite → inspect/revalidate under complete Reservation → conditional Open
               → publish destination → remove source → Catalog callback → close

Save/Create Composite → inspect/validate under Reservation → PersistMutation
  → mandatory typed checks and Snapshot construction → Repository native validation
  → WriteProtection / EntryWriteResponsibility envelope + association
  → Persistence publication → matching Catalog callback → retire envelope → close

Check/Refresh Instruction → CatalogMaintenance native algorithm
                         → CatalogCoordinator managed publication → typed adaptation

Automatic Recovery → existing exclusive Recovery Command
  → business payload validation → same Repository continuation capabilities
  → authoritative reconciliation → Catalog Refresh → explicit closure
```

Move's cumulative effect association and receipt/Reservation generation checks stay
in Process. RepositoryMutationError translation retains publication versus confirmed
durability and Applied/PartiallyApplied/Unknown distinctions. Journal evidence remains
separate; fatal propagation and the original exception context are unchanged.
Save/Create establishment, association and retirement-before-closure ordering are
unchanged. No new Recovery dispatch, retry, scheduling or restriction behavior is added.

## Verification and limits

Focused EditLocks tests cover missing authorization/Sessions, unavailable Catalog,
conflicts, idempotent acquisition, retained accepted work, explicit/final-release
notifications and inert cleanup after registry finalization. Typed access tests cover
unavailable capture adaptation. Existing mandatory-validation, mutation, Recovery,
Catalog and lifecycle tests are migrated rather than removed.

macOS Debug builds pass, with 785/785 normal tests and 10/10 serialized resource
checks. Static analysis covers 133 main units with final rechecks (129 clean;
eight tracked baseline diagnostics in four units) and five clean resource units.
All 32 task C++ files pass formatting; the six tracked whole-tree formatting
findings remain. Documentation/whitespace and role/dependency checks pass.
The [completion status](../development/status.md#d35-backend-architecture-consolidation)
records verification qualifications. Fault-injection and existing process
interruption tests do not establish hardware power-loss behavior or broader RC
satisfaction. Native Linux verification remains pending. Windows retains required
protection refusal where Journal/directory durability is unavailable.

Directory Recovery and lifecycle/maintenance consolidation are now implemented.
Next work is Backend-specific RC verification.
REC-TERM-01 and REC-MAINT-NAME-01 are now resolved by [lifecycle consolidation](recovery/lifecycle-maintenance.md). Frontend Recovery, Vault, universal artifact
resolution and new maintenance scheduling are not implemented by D35.

## File inventory

Task-local changes compared with the pre-D35 workspace snapshot; earlier uncommitted
Recovery/Persistence work is preserved. Moves appear as an addition and removal.

### Added

- `docs/architecture/backend-consolidation.md`
- `server/include/operations/access_instructions.hpp`
- `server/include/operations/catalog_instructions.hpp`
- `server/include/operations/edit_locks.hpp`
- `server/include/operations/move_instructions.hpp`
- `server/include/operations/mutation_errors.hpp`
- `server/include/operations/write_instructions.hpp`
- `server/include/storage/catalog_maintenance.hpp`
- `server/src/operations/access_instructions.cpp`
- `server/src/operations/catalog_instructions.cpp`
- `server/src/operations/edit_locks.cpp`
- `server/src/operations/move_instructions.cpp`
- `server/src/operations/mutation_errors.cpp`
- `server/src/operations/write_instructions.cpp`
- `server/src/storage/catalog_maintenance.cpp`
- `tests/application/edit_locks_test.cpp`
- `tests/application/mutation_instructions_test.cpp`

### Removed or relocated

- `server/include/operations/access_orchestrator.hpp`
- `server/include/operations/catalog_maintenance.hpp`
- `server/include/operations/mutation_orchestrator.hpp`
- `server/src/operations/access_orchestrator.cpp`
- `server/src/operations/catalog_maintenance.cpp`
- `server/src/operations/mutation_orchestrator.cpp`
- `tests/application/mutation_orchestrator_test.cpp`

### Modified

- `docs/README.md`
- `docs/architecture/command-system.md`
- `docs/architecture/decisions.md`
- `docs/architecture/overview.md`
- `docs/architecture/principles.md`
- `docs/architecture/recovery/backend.md`
- `docs/architecture/recovery/record-move.md`
- `docs/architecture/recovery/record-write.md`
- `docs/architecture/system.md`
- `docs/contracts/access.md`
- `docs/contracts/ipc.md`
- `docs/contracts/mutations.md`
- `docs/contracts/storage.md`
- `docs/development/plans/catalog-concurrency.md`
- `docs/development/plans/catalog-refresh.md`
- `docs/development/plans/domain-foundation-design.md`
- `docs/development/plans/recovery.md`
- `docs/development/reports/journal-io-investigation.md`
- `docs/development/reports/reliability-contract-inventory.md`
- `docs/development/roadmap.md`
- `docs/development/status.md`
- `server/AGENTS.md`
- `server/CMakeLists.txt`
- `server/include/operations/record_processes.hpp`
- `server/include/runtime/backend_states.hpp`
- `server/include/storage/catalog_coordinator.hpp`
- `server/src/operations/record_processes.cpp`
- `server/src/runtime/backend_states.cpp`
- `server/src/storage/catalog_coordinator.cpp`
- `tests/CMakeLists.txt`
- `tests/application/catalog_maintenance_test.cpp`
- `tests/application/command_ir_test.cpp`
- `tests/application/concurrent_execution_test.cpp`
- `tests/application/instruction_test_access.hpp`
- `tests/application/metadata_access_integration_test.cpp`
- `tests/application/metadata_access_test.cpp`
- `tests/application/move_recovery_test.cpp`
- `tests/application/record_write_recovery_test.cpp`
- `tests/resource_limits/ipc_resource_limits_test.cpp`
- `tests/storage/catalog_coordinator_test.cpp`
