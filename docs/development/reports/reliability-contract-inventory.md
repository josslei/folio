# Reliability Contract design inventory

**Temporary designer working document — 2026-11-28.** Fact gathering and analysis
for concrete Reliability Contract discussions; not a canonical specification,
accepted RC Catalog, implementation plan or acceptance audit. No permanent RC or
Obligation identifiers are assigned. Remove or consolidate after the resulting
decisions and outstanding obligations reach their canonical owners, following the
[report retention policy](../../engineering/coding.md#development-report-retention).

## A. System baseline and scope

### Authority and evidence

This inventory uses the current working tree at HEAD
`c300e83e5a0e09407d78cafe6995b7583fbb1022`, including the uncommitted accepted
Recovery checkpoint and localized Storage corrections. It does not assume those
edits are already in Git history. Existing edits were preserved.

The [Recovery System](../../architecture/recovery/README.md) and
[Reliability Contract Model](../../architecture/recovery/reliability-contracts.md)
are the modeling foundation: responsibilities, history, activation, Assumptions
and evidence are distinct. In particular, a responsibility may outlive its runtime
representation; an out-of-scope history is not evidence of fulfillment. Nothing
below assigns Assumptions formally or settles the open history/liveness model.

Normative and implementation status are independent throughout:

- **Established:** explicitly established guarantee or supported-use contract.
- **Future:** approved future requirement, without adding missing semantics.
- **Confirm:** inferred requirement requiring designer confirmation.
- **Open:** unspecified or ambiguous responsibility.
- **Excluded:** explicitly unsupported or excluded behavior.

Implementation status is stated separately as **Implemented**, **Partially
implemented**, **Not implemented**, or **Unverified/unclear**, qualified by scope.
“Implemented” means inspected mechanisms support the stated current behavior; it
does not assert universal satisfaction. Tests named below are existing evidence,
not new executions during this inventory. Source observations and analytical
questions do not become normative merely by appearing here.

Principal specification owners are [Command System](../../architecture/command-system.md),
[Storage](../../contracts/storage.md), [I/O](../../contracts/io.md),
[Mutations](../../contracts/mutations.md), [Access](../../contracts/access.md),
[IPC](../../contracts/ipc.md), [Backend lifecycle](../../contracts/backend-lifecycle.md),
the [domain specifications](../../domain/records.md),
[decision register](../../architecture/decisions.md), and linked Frontend contracts.
Plans distinguish approved direction from unresolved gates; implementation does
not supersede these specifications automatically.

### Implemented system and next usable milestone

DF is accepted and CAT-FACTORY-01 is closed. One executable dispatches independent
Frontend and Backend OS processes. Shared `lib/` defines values/protocols; private
Storage belongs to the Backend. Normal Log/Document/TODO and Directory persistence,
typed IPC, immutable Catalog views, maintenance, Revision checks and Edit Locks
exist. Event/Habit, Trash, durable drafts, Vault and Git Sync do not.

Production path inspected: `Bootstrap`/`Serve` assemble owned Storage and trusted
contracts → IPC admission → `command_submission()`/`make_command()` → immutable
typed IR → generic coroutine evaluator → runtime-checked instructions and
Reservations → Repository authoritative I/O → Coordinator publication/evidence →
correlated final response. Frontend workers hand results and retained invalidations
to the UI. The coroutine is an evaluator, not a separate business representation.

The nearest [roadmap milestone](../roadmap.md#provisional-product-milestones) is
**A — Usable Folio**: practical Normal Log/Document/TODO use, Record/Directory
management, Tags/search/filter/sort, source Editor, Save/Discard, safe contexts,
Delete/Trash/Restore and appropriate authoritative/draft Recovery. Milestone scope
is a provisional planning baseline; final acceptance criteria are not yet fixed.

| Prerequisite WP | Reliability dependency for A | Current state |
| --- | --- | --- |
| DF — Domain Foundation Refactor | Checked execution, Ownership, Revision and evidence foundations | Accepted |
| NR-Core — Normal Recovery Foundation | Guarantees for exposed authoritative operations, partial application and reconciliation | Conceptual design; implementation and final scope not started/finalized |
| NR-Lifecycle — Normal Lifecycle Operations | Delete/Trash/Restore, retention, conflicts and Directory lifecycle | Planned; detailed semantics open |
| NA — Basic Normal Application | Editor/buffers, Save/Discard/close, lock/outcome presentation, maintenance and reconnection | Planned extensions to implemented browsing/read-only Viewer |
| NR-Draft — Draft and Editing Recovery | Durable unsubmitted edits and pending-operation reconciliation | Planned; not implemented; co-design with NA |

This is a capability dependency, not a total implementation order. Root-owned
workflows may suffice for A; full Owned Creation, extraction/cascade and advanced
Semantic Editing belong to later gates. Every exposed operation still needs its
actual safety guarantees. Vault/Git constraints are considered only where they
constrain today's choices. No distant RC Catalog, recovery mechanism, journal
format, fault taxonomy or runtime framework is selected.

## B. Existing responsibility inventory

### Domain identity, Ownership and passive interpretation

**Normative status: Established; extended operations Future. Implementation:
Implemented foundation, Partially implemented broader domain.**

- **Authority and identity.** Backend domain/persistence boundaries must preserve
  UUID identity independently of path, title or Directory membership. An existing
  Record's authoritative file establishes physical existence; owning declarations
  establish non-root Ownership. Root ownership is explicit in the Record's file.
  Catalog presence or a declaration alone does not establish physical existence.
  These responsibilities apply when interpreting/loading/persisting Records;
  they are invariants rather than a specified one-time discharge event. Normal
  Records and Directories share a UUID namespace. Cross-domain enforcement is
  future work, not verified by current Normal uniqueness checks.
- **Valid Ownership projection.** Shared Core validation and Catalog candidate
  validation reject missing/conflicting claims, duplicate declarations, invalid
  Composition, self-ownership and cycles. Candidate rejection preserves published
  state; invalid Records cannot be silently promoted to Root or omitted as repair.
  Full Refresh discovering authoritative invalidity has a separate consistency
  consequence, described below. Unresolved Composition cells are not permissions.
- **Passive content.** Parser, Load, rendering, reconstruction and synchronization
  must not execute pending declarations. Managed Save resolves current/candidate
  meaning against authoritative facts. DF rejects unsupported pending creation,
  relationship removal/retargeting and invalid ownership without writes; it does
  not implement the future coordinated creation/Owner update. A missing established
  Child is not authorization to recreate it. Draft preview must not create a Child
  (Future; Editor not implemented).

**Specification:** [Records](../../domain/records.md#entry-and-record),
[Ownership](../../domain/ownership.md#ownership-authority),
[declaration resolution](../../domain/content.md#drafts-save-and-declaration-resolution),
D19 and [DF Save policy](../plans/domain-foundation-design.md#8-resolution-invalid-structures-and-df-save-policy).
**Source:** [ownership.cpp](../../../lib/src/core/ownership.cpp),
`validate_ownership()` and `resolve_ownership()`;
[semantic_parser.cpp](../../../lib/src/content/semantic_parser.cpp);
[record_processes.cpp](../../../server/src/operations/record_processes.cpp),
`validate_declarations_resolved()` (line 822), `validate_owner_resolved()` (874),
`validate_persist()` (911); [metadata_catalog.cpp](../../../server/src/storage/metadata_catalog.cpp),
bulk candidate validation. **Evidence:** `OwnershipTest` and `SemanticParserTest`
in [Core tests](../../../tests/core/ownership_test.cpp) and
[parser tests](../../../tests/core/semantic_parser_test.cpp);
`ProtectedSaveResolvesEstablishedConflictMissingAndAmbiguousStates`,
`DirectCreateCannotBypassUnsupportedOwnershipResolution` in
[mutation tests](../../../tests/application/mutation_instructions_test.cpp).

### Checked Command execution and retained effects

**Normative status: Established. Implementation: Implemented for current instructions.**

- **Mandatory instruction constraints.** Runtime-owned contracts derive resources,
  replan immediately before execution and require actual Reservation coverage and
  appropriate context. `PersistMutation` independently validates its actual
  candidate, Revision, Ownership and authoritative owner under protection; early
  Composite validation is not reusable authorization. Responsibility applies at
  each instruction attempt, before authoritative work; rejection must not perform
  that work. Backend-private handlers/contracts are structurally restricted.
  Trusted C++ expressions have explicit typed inputs/outputs and no supplied
  authoritative services; capturing lambdas are allowed. This is accidental-misuse
  protection, not a sandbox against malicious native code.
- **Composition and values.** Composite invocation remains in the accepted Process
  and context, with isolated invocation values. Immutable IR can be reused by
  independent Processes. Builder program/type/scope checks and runtime initialized
  slot checks support this architecture. They are mechanisms, not promises that
  arbitrary native C++ computation terminates or has no side effects.
- **Business result versus effects.** Runtime retains authoritative effects even
  if later business logic fails or handles an ordinary error. Fatal execution
  failures bypass ordinary IR recovery and latch failure; known persistence facts
  must survive propagation. Effect/step/depth/resource budgets reject excessive
  execution; an already performed write is not rolled back when a later budget or
  instruction fails. Generic future multi-effect public result semantics remain
  Open, despite internal `ProcessCompletion`/effect storage.

**Specification:** [instruction contracts](../../architecture/command-system.md#processes-and-instruction-contracts),
[failure boundaries](../../architecture/command-system.md#results-and-failure-boundaries),
[checked persistence](../../contracts/mutations.md#checked-persistence-preconditions).
**Source:** [command_ir.hpp](../../../server/include/execution/command_ir.hpp),
`CommandBuilder`, `ValueStore`, `RuntimeValue`;
[process.hpp](../../../server/include/execution/process.hpp),
`ProcessEnvironment::execute_command()` (268), `execute_free_command()` (314) and
generic interpreter; `plan_command()`, `dispatch_instruction()` and
`validate_persist()` in `record_processes.cpp`. **Evidence:**
[CommandIrTest](../../../tests/application/command_ir_test.cpp), especially
`CheckedExecutionRejectsMissingOrInsufficientReservationCoverage`,
`RejectsForeignReferencesInEveryPreviouslyUncheckedOverload`,
`RejectsEscapedBranchAndSiblingValues`,
`RuntimeRejectsUninitializedAndIncorrectSlotTypes`,
`OneImmutableProgramSupportsRepeatedAndConcurrentProcesses`,
`InstructionEffectsRemainVisibleWhenBusinessResultFails`;
direct persistence and changed-candidate tests in mutation tests (lines 1050–1275).
These tests cover selected malformed compositions, not all possible IR histories.
The type-erased store and coroutine frames are architectural mechanisms, not
additional guarantees. Current fixed budgets (including 256 steps and 512 value
slots) are implementation resource policies, not permanent business semantics.
No independently verified stronger product guarantee is claimed from these details.

### Reservations, concurrency and admission bounds

**Normative status: Established; general priority/parallel writers Future/Open.
Implementation: Implemented current resource policy.**

- RequestCoordinator owes all-or-none grants, at most one pending or active request
  per Process, no held resources while waiting for a multi-resource grant, and
  scoped release on applicable completion/failure paths. Authoritative Loads cover
  locator resolution through reading; writes cover persistence, publication and
  failure handling. Grant is not a transaction or a promise of eventual completion.
- Unrelated eligible work can pass a resource waiter; later conflicting work must
  not indefinitely overtake an earlier waiter. This is conflict ordering, not
  bounded latency or comprehensive lane fairness. Maintenance excludes writers;
  pending Refresh defers new mutations, while pending Check does not. Immutable
  queries can proceed. A temporary WriterPermit serializes production writers.
- Admission, suspended work, continuations and execution resources are bounded.
  A rejected admission creates no accepted execution responsibility. Accepted
  queue waiting is not subject to a short operation-completion timeout. Control
  remains responsive when Access workers are occupied; it does not perform I/O.

**Specification:** [Reservations](../../architecture/command-system.md#reservations-and-scheduling),
[IPC execution bounds](../../contracts/ipc.md#execution-safety-and-bounds),
[maintenance dispatch](../plans/catalog-refresh.md#queue-state-wakeups-and-dispatch-precedence).
**Source:** [resource.hpp](../../../server/include/execution/resource.hpp),
`resource_conflict()`/`covers()`;
[request_coordinator.cpp](../../../server/src/execution/request_coordinator.cpp),
`admit_work()`, `eligible()` (233), `reserve()`, `release()`, `execute()` and
`coordinate()`; Process scope lifetime in `process.hpp`.
**Evidence:** [ProcessRuntimeTest](../../../tests/application/process_runtime_test.cpp),
`MultiResourceWaitHoldsNothingAndLaterConflictsDoNotOvertake`,
`WaitingProcessDoesNotOccupyWorkerAndDrainsAfterAdmissionCloses`,
`FatalFailureUnwindsAcceptedResourceWaiter`;
[concurrency tests](../../../tests/application/concurrent_execution_test.cpp),
`LoadMoveLoadUsesFreshLocatorWithoutDiscoveryOrBusy`,
`AcquireAndReleaseEditStayResponsiveWhileAccessWorkersAreFull`;
[resource tests](../../../tests/resource_limits).
CONS-03 retains general priority/fairness design; current ordering is not its full
implementation. DF-AUD-008 scheduler scanning is a performance observation only.

### Revision, editing policy and update semantics

**Normative status: Established; advanced reconciliation Future/Open.
Implementation: Implemented Backend foundation, Frontend editing Not implemented.**

- Full Save and Directory Rename require the caller's exact-content Revision
  checked under final protection; stale/missing tokens reject NotApplied with
  RevisionConflict. No retry against a freshly read base is allowed. Move and
  immediate TODO status use current-state semantics unless optional strict Revision
  is supplied. Revision is state equality, not chronological identity or execution
  proof; identical bytes after intervening changes may have the same token.
- Update applies complete editable fields while preserving identity, creation,
  Privacy and membership; Move alone changes membership/location and modification
  context. Immediate status changes retain unrelated fields. Caller timestamps
  are preserved without monotonicity enforcement. Same-location Move is a no-op
  and does not apply a new modified value.
- Edit acquisition establishes session-owned editing rights, not content freshness,
  file existence validation or a Reservation. Acquire then Load is the safe Editor
  workflow; failed Load does not automatically release the lock. Editor Save checks
  the real session's lock; non-editor Commands do not universally need it and may
  invalidate the editing base. Accepted work retains the Session after disconnect,
  excluding competing Editors until the last applicable reference is released.
  Cleanup is reference-lifetime based, not a lease or crash-persistent lock.

**Specification:** [editing ownership](../../contracts/mutations.md#edit-lock-ownership--implemented),
[field semantics](../../contracts/mutations.md#normal-execution-and-field-semantics--implemented),
D08/D21. **Source:** [revision.cpp](../../../lib/src/application/revision.cpp),
length-framed BLAKE2b-256; [write_instructions.cpp](../../../server/src/operations/write_instructions.cpp),
`check_lock()`, `acquire_edit()`, `cleanup_locks()`, `mutate()`;
`save_program()`/`move_program()` and trusted persistence validation in
`record_processes.cpp`. **Evidence:** `RevisionTest.ExactBytesTypeAndFramingDefineStateNotChronology`;
`IpcDisconnectPreservesQueuedOwnerUpdateAndExcludesCompetingEditor` in mutation tests;
`PublicMoveAndTodoStatusHonorOptionalExpectedRevision` in
[integration tests](../../../tests/application/metadata_access_integration_test.cpp).
Offline/restarted Draft permissions and merge behavior are not supplied by these
mechanisms (MUT-06/07/10).

### Authoritative persistence, atomic I/O and mutation outcomes

**Normative status: Established within documented synchronization/platform limits;
compound recovery Future/Open. Implementation: Implemented current operations;
interruption reconciliation Not implemented.**

- Repository owns authoritative I/O, validates known locators/identity/layout and
  does not silently discover a replacement for a stale supplied locator. Managed
  operations use current Catalog locators and matching callbacks; standalone
  omitted-locator discovery is a different explicit interface. No ordinary request
  silently scans, repairs or replays. Creation must not overwrite an occupied
  destination; UUID checks and the temporary single writer support managed creation.
- Atomic create requires absence; replacement requires an existing regular target.
  Staging and publication prevent an incomplete staged payload becoming the target
  through the supported algorithm. Publication followed by failure is not rollback.
  File/parent synchronization establishes the implemented durability boundary,
  not universal device power-loss survival. Pending temporary names cause
  RecoveryRequired rather than automatic deletion or adoption. This safety stop
  does not provide a resolution workflow.
- Mutation result responsibility starts at execution and response construction:
  retain original cause separately from NotApplied/Applied/PartiallyApplied/Unknown
  and per-step observations. NotApplied means requested change was not published,
  not absence of temporary artifacts. Applied requires the operation's specified
  durability steps; success also requires necessary Application synchronization.
  Published alone cannot establish durability. Missing confirmation is a separate
  Frontend observation, never fabricated NotApplied.
- Move creates/synchronizes destination before removing source. A failed removal
  can leave two versions/duplicate UUIDs; durable destination plus unremoved source
  is PartiallyApplied. Source removal without confirmed sync remains Unknown.
  Both durable with failed Catalog publication is Applied failure. No automatic
  rollback or choice of surviving version is specified. Windows does not establish
  equivalent source-removal durability and cannot claim ordinary fully durable
  location-changing success on that basis. Ancestor-bootstrap durability remains
  MUT-01 work. Empty folders do not count as applied Entry creation.

**Specification:** [I/O](../../contracts/io.md#atomic-and-durability-contracts),
[mutation mappings](../../contracts/mutations.md#failure-mappings-and-evidence--implemented),
[Storage durability](../../contracts/storage.md#durability-scope).
**Source:** [filesystem.cpp](../../../lib/src/io/filesystem.cpp),
`internal::write_file_atomic()`, `check_pending_temporary()` (76),
`create_file_atomic()`/`replace_file_atomic()`;
[normal_repository.cpp](../../../server/src/storage/normal_repository.cpp),
`run_mutation()` (656), `notify_persisted()`, `create_entry()`, `update_record()`,
`move_entry()` (913); `repository_mutation_failure()` in mutation orchestration.
**Evidence:** [Repository tests](../../../tests/storage/normal_repository_test.cpp),
`OldIdCannotOverwriteDifferentEntryAtSamePath`,
`FailedAtomicUpdatePreservesExistingBytesAndSnapshot`;
[callback fault tests](../../../tests/storage/normal_repository_callbacks_test.cpp),
`PartialMovesPreserveErrorAndInvalidateCatalog`,
`RemovedSourceSyncFailureCanBeReconciledExplicitly`,
`MoveDestinationPublicationFailureKeepsSourceAndIsClassified`;
mutation tests `MoveFailureRetainsDurableDestinationAndUnremovedSource`,
`DurableWriteWithCleanupFailureIsAppliedAndKeepsMarker`.
Injected syscall failures are not a power-cut experiment.

### Catalog, Index, maintenance and session evidence

**Normative status: Established. Implementation: Implemented Normal behavior.**

- Metadata Browse/query returns owned logical metadata from a captured view,
  without body reads, physical locators or implicit verification. Invalid query
  combinations/ranges reject rather than invent partial semantics. Current complete
  responses have no pagination: resource-limit rejection is explicit, not silently
  truncated data. This responsibility applies to each Access result, not perpetual
  freshness of the displayed list. typed access Instructions validate requests and
  projects view data; [Access tests](../../../tests/application/metadata_access_test.cpp)
  exercise query errors and targeted loads under the [Access contract](../../contracts/access.md).
- MetadataCatalog owns isolated in-memory candidate construction/manipulation and
  intrinsic validation. Maintenance owns Index loading/reconstruction/Check/Refresh;
  Coordinator owns synchronized publication, readiness and lifecycle; Repository
  owns authoritative access. Invalid candidates/exceptions preserve prior contents
  and retained immutable views. Views remain valid snapshots independently of
  later publication; they do not certify current authoritative locators or freshness.
- `unpersisted` describes the Index projection, not unsaved user content.
  Persistence callback failures and classified authoritative divergence can mark
  Inconsistent, blocking new ordinary writes and Index saving while metadata reads
  retain warnings. Pure in-memory candidate rejection is not itself authoritative
  divergence. Full Refresh forwards authoritative failures; classified malformed
  metadata/Ownership can mark an active Ready session Inconsistent without adopting
  the rejected candidate. An unclassified inspection failure alone does not prove
  divergence. Full success may restore Ready; scoped success cannot clear global
  Inconsistent status.
- Scoped Refresh may infer absence only in the scanned scope, retains unscanned
  members and rejects cross-scope ambiguity with FullRefreshRequired. Full Refresh
  can fail on duplicates/invalid Ownership; it reconstructs projections, not
  arbitrary authoritative mutations. Neither Refresh saves Index nor certifies
  the execution of an earlier uncertain mutation.
- Check's count heuristic distinguishes anomaly/no detected anomaly/unable to
  complete. It neither modifies Catalog nor starts Refresh. Session-local calls
  reuse historical success/failure for the scope; mutation/Refresh do not reset
  that result. No detected anomaly is not a consistency certificate. Automatic
  navigation invocation and explicit force-recheck UI remain unimplemented/open.
- Startup with a previous durable Marker bypasses even a valid Index and rebuilds
  from authoritative files. Otherwise valid Index loads without verification;
  missing/corrupt/unsupported/over-limit Index permits fallback, other path/I/O
  failures propagate. No Ready/adoption before Marker establishment. Finalization
  saves/syncs eligible Index before Marker removal; Inconsistent/save failure
  cannot certify clean exit. Failed removal sync disables managed work and allows
  explicit retry or Marker reestablishment via successful Refresh. No destructor
  persistence. A Marker is incomplete-session evidence, not a mutation receipt or
  proof that authoritative repair is possible.

**Specification:** [Storage](../../contracts/storage.md#session-lifecycle--implemented-internal-support),
[Catalog views](../../contracts/storage.md#catalog-read-views),
[Ownership maintenance](../../contracts/storage.md#ownership-projection-and-maintenance-boundary),
[Refresh plan](../plans/catalog-refresh.md), D11/D12/D16/D18.
**Source:** [catalog_maintenance.cpp](../../../server/src/storage/catalog_maintenance.cpp),
`prepare_initialization()` (178), `refresh_full()` (287), `reconstruct_full()` (303),
`check()`, `perform_check()`, `refresh()`;
[catalog_coordinator.cpp](../../../server/src/storage/catalog_coordinator.cpp),
`initialize()`, `publish_full_refresh()`, `read_state()`, `finish_session()` (143),
`authoritative_divergence()` (189); `MetadataCatalog::replace_metadata()`.
**Evidence:** [maintenance tests](../../../tests/application/catalog_maintenance_test.cpp),
`ExternalOwnershipIsProjectedPassivelyAndInvalidRefreshBlocksWrites`,
`ImmediateRootPreservesUnscannedMembersAndRetainedViews`,
`StructuralDiagnosticsSurviveReconstructionRefreshAndWire`;
[Coordinator tests](../../../tests/storage/catalog_coordinator_test.cpp),
`PreviousMarkerOverridesValidStaleIndexAndIsNotReplaced`,
`FailedRefreshRetainsViewAndUnpersistedFlagButBlocksWrites`,
`MissingCleanCacheCannotCertifyCleanShutdown`,
`MarkerRemovalSyncFailurePreservesOriginalErrorAndSupportsRetry`.

### IPC, acceptance, confirmation and invalidations

**Normative status: Established current protocol; crash responsibility Open;
automatic replay/exactly-once Excluded. Implementation: Implemented transport,
Partially implemented UI integration.**

- Backend validates complete bounded protocol messages and rejects unsupported or
  malformed requests before acceptance. One connection has sequential exchanges;
  Accepted acknowledges in-memory responsibility, not completion/durability.
  After acceptance, disconnect loses delivery but does not cancel work. Actual
  acceptance, sending its response and Frontend receipt are distinct events; no
  durable queuing or across-crash execution promise follows.
  Current documented limits include a 64 MiB message body (version/kind included),
  100,000-element collections and independent default 256-event retained queues.
  These are bounded-resource policies, not delivery/completion guarantees.
- Frontend distinguishes NotSent, MayHaveBeenSent, Rejected and Accepted-without-
  final-response; confirmed Unknown remains a Backend result. It validates final
  type and echoed MutationId and invalidates malformed exchanges. Valid Application
  errors leave the connection usable. MutationId correlates one intention; neither
  ID nor equal current content establishes execution, deduplication or replay safety.
  No persistent receipt, restart lookup or cancellation semantics are implemented
  (MUT-03/04/05/11, IPC-07).
  An oversized Mutation final result closes the exchange rather than replacing
  known execution with an uncorrelated error or a fabricated NotApplied result;
  output encoding limits do not imply that no write occurred.
- Session pairing establishes Request/Push coverage before execution/view capture.
  Independent Push worker ACKs valid reception without waiting for UI or Request
  completion. ACK does not prove UI processing or persistence. Ordered bounded
  invalidations contain safe IDs/scopes/flags, not bodies or another request's
  failure. Overflow, missing/invalid ACK or terminal stream failure ends the logical
  session; accepted work still retains identity. No durable event replay/resend.
- Completion must be applied before consuming retained request-time invalidations;
  otherwise an old immutable result could overwrite freshness knowledge. Browser
  and read-only Viewer follow that handoff; Editor remains future integration.
  Report attempts sanitized fatal delivery within a bounded receipt window; an
  unreachable recipient cannot hold it indefinitely. This does not bound operation
  draining, assure delivery to dead clients or report finalization errors occurring
  later in Finish.

**Specification:** [IPC](../../contracts/ipc.md),
[result/evidence semantics](../../contracts/mutations.md#results-and-evidence),
[Push handoff](../../contracts/ipc.md#delivery-bounds-and-handoff).
**Source:** [ipc_server.cpp](../../../server/src/ipc/ipc_server.cpp), admission,
pairing, delivery and notification queues;
[backend_connection_handle.cpp](../../../app/src/frontend/connection/backend_connection_handle.cpp),
`invoke_operation()` (75), `mutate()` (138);
[connection_session.cpp](../../../app/src/frontend/connection/connection_session.cpp),
`submit()`/`process_completion()`/`take_pending_work()` (209);
[message_transport.cpp](../../../lib/src/ipc/message_transport.cpp).
**Evidence:** [message tests](../../../tests/application/message_transport_test.cpp),
`PublicReadRejectsInvalidAdmissionOrFinalConfirmation`;
[mutation result tests](../../../tests/application/mutation_contract_test.cpp),
`ConfirmedUnknownDiffersFromMissingResponseForTheSameIntention`;
[integration tests](../../../tests/application/metadata_access_integration_test.cpp)
and [Backend tests](../../../tests/application/backend_test.cpp);
`BackendStates.ReportDeliversFatalAvailabilityBeforeFinishClosesSessions`.
Resource bounds have separate opt-in tests; receipt is not end-to-end user awareness.

### Backend ownership, lifecycle and fatal containment

**Normative status: Established within ordinary execution; arbitrary-hang completion
Excluded. Implementation: Implemented, native platform evidence limited.**

- Backend acquires cooperative OS ownership before Catalog lifecycle access, retains
  it through drain/finalization, then releases it. Partial acquisition cleans up;
  stale lock files are not live ownership. Endpoint setup/cleanup occurs under
  ownership, and process launch is not Ready. Local-user access controls protect
  IPC; ownership is not a hostile-writer filesystem security boundary.
- Last Frontend disconnection closes admission and drains applicable accepted work,
  including optional-context submissions. Draining promises an attempt/settlement
  under safety constraints, not successful writes. Workers join before eligible
  Storage finalization; RepositoryOwnership releases afterward. Ordinary startup,
  execution/report/finalization errors must not skip remaining cleanup attempts.
  Partial startup must not mark an incomplete session clean.
- Modules return operational errors; unexpected execution/known invariant defects
  remain fatal and reach the Backend-owned reporter/lifecycle. Original and later
  errors/evidence remain independently available. Fatal waiters unwind instead of
  being stranded. Fatal safety rejection is not contrary to draining: an execution
  attempt cannot bypass unsafe-state checks. Report is not a consistency certificate.
- Cleanup assumes execution remains possible. Forced termination, crashes and
  exhaustion preventing cleanup are outside ordinary cleanup guarantees. Arbitrary
  hangs may block operation completion and shutdown indefinitely; no unsafe thread
  termination or finalization under active work, watchdog or implicit cancellation
  is promised (BACKEND-02).

**Specification:** [lifecycle](../../contracts/backend-lifecycle.md),
[failure boundary](../../contracts/backend-lifecycle.md#failure-cause-and-invariant-boundary),
[hang limit](../../contracts/backend-lifecycle.md#unpredictable-hangs--agreed-limitation).
**Source:** [repository_ownership.cpp](../../../server/src/runtime/repository_ownership.cpp),
`RepositoryOwnership::acquire()`;
[backend_states.cpp](../../../server/src/runtime/backend_states.cpp),
`Bootstrap`/`Serve`/`Stopping`/`Report`/`Finish`;
[fatal_error_reporter.cpp](../../../server/src/runtime/fatal_error_reporter.cpp);
`RequestCoordinator::execute()`/`drain()`; Repository `run_mutation()` (656).
**Evidence:** [state tests](../../../tests/application/backend_states_test.cpp),
`PartialStartupPreservesMarkerAndReleasesOwnership`,
`AcceptedWorkDrainsBeforeCatalogFinalizationAndOwnershipRelease`,
`PrimaryAndFinalizationErrorsRetainTheirTypesAndOrder`;
Backend `CrashReleasesOwnershipAndRestartRebuildsDespiteValidStaleIndex`;
callback `KnownInvariantDefectPreservesPersistenceEvidenceAndEscapes`;
[codec tests](../../../tests/storage/codec_test.cpp),
`UnexpectedExceptionsAndInvariantMarkersEscapeEveryAdapter` and
`ExpectedMalformedInputRemainsOperational`.
Crash/restart Catalog tests do not establish durable execution of accepted work.

### Entry/protocol compatibility and non-destructive interpretation

**Normative status: Established best-effort policy; migration Future/Open.
Implementation: Implemented codec/Backend safeguards; UI Partially implemented.**

- Known fields must validate regardless of version number. Readable unknown
  properties allow typed Load/projection but prohibit managed authoritative
  rewriting because current Snapshots do not preserve them. Backend-owned
  assessment, not a caller assertion, governs write eligibility; Repository checks
  actual source before rewriting. Incompatible files stay untouched and are
  reported; current managed scan fails rather than silently omitting them.
- Entry/Index/IPC/release version domains are independent; pre-v1.0 values fixed
  at 1 are not cross-build compatibility proof. Protocol validation cannot infer
  arbitrary semantic compatibility. Future incompatible historical data requires
  explicit migration/data-preservation and failure rules; no historical conversion
  or unknown-field round-trip guarantee exists.
- Markdown body framing/opaque bytes, identity and time contexts survive supported
  serialization/restoration. Parsing supported malformed input is an operational
  failure; unexpected adapter defects must not become ordinary invalid-data results.
  This preserves available evidence without labeling every invalid file fatal.

**Specification:** [compatibility](../../contracts/storage.md#entry-compatibility-and-version-domains),
ENTRY-COMPAT-01/02/03/04, ENTRY-MIG-01/02, MUT-13 and D20.
**Source:** [codec.cpp](../../../server/src/storage/codec.cpp),
[normal_repository.cpp](../../../server/src/storage/normal_repository.cpp),
`load_at()`/`checked_encoding()`/rewrite paths;
[index_codec.cpp](../../../server/src/storage/index_codec.cpp),
[application_codec.hpp](../../../lib/include/folio/ipc/application_codec.hpp).
**Evidence:** codec compatibility/framing/exception tests;
Repository `CompatibleExtensionsLoadButCannotBeRewritten`,
`RejectsMalformedEntryWithoutReplacingItsBytes`;
[Index tests](../../../tests/storage/index_codec_test.cpp),
`ReadOnlySurvivesRestartAndOlderCachesRequireRebuild`.
Complete read-only Editor UX and incompatible-file exclusion policy remain open;
matching versions cannot supply those missing semantics.

### Frontend state, reading and future editing responsibilities

**Normative status: Established reading/navigation behavior; editing/drafts Future.
Implementation: Implemented session reading state; editing/durable recovery Not implemented.**

- Navigation prepares/resolves before committing Current Location/History; failed
  resolution preserves the previous location. Preserved interaction state supports
  page destruction/reconstruction within a Frontend session. This is not durable
  user-content preservation or cross-restart navigation recovery.
- RecordPad owns loaded source separately from interaction state. Generation checks
  reject obsolete results; destroyed pages abandon callbacks. Failed reload retains
  prior content with stale/error presentation. Dismissing an alert does not resolve
  a persistence problem. Read-only invalidation/reload must not later become an
  implicit overwrite of Editor drafts. The present Viewer has no editable buffer.
- Official Frontend future requirements preserve unsubmitted edits, pending
  submission evidence and acknowledged persistence as distinct states, permit
  durable drafts while Backend is unavailable, isolate restoration from Apply,
  and avoid blind resubmission. Save of one buffer version does not necessarily
  save subsequent edits. Close/Discard/recovery resolution and notification
  dismissal are distinct; exact activation/checkpoint/retention semantics are Open.
  Third-party Frontends must obey API/protocol requirements, but optional official
  Frontend recovery internals are not universal requirements.

**Specification:** [browsing](../../contracts/browsing.md),
[RecordPad](../../contracts/record-pad.md), D13/D15,
[Application plan](../plans/application.md#reliability-and-participant-responsibilities),
[draft plan](../plans/recovery.md#frontend-drafts-and-pending-operations),
ALERT-03/04/06, PUSH-03, MUT-07/10.
**Source:** [navigation_manager.cpp](../../../app/src/tui/logic/navigation/navigation_manager.cpp),
[record_pad_page.cpp](../../../app/src/tui/pages/record_pad/record_pad_page.cpp),
`completion()`/`submit_pending()` (approximately lines 243–310);
[state_preservation.hpp](../../../app/include/tui/logic/state/state_preservation.hpp).
**Evidence:** integration tests `HistoryFactoryPrecedesHostingAndFailurePreservesLocation`,
`RecordPadRejectsObsoleteResultsAndUnrelatedInvalidations`,
`ViewerReloadFailurePreservesContentAndRestoresControlFocus`,
`RecordReadingStateTransfersAcrossPageReconstruction`.
These are reading/session tests, not evidence that drafts survive a crash.

### Configuration, diagnostics and privacy constraints

**Normative status: Established current boundaries; Vault security Future.
Implementation: Implemented Normal support; Vault Not implemented.**

- Configuration loads a validated startup snapshot. Only missing configuration
  triggers atomic no-replacement template creation; malformed/unsafe/oversized or
  inaccessible existing files do not silently fall back. Concurrent winner's file
  is loaded. Root changes require completed Backend shutdown; no automatic data
  relocation/discovery/migration occurs. State/recovery information cannot live in
  independently clearable Cache/Runtime. This does not guarantee preservation if
  the user deletes State or misconfigures previously used roots.
- Diagnostic logging must not control errors, cleanup, exit status, Index or Marker.
  Sink failure is dropped safely; logging is not durable recovery evidence.
  Error/Critical flush is not fsync. Bodies, serialized payloads, keys and raw
  sensitive parser/exception messages are excluded from logs. Request failures go
  to their initiator; shared availability is sanitized. Bounded Ownership diagnostics
  preserve actionable Record/target/field/source-range context through Maintenance,
  Application and wire, at most 128; absence beyond that bound is not proof that
  no additional issues exist.
- Normal is plaintext. Protected/Hidden enum values and plaintext fixtures do not
  implement encryption. Future durable Vault drafts must be encrypted before
  persistence, including offline; Frontend must not receive decryption capability.
  Recovery evidence must not leak private content. Encryption/key/recovery protocols
  remain undecided at their existing security gates.

**Specification:** [Configuration](../../contracts/configuration.md),
[Logging](../../contracts/logging.md), [security](../../engineering/security.md),
[structured diagnostics](../../contracts/storage.md#structured-ownership-diagnostics),
[Vault](../plans/vault.md#frontend-security-boundary), D14.
**Source:** [configuration.cpp](../../../lib/src/config/configuration.cpp),
`load_configuration()`/`validate_effective_paths()`;
[logging.cpp](../../../lib/src/logging/logging.cpp), `initialize()`, `logging_error()`;
Backend diagnostic retention/logging and Ownership validation/wire conversion.
**Evidence:** [configuration tests](../../../tests/application/configuration_test.cpp),
`InvalidExistingFileIsNeverReplacedByFactoryDefaults`;
[logging tests](../../../tests/application/logging_test.cpp),
`RuntimeSinkFailureIsSilentAndDoesNotEscape`;
state `FailedLoggingDoesNotPreventReleaseOrChangeDiagnostics`;
maintenance `StructuralDiagnosticsSurviveReconstructionRefreshAndWire`.
These checks do not certify all future logging sites or a complete privacy audit.

## C. Assumptions and applicability boundaries

These are extracted conditions and candidate reusable groupings, not an Assumption
Catalog or Assignment. An internal prerequisite is not automatically an Assumption
restricting product responsibility. No participant may assume its own required
behavior as a way to exempt violations.

| Condition / existing basis | Classification and affected responsibilities | Designer-facing qualification |
| --- | --- | --- |
| Cooperative local filesystem, one OS-user configuration; Backend locks held | Explicit supported-use boundary in lifecycle; potentially reusable for ownership, writes and session coordination | Taking/holding locks is also an implementation obligation. Do not assume exclusivity instead of enforcing it. Network-filesystem semantics remain unverified. |
| No concurrent external Entry/root/lock replacement during active Backend work | Explicit unsupported-use boundary in Storage/lifecycle; exceptional manual edits are out-of-session | Current checks detect some divergence, not all races. Recovery must distinguish this exclusion from supported crashes and operational failures. |
| Stable bootstrap paths/environment; Frontends use same per-user configuration | Explicit supported-use condition in Configuration | A changed config cannot reconfigure an active Backend. Missing old roots is not proof of data loss or permission to relocate. |
| POSIX fsync / Windows flush and metadata behavior; device/filesystem support | Explicit platform durability limitation; candidate environment assumptions need precise fault semantics | Do not convert missing tests into an approved assumption that hardware never fails. macOS fsync is not F_FULLFSYNC. |
| Execution remains possible for ordinary cleanup | Explicit lifecycle boundary for forced death, impossible cleanup and exhausted resources | Scope exact faults before deciding which responsibilities survive termination. Avoid circular “no failure during recovery” assumptions. |
| Arbitrary hangs have no completion/shutdown bound | Explicit excluded liveness guarantee (BACKEND-02) | Transport/ACK deadlines are narrower mechanisms. Resource ordering does not prove termination of computation/I/O. |
| Catalog Ready, valid target/type, applicable Session/Edit Lock and Revision | Instruction activation/precondition/internal invariants, not blanket environment assumptions | Backend owes checking them. Invalid caller state must reject safely, not remove all responsibility for the request. |
| Correct typed IR and valid references | Supported authoring boundary plus checked invariant | Invalid supported compositions have negative tests. Do not assume away required Builder/runtime rejection. Malicious native code is outside sandbox intent. |
| Compatible known fields; unknown properties prohibit rewriting | Established interpretation/write boundary | Version number alone is insufficient; absence of extension preservation is an implementation limit with mandatory rejection, not consent to lose fields. |
| Live paired transport, valid receipt and bounded recipient queue | Protocol conditions for delivery; failures activate session termination behavior | ACK is receipt only. Disconnection does not exempt Backend accepted-work retention. |
| Frontend optional recovery versus mandatory protocol behavior | Explicit participant boundary | Backend reliability cannot depend on optional official-TUI draft persistence. Official TUI may separately undertake stronger responsibilities. |
| Root-only early workflows, unsupported operations unavailable | Approved milestone scoping direction | Not permission to accept invalid Ownership. Exact exposed operation set and per-operation prerequisites must be decided. |

Activation facts worth keeping separate include admission, start of a protected
instruction, publication, durability confirmation, result transmission, receipt,
first unsaved edit and deletion/retention commencement. Some are currently defined
execution events; first-dirty and Trash activation/discharge are still future
design questions. A complete-history Assumption must not be substituted casually
for these prefix-observable responsibility instances.

## D. Responsibility gaps and inconsistencies

These questions are grounded in existing contracts/code/plans. They do not prescribe
new guarantees, failure classes or recovery policies.

| Concrete gap | Normative status | Implementation status / evidence | Decision needed / consequence |
| --- | --- | --- | --- |
| Accepted work disappears in a Backend crash before final confirmation | Open; across-crash commitment explicitly unresolved | In-memory Process, queue, Session and effects only; disconnect retention implemented | Decide whether any responsibility survives, for which requests/faults, and its fulfillment conditions. Current acknowledgment is not a durable queue receipt. |
| Destination durable, source still present after Move | Future appropriate recovery; final policy Open | Partial effects/evidence implemented; no persistent reconciliation; `move_entry()` lines 952–976 | What information must survive and what constitutes correct resolution? Scan may fail on duplicate UUIDs. Structural validity alone cannot select intended data. |
| Published write, unconfirmed durability or lost result | Established honest uncertainty; future reconciliation required | Status/evidence retained in runtime responses; restart lookup absent (MUT-03/04/11) | Separate what actually happened, what can be established now, and what must be preserved. Decide when ambiguity is acceptable, resolvable automatically or needs external intervention. Do not infer receipts as the required solution. |
| Pending atomic temporary or empty bootstrap/UUID folder | Future handling; exact resolution Open | RecoveryRequired/safe rejection and exclusions implemented; MUT-01/02 | Classify retained information and safe resolution eligibility; never infer that all temporary-looking objects are disposable. |
| Catalog rebuild after interrupted authoritative work | Established projection-only recovery; broader recovery Future | Marker forces scan; duplicates, malformed data and invalid Ownership can prevent Ready | Define progress/recoverability and safe unavailable behavior for valid evidence of interrupted operations. Do not weaken candidate rejection to force startup. |
| Persistence succeeds but later invariant/publication fails | Established preservation/fatal containment; durable future evidence Open | Fatal evidence and Inconsistent implemented; finite injected tests | Which historical facts and unresolved responsibilities must survive restart? Existing cleanup cannot promise completion under impossible execution. |
| Multi-effect business completion/public result | Established result/effect separation; concrete generalized API Open | Runtime effect vector implemented; public Normal mutation result remains operation-shaped | Before exposing compounds, specify acceptable intermediate/final histories and how a handled failure or partial success is represented to clients. No rollback default follows. |
| Editor buffer after Save, disconnect, page departure or Frontend crash | Future (D13, MUT-07/10, ALERT-06); exact thresholds Open | No Editor/durable draft/reconnect implementation | Define responsibility start/checkpoints, retention/discharge, post-submit edits, explicit Discard, isolated restoration and reconciliation. Distinguish close from temporary navigation. |
| Delete/Trash/Restore including Directories | Future; detailed policy Open | Not implemented | Define retained data/context, lifetime/cleanup, identity/placement conflicts and partial-application handling before exposure. Root-only A does not remove Directory/member questions. |
| Compatible reads and future real-user format changes | Established protection; future migration required when needed | Unknown extensions read-only; no historical migration (ENTRY-MIG-01/02); incompatible scans fail | Decide transition from DF's no-Dataset breaking policy to guarantees for real A data. Exclusion/readiness/diagnostic policy is ENTRY-COMPAT-04, not an approved partial scan. |
| Timely maintenance/freshness expectations | Limited established conflict ordering; full priority and recheck semantics Open | Historical Check cache, Refresh barrier and coalescing implemented; CONS-03/04 | Clarify whether any stronger scheduling/freshness responsibility is needed for A. Do not reinterpret count equality or retained views as certificates. |
| Native durability, shutdown and fault evidence | Existing limited promises plus deferred verification | Historical macOS tests; IPC-08, MUT-01, BACKEND-02, PUSH-VERIFY-01 remain | Decide supported platforms/fault scope and practical verification before product claims. No arbitrary-hang or power-loss proof exists. |

### Documentation/traceability discrepancies left unchanged

- [catalog-refresh.md](../plans/catalog-refresh.md#traceable-follow-ups) uses
  **CONS-06** for the count/Refresh “Not Guaranteed” boundary, then reuses it in
  [observer initialization follow-up](../plans/catalog-refresh.md#observer-initialization-follow-up)
  for an unrelated deferred setter/initialization review. Cite the section as well
  as the identifier until its owner resolves the collision; do not drop either item.
- The historical [DF completion](df-completion.md) correctly records its own
  then-unstarted CAT-FACTORY-01, while living status and D18 close it. Its
  next-task wording must not be used as today's planning authority. DF records 624
  regular tests; the later Catalog follow-up records 625. These are dated scopes,
  not a new runtime discrepancy.
- The Mutation contract's “Application orchestration boundary — reviewed” retains
  lower-level executor-callback/handler wording. Current `Serve()` wiring routes
  business requests through `make_command()` and checked contracts; private handler
  functions remain trusted implementation beneath that path. The later checked
  persistence section and Command System describe the accepted boundary. This is
  a prose precision concern, not evidence of an active bypass.
- “Preserve buffers” is normative future Editor direction in plans/results prose;
  today's Viewer preserves loaded read-only source. No existing editable buffer
  or persistent Draft guarantee is established by that implementation. Use the
  status/coverage qualifiers when extracting concrete responsibilities.

No confirmed new implementation defect is asserted by this inventory. It is not
a substitute for operation-specific fault review or re-audit.

## E. Near-term requirements and longer-term constraints

### Decisions required for milestone A

| Planned functionality / dependency | Existing insufficiency | Requirement status | WP / remaining design |
| --- | --- | --- | --- |
| Expose existing Create/Save/Move/Directory workflows for real use | Atomic file steps, honest results and Marker rebuild do not resolve every interrupted authoritative state | **Future:** appropriate per-operation authoritative recovery is approved by D15/roadmap; exact guarantees Open | NR-Core + NA: select exposed operation/fault scope, information preservation, semantic correctness and reconciliation criteria. Whether accepted-but-not-started work survives crashes is a separate Open choice, not an inferred necessity. |
| Delete/Trash/Restore and manual/automatic cleanup | No implementation; retention and restoration are not Catalog reconstruction | **Future:** approved lifecycle capability; exact retention/conflict/cascade guarantees Open | NR-Lifecycle with NR-Core; decide nonempty Directory behavior, identities/placement, cleanup eligibility and failure evidence. Full non-root cascade stays gated by DO. |
| Basic source Editor, Save/Discard/Cancel and Record close | Backend Revision/locks do not preserve a local edit or distinguish submitted from later buffer content | **Future:** approved safe editing/buffer handling (ALERT-03/06, MUT-06) | NA + NR-Draft: editing contexts, close versus departure, stale-base handling and explicit permission reacquisition. |
| Durable unsubmitted edits and uncertain submissions | Session reading state and MutationId are not durable pending evidence | **Future:** D13/MUT-07 require durable Recovery-area preservation; precise timing/retention Open | NR-Draft: define first-edit/submission responsibility, storage-failure behavior, checkpoints, correlation, isolated restoration and explicit resolution. No selected persistence format. |
| Connection loss and bounded reconnection | One-shot handle/session fails; there is no reconnect coordinator or receipt lookup | **Future:** preserve drafts, suspend unsupported actions, reconnect and initialize current views without blind replay (MUT-10, IPC-04, PUSH-03) | NA/NR-Draft: bound attempts, define permissions/current-state reacquisition and retained uncertainty. Reconnection alone must not require manual Full Refresh. |
| Maintenance/read-only and outcome UI | Backend warnings/actions exist; automatic Checks/Refresh controls and Editor reactions are incomplete | **Future:** ENTRY-COMPAT-01, ALERT-04/06, PUSH-03; optional Inspect Stored Record remains undesigned improvement | NA: safe stale/error presentation, explicit scope/cost for Refresh, no unsupported automatic actions, serialized result/invalidation processing. |
| Long-lived data after initial real use | DF deliberately required no migration of a pre-existing Dataset; schema 1 does not identify compatible builds | **Confirm:** define a real-use compatibility/preservation boundary; historical Migration need is already Future when incompatible evolution occurs | NA/RL and ENTRY-MIG-01: what data/builds become supported, how incompatible changes are gated, and applicable verification. This inventory does not impose immediate migration implementation. |
| Product safety claims and failure testing | Historical regular/sanitizer tests omit many physical failures/platforms | **Future:** roadmap safety gates; exact NR-Core acceptance evidence Open | NR-Core/NA/RL: choose failure injection/crash and platform scope from declared guarantees. No comprehensive campaign is selected here. |

Root-only early creation is a permissible scope choice, not full approval of every
current API as product-ready. Broader Ownership operations, Extract Subtree,
propagation and compound Save are DO/SC extensions. Their future safety needs
constrain extensibility, but do not require a universal complete plan before A.

### Constraints that materially survive deferral

- [Vault](../plans/vault.md): authoritative encrypted Entries must support
  reconstruction; public/private Indexes remain projections, with permitted locked
  visibility and private metadata protection. Offline durable drafts require
  encrypt-only Frontend capability without decryption keys (D14). Normal Recovery
  must not adopt an unavoidable sensitive-plaintext persistence contract. Exact
  crypto/protocol/key semantics remain VE/VR design, not NR-Core abstractions.
- [Two-sided durable preparation](../../contracts/storage.md#planned-transactions)
  for future cross-Normal/Vault operations is **provisional**, not a finalized RC.
  Review necessity/applicability/semantics later. Preserve the rationale: interrupted
  coordinated changes must not lose correlated intent/progress across sides.
  Separate journals, shared transaction ID and universal complete planning are
  prior proposals, not mandated mechanisms.
- [Git Sync](../plans/git-sync.md): UUID authority survives path changes; textual
  merge is not semantic consistency. Normal Index is local-only; Vault Index/data
  coherence and encrypted conflict handling need explicit design. Locks, runtime,
  drafts, configuration and recovery state are not automatically sync content.
  Interrupted sync and history compaction cannot silently overwrite authoritative
  information. These constrain boundaries without selecting a sync algorithm or
  obliging NR-Core to implement cross-device recovery now.
- [Domain lifecycle](../../domain/lifecycle.md) and
  [content history](../../domain/content.md#execution-and-action-history): Cancel,
  Delete/Trash, Archive, business history and recovery evidence have different
  meanings. Preserving one does not discharge every other responsibility. Later
  composition must specify semantic preservation, not merely a valid tree/file set.

## F. Suggested designer discussion agenda

This is a recommended review order based on dependencies, not a mandatory delivery
workflow or an inferred RC organization.

1. **Pin down exposed milestone-A workflows and supported faults/environment.**
   Existing platform/unsupported-edit/hang boundaries determine meaningful claims;
   choose concrete operation slices before designing generalized guarantees.
2. **Review authoritative effects and semantic preservation for those operations.**
   Begin with single-file Create/Save, two-path Move and Directory operations.
   Determine unacceptable loss/partial states and required surviving information.
   This reveals NR-Core needs without selecting a journal or rollback policy.
3. **Set acceptance, completion and knowledge responsibilities across participants.**
   Decide crash-surviving responsibility explicitly; separate transmission/receipt
   and actual outcome from evidence. Then assess whether any status lookup,
   correlation or replay guarantee is needed, rather than assuming receipts.
4. **Review reconciliation, consistency and lifecycle integration.**
   Establish how interrupted authoritative work relates to unavailable startup,
   rejected Ownership candidates, retained views and safe finalization. Define
   recoverability/policy questions while preserving the accepted Catalog boundary.
5. **Co-design Editor/draft/reconnect and Delete/Trash/Restore guarantees.**
   Both are A prerequisites. Editor checkpoints/discharge must align with outcome
   evidence; lifecycle compounds must align with preservation rules. These can be
   discussed in parallel once shared responsibilities are understood.
6. **Review compatibility, privacy and future extension constraints.**
   Resolve the first-real-data policy; verify no chosen responsibility prevents
   encrypted drafts, authoritative Vault reconstruction or semantic sync. Defer
   detailed VE/VR/GS and non-root compound contracts to their concrete gates.
7. **Select concrete specification entries and verification evidence.**
   Only after responsibilities and applicability are agreed, group them into RCs,
   declare reusable Assumptions and assignments, and choose traceability/tooling.
   Fault tests/review provide scoped evidence, not universal satisfaction. General
   Composition and detailed history/liveness/Evidence Models remain open as needed.

## Evidence scope and inventory checks

This document was prepared by reading canonical documents, public/private headers,
production paths and selected test definitions/assertions. Test names are evidence
entry points, not an exhaustive assertion inventory. The work did not run a new
build, regression suite, sanitizer, crash campaign or benchmark; it changes no
source/tests/dependencies/configuration or canonical specifications.

Historical verification: accepted DF recorded **624 regular**, **8 resource-limit**
and **44 targeted C++ ASan/UBSan** passes; the closed
[Catalog follow-up](../plans/catalog-concurrency.md#cat-factory-01--catalog-candidate-construction)
recorded **170 focused**, **625 regular**, **8 resource-limit** passes on native
macOS Debug. These totals do not establish current universal satisfaction. Linux/
Windows native behavior, actual power loss, Release, ThreadSanitizer and a full
sanitizer campaign remain outside that evidence. Static analysis remains uncertified;
PUSH-VERIFY-01 is not closed. DF-AUD-008 remains an unmeasured comparative
performance observation (repeated reads/decoding/parsing/validation and scheduler
scans), not a confirmed regression or missing correctness guarantee.

Coverage review includes implemented domain, checked execution/resources, revisions,
mutations/I/O, projections/maintenance, IPC, ownership/lifecycle, compatibility,
Frontend state, configuration/diagnostics/security, A prerequisites and relevant
Vault/Git constraints. Canonical links, evidence paths/symbols, whitespace and
normative-versus-implementation classifications were reviewed. No new permanent
identifiers, RCs, Assumption Assignments, recovery mechanisms or design decisions
are established by this inventory.
