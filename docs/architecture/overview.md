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

## Reliability and Recovery architecture

The [Reliability Contract Model](recovery/reliability-contracts.md) defines responsibility,
activation, Assumptions, Guarantees and satisfaction as part of API semantics.
The [Recovery System](recovery/README.md) maintains applicable contracts under abnormal
conditions across Backend, Frontends and their interactions. It is a major system,
not merely Repository journaling; its conceptual model is
$\mathcal M=(\mathcal C,\mathcal S,\mathcal T,\mathcal E)$.
The initial [YAML Catalog](recovery/catalog/README.md) separates existing guarantees
from review-pending concrete drafts. NR-Core now has a Journal foundation and [first Record Move Recovery integration](recovery/record-move.md), including automatic dispatch and conservative service restrictions; [Record Save/Create Recovery](recovery/record-write.md) now shares this orchestration; [Directory Create and Rename](recovery/directory.md) now implement their applicable Backend protection/continuation and replacement semantics. [Lifecycle and bounded maintenance](recovery/lifecycle-maintenance.md) consolidate these protocols; [Backend obligation verification](recovery/backend-verification.md) now records the audited scope, corrected progress defects and qualified evidence limits. Broader business Recovery remains deferred. Crash-surviving Acceptance, detailed models and mechanisms remain
open. Existing
execution, persistence and lifecycle guarantees remain in force. Approved
[Backend R1](recovery/backend.md) and the [Journal abstraction](recovery/journal.md)
select infrastructure boundaries and logical Tickets. The
[Journal foundation](recovery/journal-implementation.md) implements standalone
persistence with lifecycle provisioning and Command instructions; Move now composes these capabilities, while broader workflows remain separate from Frontend design.

[D32](decisions.md#d32--io-capabilities-and-recovery-owned-persistence) separates
shared cross-platform I/O capabilities from higher-level [basic persistence
protocols](recovery/persistence.md). [D34](decisions.md#d34--neutral-persistence-and-backend-recovery-execution)
moves their ownership to neutral Persistence. They remain Journal-independent and reusable
across roles; Backend Journal consumes them without changing its public semantics.

[D35 consolidation](backend-consolidation.md) retains NormalRepository and Catalog
coordination, replaces general Orchestrators with typed Instructions, and explicitly
owns EditLocks under Backend lifecycle.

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
- BackendContext owns resources, including EditLocks. Typed trusted Instructions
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
