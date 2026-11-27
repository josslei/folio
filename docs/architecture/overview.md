# Architectural baseline

**Purpose:** compact shared context for humans and agents. Read this before
structural or behavioral work, then follow the affected contracts. A text-label
change does not require loading every design document. When impact is uncertain,
broaden the review before implementation.

## Target and current implementation

The [Command System](command-system.md) is the accepted target execution contract.
The accepted DF baseline uses immutable structured Command IR for both
leaf instructions and Composite Commands. A generic internal coroutine evaluator
suspends while advancing that IR; it is an implementation mechanism, not a second
business-composition representation. Scoped all-or-none Reservations,
content-fingerprint Revisions and optional Session context remain in force. One
write worker remains a temporary implementation restriction. Exclusive Edit Mode
is separate from write authorization and Scheduling.
[Current status](../development/status.md#df-accepted)
records formal acceptance, the implementation boundary and verification limits.

## Critical boundaries

- One executable dispatches Frontend and Backend processes. `app/` and `server/`
  depend on shared `lib/`, never on each other; `app/src/main.cpp` is the deliberate
  dispatcher exception. Frontends use IPC, never Backend-private Storage.
- Entry means Log, Document, TODO or Directory; Record excludes Directory. These
  concepts imply no common base class. Records compose common properties and
  behavior. Logical Roots have no fabricated UUID; Document/TODO Directories form
  one level, not a nested hierarchy.
- Entry files are authoritative. MetadataCatalog and Index are projections.
  `unpersisted` means metadata is not saved to Index, not that user content is
  unsaved. Inconsistent Catalog state cannot certify a clean Index/session.
- BackendContext owns resources. AccessOrchestrator and MutationOrchestrator
  borrow Storage; Repository persistence invokes matching Coordinator callbacks.
  Do not add a second Catalog synchronization path or implicit repair scan.
- IPC workers admit and deliver. RequestCoordinator owns typed Process admission,
  resource grants and bounded dispatch. Queries/Loads use the Access pool; one
  writer slot remains a temporary restriction. Connection workers never access
  live Storage.
- Accepted is session-only responsibility, not execution success or durability.
  Disconnecting does not cancel accepted work. No automatic Mutation replay.
- BackendStateMachine enforces Bootstrap → Serve → Stopping → Report → Finish.
  Failure may bypass Stopping into Report. Drain accepted work and close/join
  workers before eligible Catalog finalization; retain RepositoryOwnership until
  afterward. Cleanup must be attempted on ordinary failure paths.
- Backend-owned FatalErrorReporter collects fatal causes and wakes lifecycle via
  injected reporting callbacks; IPC is not the owner of general fatal reporting.
- Modules return operational errors instead of terminating the process. Unsafe
  state rejects affected work; recognizable fatal service failures reach the
  lifecycle owner. Draining collects failures and attempts remaining accepted
  work; it does not prove that operations succeeded or that state is healthy.
- Failure cause, authoritative outcome, execution evidence and confirmation are
  separate. Publication is not durability; lost confirmation is not NotApplied.
  MutationId correlates an intention, not a receipt or exactly-once execution.
- Full Update applies editable fields after validating the caller's exact-content
  Revision under the final Reservation. Move owns membership/location and validates
  current placement under its final Reservation. Connection-owned Edit Locks
  remain the default exclusive Editing Policy while accepted actions retain their
  session token; non-editor Commands do not universally require one.
- Logging records diagnostics without controlling errors, lifecycle or IPC.
  Never log Entry bodies, raw payloads or secrets. Future Vault-sensitive durable
  drafts require encryption; permitted in-memory plaintext is a different concern.

## Current scope and limits

Normal Access operations, Normal Mutations, Entry Edit Locks, Configuration,
Logging and event-driven Backend IPC are implemented. The Browser TUI is not a
complete editor. Backend Consistency Check and Scoped/Full Refresh APIs are implemented;
automatic navigation-triggered Checks and TUI Refresh controls remain deferred.
Paired Push/ACK notifications are implemented. Frontend maintenance UI integration,
Recovery, Vault and Git Sync remain deferred. Concurrent Access execution, scoped
Process Reservations and Revision validation are implemented. Parallel writers,
cancellation and mutation receipts remain deferred design topics.

No bounded operation completion or orderly shutdown is guaranteed for arbitrary
hangs. Do not forcibly terminate operation threads or finalize Storage beneath
active work. Native runtime verification must be reported per platform; macOS
results do not establish Linux or Windows support.

The evolving [domain model](../domain/records.md) has five Record Types; current
Normal code implements Log, Document and TODO. [Coverage and migration](../development/plans/domain-integration.md)
separate that design from implemented behavior. Phase 4.4b TUI implementation is
paused, with accumulated work and TODOs retained.

## Read next

- [Principles index](principles.md): precise contracts, code and verification entry points.
- [System explanation and Backend hierarchy](system.md#backend-responsibility-overview): detailed diagrams and rationale.
- [Documentation index](../README.md): task-based navigation and source authority.
- [Roadmap](../development/roadmap.md): sequencing and open/deferred obligations, not authorization.
