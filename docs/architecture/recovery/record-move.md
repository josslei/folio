# Record Move Recovery — implemented integration

**Status:** first production business integration following D31–D34. This document
owns implementation details, not normative requirements. The unchanged
[Reliability Contract Catalog](catalog/README.md) remains authoritative. Verification
supports the scenarios below; it does not establish unconditional RC satisfaction,
actual hardware power-loss safety or Vault Recovery. [Save/Create](record-write.md) has a separate protocol.

## Normal execution and protection

Previously the Move Composite ordered publication, source removal and Catalog
synchronization under one Reservation, with only runtime publication evidence.
The current `move_program` in
[`record_processes.cpp`](../../../server/src/operations/record_processes.cpp) is:

```text
InspectPlacement under Entry Read
acquire complete Move Reservation
  reinspect placement; bounded rediscovery before protection/publication
  validate optional caller Revision
  InspectMoveProtection: validate authorization and describe durable context
  nontrivial Move: OpenJournalTicket(required success)
  PublishRecordDestination(with the Ticket identity) -> PublishedMove
  RemoveMovedSource(PublishedMove)
  SynchronizeMovedRecord(PublishedMove)
  business success: CloseJournalTicket(required success)
release Reservation and runtime handles
```

A genuine same-placement no-op still validates state/context but opens no Ticket,
writes no Entry and preserves modified metadata. A missing/unsupported Journal
refuses a nontrivial production Move before authoritative effects. In particular,
Windows does not silently fall back to an unprotected Move.

The existing Entry Write, source/destination Placement Write, relevant Directory
Entry Read, Ownership Read and WriterPermit protection spans intent establishment,
publication, source removal, projection and closure. Publication independently
revalidates Ready, source/type/locator, membership, read-only/compatibility, metadata,
Modification Context, destination kind/existence and exact inspected Revision.
It verifies that the durably readable Open Ticket describes this exact transition.
The reserved Move Open itself also uses the business owner's trusted Instruction
contract: its plan requires the complete Move protection, and its guard revalidates
the payload against authorized current state before any durable intent is created.
An unscoped Open, stale base or missing business contracts cannot bypass this check.
Generic Journal operations and other dispatch keys retain their existing semantics;
native Journal does not interpret business payloads.
Repository additionally validates safe paths, encoding, identity and no-overwrite
publication. Earlier Composite checks do not waive these mandatory checks.

`InspectMoveProtection` shares business validation with publication in
typed Move instruction helpers, then uses `NormalRepository::describe_move`. Describing
confirms independent source-file durability, both existing Directory definitions
and all relevant ancestor links before a durable intent may rely on those bytes.
For an owned Record, the business owner supplies its validated parent metadata;
Repository revalidates that existing owner and confirms its file and placement
durability without rewriting it or requiring it to be writable. Continuation
confirms the original parent association against the fresh authoritative graph.
Missing Directories are never recreated by this confirmation path. Existing pending source/destination stages refuse the new
operation before its Ticket is established. Describing performs no publication and
is neither preparation authorization nor a reusable permission token.

## Persistent information and Codec

The stable dispatch key is `folio.normal.record-move.v1`. It identifies business
processing semantics, not a Process, MutationId or Ticket identity. Journal treats
its payload as opaque. There is one Open and an eventual Close; no progress Append
is needed because the current authoritative representations provide sufficient
continuation evidence.

[`codec/move_recovery.hpp`](../../../server/include/codec/move_recovery.hpp) and its
matching Backend source implement strict version-1 TOML, reusing the existing
Storage Codec's serialization, UUID and TimestampContext conventions. Semantic
ownership belongs to the Move business protocol; physical placement follows the
Backend Codec organization. No new serialization framework is introduced.

The bounded payload (at most 64 KiB, below Journal's 1 MiB Event bound) contains:

- Record UUID and Document/Todo type.
- Logical source/destination membership and exact safe relative locators.
- Exact-byte source and intended-destination Revisions (existing BLAKE2b-based
  `entry_revision`, including its type domain).
- Original Modification Context, optional strict caller Revision, and original
  Ownership parent identity.
- A separately allocated publication-staging UUID.

The payload contains no Record body, Snapshot, execution plan or runtime receipt.
Both modes bind a specific authorized base once the intent is established:
current-state Move selects that base under execution protection; strict Move must
also match the caller's supplied Revision. Recovery never rebases either intent.
Unknown versions/fields, inconsistent paths/membership, malformed fingerprints and
invalid contexts are rejected rather than partially interpreted.

## Validated continuation and native capabilities

The Backend-originated `recovery_program` is ordinary Composite IR:

```text
exclusive Recovery execution / scoped Ownership Write + WriterPermit
  DiscoverRecoveryTicket -> exclusive runtime claim, or no candidate/error
  ReadJournalHistory(required success); decode the Move context
  ContinueMoveDestination -> reconstructed PublishedMove
  RemoveMovedSource
  full authoritative Refresh
  SynchronizeMovedRecord
  CloseJournalTicket(required success)
```

With no outstanding work, `EnsureRecoveryCatalog` initializes Catalog normally or
retries an unavailable projection through full reconstruction. No Frontend Session
is fabricated; the internal execution correlation identity is not a replay of the
original public MutationId. Business callers never invoke this dispatcher.

`NormalRepository::continue_move_destination` supplies the missing native receipt
reconstruction path. It validates safe placement, exact identity/type, compatible
source/destination representations, source and intended-byte fingerprints, strict
base consistency and Directory prerequisites. Missing both representations does
not authorize recreation. Conflicting bytes or missing/changed prerequisites retain
the information and Ticket. A source alone can authorize the original destination
publication; an intended destination alone can support confirmation of source absence.
Existence/readability alone does neither.

Before any destructive step, the capability scans the managed authoritative layout
and validates an isolated, normalized Catalog/Ownership candidate. Only when **both
exact representations were independently validated** may its private candidate scan
omit that redundant source. Ordinary scans still reject duplicate identities.
Any unrelated duplicate or malformed managed Entry remains an error. Existing
non-managed-object diagnostics, including ownership lock files, retain their normal
meaning; they are not deleted. The original Ownership parent must still match.

Independent protected bytes, both existing Directory metadata files and their
ancestor namespace are synchronized before staging reconciliation. This closes
Move's prerequisite durability dependency without refactoring general Directory
creation or persisting complete Directory Snapshots in the Ticket. Destination file/namespace durability is confirmed before
source removal. Previously absent sources require source-parent synchronization.
A reconstructed receipt shares normal native progress/order checks and is bound
to its actual Repository and this new Process Reservation. It is derived from
validated current state and durable intent, never a fabricated lost runtime receipt.
A full authoritative Refresh after removal establishes a usable projection before
closure or service restoration. Recovery establishes the Session Marker before
its first possible authoritative effect.

## Staging and interrupted Journal establishment

Shared Persistence adds narrowly scoped native capabilities:
`create_file_atomic_owned`, `discard_owned_creation_staging`, and
`check_no_pending_staging`. They preserve the existing atomic create algorithm,
exclusive/no-overwrite publication, conservative refusal, error causes and durability
sequencing. They are independent of Journal, Recovery runtime and Command IR.

Journal Open opts into the neutral `StagingFailurePolicy::Preserve` on borrowed-parent
atomic creation. Failed or uncertain staging/publication does not erase possibly
established intent through generic runtime cleanup. Existing consumers retain the
default Cleanup policy. A failed Open can therefore still leave complete protected
context for explicit confirmation and continuation, even before canonical publication.

The Move context reserves a fresh staging identity after confirming no pending
stage exists for either relevant Entry, while retaining the full Reservation.
Normal publication uses that identity. Recovery may durably discard **only that
operation's stage**, after validating and synchronizing an independent source or
intended destination and the applicable authoritative graph. No filename resemblance
or plausible Entry contents authorize cleanup. Other stages remain preserved and
blocking. Repeated interruption during discard is retryable; a new dependent write
requires confirmed cleanup. There is no general Entry-artifact resolution policy.
The ownership/exclusion assumptions below remain essential to this association.

`Journal::reconcile_open` is an explicit bounded Journal-owned establishment path
used by discovery, distinct from Entry reconciliation and reclamation. Under the
exclusive Journal root lease it recognizes only its allocator's exact stage naming
and supported representation. A complete valid staged header/Open may be synchronized
and published without replacement, followed by namespace confirmation and alias
cleanup. A published alias must refer to the exact validated canonical file.
Recognizable incomplete prepublication Open prefixes have no complete logical Event;
they may be durably discarded. Malformed, corrupt, unsupported, conflicting and
unrecognized information remains preserved and blocking. This relies on the same
cooperating-root ownership and intact-established-prefix assumptions as Journal
append reconciliation; it is not permission to classify arbitrary corruption as an
interrupted Entry write. The scan is bounded to 8192 root objects; ordinary Journal
enumeration continues refusing unresolved artifacts until explicit reconciliation.

## Discovery, coordination and progress

`RecoverySystem` owns ephemeral Open-work observations, active runtime claims,
discovery uncertainty and a rotating selection cursor. A claim releases only
runtime exclusivity; destruction never closes a Ticket, invokes fallible observers
or performs persistence. Restriction notifications are delivered at explicit polling
boundaries, while admission reads the current restriction immediately. OpenJournalTicket attaches a runtime claim without interpreting its dispatch key;
normal Move holds that claim through its Process values. Inactive unresolved work and uncertain establishment
restrict service. Previously observed Open identities remain outstanding if a later
scan cannot find them; absence is not proof of closure. Total durable-context loss
across a fresh runtime cannot be reconstructed from an empty namespace; the
applicable storage/preservation assumptions and this limitation remain explicit. Recovery claims themselves retain the restriction. Closed Tickets
are never interpreted as Open work; unreadable/unsupported work is never treated
as absent or discharged.

Discovery validates at most the existing 4096-Ticket namespace bound, reads histories
one at a time and selects at most one supported inactive Ticket per attempt. The
cursor prevents a readable blocked Ticket from monopolizing attempts over other
eligible Tickets. There is no persistent index, handler registry or automatic
maintenance. Unknown dispatch keys remain blocking with an Unsupported result.

Bootstrap acquires RepositoryOwnership and Journal, then probes outstanding work
**before ordinary Catalog initialization**. With no pending work it preserves the
ordinary initialization/failure path. Otherwise one bounded Recovery Composite runs
on existing execution workers. Operational blockers retain ownership and information;
Serve starts in a restricted mode and schedules further attempts. Fatal exceptions
retain their classification and lifecycle reporting.

`RequestCoordinator` has an explicitly activated Recovery-poll callback, installed
only after lifecycle observers/resources are wired. The callback performs no I/O;
it submits at most one outstanding Recovery Process to existing workers. One
bounded internal admission slot is reserved so saturation of ordinary request
capacity cannot prevent available Recovery work from being admitted. While work
remains restricted, attempts are considered once per second, without a busy retry
loop or dedicated thread. Each attempt selects at most one Ticket; its necessary
managed Repository validation/reconstruction scales with the dataset and is not a
constant-I/O or arbitrary-OS completion-time bound. A pending Recovery segment stops younger dispatch long
enough to drain existing worker segments; its exclusive execution excludes even
empty-resource queries and Control work. It still uses the existing scoped
Reservation machinery. Accepted normal work retains ordinary failure/evidence
semantics when service preconditions no longer permit its next grant.

All ordinary service grants are conservatively withheld while unresolved inactive
work/uncertainty can affect safety. New IPC handshakes are rejected through the
existing error path until Recovery and required Catalog state permit service;
no new IPC fields or lifecycle states are introduced. Existing connections receive
availability notifications and ordinary unavailable failures. Recovery may execute
against Unloaded/Inconsistent Catalog; it does not advertise either as Ready.
Successful reconciliation and legitimate closure restore eligible service. Shutdown
drains execution, stops retry admission and preserves unresolved Tickets/Session
Marker; it never certifies a clean Index over unresolved work. The existing
[last-Frontend/initial-window shutdown policy](../../contracts/backend-lifecycle.md#process-startup-and-ownership)
remains in force: retry runs during Serve, not in a permanent headless daemon.
A genuine lifecycle shutdown transfers continuation to the next automatic startup
under the applicable eventual-service-resumption assumption; shutdown never
represents fulfillment or discharge.

## Results, evidence and fatal boundaries

One normal Move retains one ordered authoritative effect across publication,
removal and projection. Journal effects remain separate. A Ticket failure before
publication is NotApplied for that attempt, even when a complete unconfirmed Open
later establishes an outstanding responsibility. Destination publication without
confirmed durability remains Unknown; confirmed destination with an unremoved source
remains PartiallyApplied. Closure failure after successful business completion
retains Applied and both durable authoritative steps, rather than fabricating
NotApplied. Catalog failures and original causes remain failures.

Native continuation updates borrowed in-place persistence observations before
potentially publishing or confirming steps. Ordinary translation reuses existing
Repository failure semantics; fatal retention updates preallocated effect slots
without allocation before rethrowing the original exception.

Recovery observations confirm protection **now** and permit continuation; they do
not prove an earlier attempt's historical result or alter its delivered response.
There is no exactly-once, receipt-query or deduplication promise. No Recovery state
is added to AuthoritativeChangeStatus. The latest automatic attempt's typed result,
authoritative/Journal evidence and fatal Ticket observations remain available under
BackendContext after execution drains. JournalFatal retains the original exception
context. Unexpected exceptions are never converted into operational success or
legitimate discharge.

Closure is requested only after required authoritative effects and Catalog
synchronization. This implementation defines no abandonment/supersession policy.
External conflict, missing evidence, resource failure and inability to continue
leave responsibility outstanding.

## Assumptions, verification and remaining scope

The implementation relies on the Catalog's applicable conforming-storage,
coordinated-access, no-external-irreversible-loss and completion-prerequisite
assumptions, plus applicable progress/resumption/resource assumptions. Cooperating
Backend/Journal ownership excludes concurrent external namespace/content changes
during validation and mutation. Fingerprints bind state; they do not establish
chronological history. Directory/ancestor synchronization must be supported and
honored by the actual storage environment. Windows Journal remains unsupported;
Linux native runtime verification and actual hardware power-loss testing remain open.
No bounded completion/shutdown guarantee is made for arbitrary OS hangs.

[Move Recovery tests](../../../tests/application/move_recovery_test.cpp) cover normal
protection, no-op/unavailable behavior, failed/unconfirmed Open, destination uncertainty,
missing/conflicting authoritative information, native receipt reconstruction, repeated
Recovery interruption, staging cleanup, interrupted Close, fatal evidence, startup
discovery before duplicate rejection, runtime automatic continuation, restriction and
restoration. Child-process `_exit` tests exercise actual process interruption at
Persistence synchronization boundaries; injected failures are a separate class of
evidence. Neither establishes universal power-loss safety. Existing Move, Journal,
Persistence, Catalog, execution and lifecycle suites remain relevant.

The RC mapping is `rc.mutation.move.recovery`,
`rc.recovery.authoritative-boundaries`, `rc.recovery.completion.discharge`,
`rc.recovery.progress`, `rc.recovery.derived-state.reconciliation` and
`rc.recovery.service.admission`, together with existing mutation/persistence/lifecycle
contracts. The Catalog's normative statuses and mathematical model are unchanged.
Qualified verification does not establish all admissible histories of these RCs.

Repository retains Entry encoding/compatibility, safe locator/layout checks,
identity validation, individual publication/removal, validated receipt construction,
managed scanning and matching projection callbacks. Typed Move instructions retain
normal business authorization and state validation. Compound ordering belongs to
normal/Recovery Composite IR. D35 resolves REC-REPOSITORY-01 after
broader Business Recovery integration.

Vault, public durable-work/IPC results, general Entry artifact
resolution, maintenance scheduling, fine-grained service isolation and other dispatch
semantics remain deferred. This integration adds none of those capabilities.

## Verification checkpoint

On macOS Debug, the completed integration passes **733 normal tests** and **9
resource-limit tests**, the latter serialized with `--parallel 1`. The 44 added tests
include 36 Move Recovery cases and eight Journal lifetime/establishment, Persistence
and scheduling regressions. Full builds, changed-file formatting, documentation
links, whitespace and role/dependency checks pass. No Linux/Windows runtime or
hardware power-loss verification is claimed.

Static analysis checks 125 main translation units plus final changed-unit rechecks;
121 main units and all four resource-test units are clean. Eight findings in four
main units reproduce with pre-task sources/headers and remain tracked under
[HARNESS-ANALYSIS-01](../../development/documentation-harness-plan.md#harness-analysis-01--baseline-analyzer-findings).
No diagnostics are suppressed or unrelated implementation changed. The normative
Catalog/model and D31–D34 records are unchanged.

The next design discussion should review this qualified RC evidence and residual
platform/conflict limits before broadening business integration. Preserve the later
D35 Repository retention decision; the original Move delivery did not implement Save/Create (now covered separately),
Vault, general artifact resolution or maintenance scheduling.

## Implementation files

The original Move delivery changed 51 files (four added), including the canonical documentation.
The added files are the Move payload Codec header/source, Move Recovery test source
and this implementation document. Existing uncommitted work is retained.

```text
docs/README.md
docs/architecture/command-system.md
docs/architecture/overview.md
docs/architecture/recovery/README.md
docs/architecture/recovery/backend.md
docs/architecture/recovery/journal-implementation.md
docs/architecture/recovery/persistence.md
docs/architecture/recovery/record-move.md
docs/contracts/backend-lifecycle.md
docs/contracts/mutations.md
docs/contracts/storage.md
docs/development/documentation-harness-plan.md
docs/development/plans/domain-foundation-design.md
docs/development/plans/recovery.md
docs/development/roadmap.md
docs/development/status.md
lib/include/folio/persistence/persistence.hpp
lib/src/persistence/internal/atomic_write.hpp
lib/src/persistence/persistence.cpp
server/CMakeLists.txt
server/include/codec/move_recovery.hpp
server/include/execution/command.hpp
server/include/execution/command_ir.hpp
server/include/execution/journal_instructions.hpp
server/include/execution/process.hpp
server/include/execution/request_coordinator.hpp
server/include/execution/resource.hpp
server/include/ipc/ipc_server.hpp
server/include/operations/write_instructions.hpp
server/include/operations/record_processes.hpp
server/include/recovery/journal.hpp
server/include/recovery/system.hpp
server/include/runtime/backend_states.hpp
server/include/storage/normal_repository.hpp
server/src/codec/move_recovery.cpp
server/src/execution/journal_instructions.cpp
server/src/execution/request_coordinator.cpp
server/src/ipc/ipc_server.cpp
server/src/operations/write_instructions.cpp
server/src/operations/record_processes.cpp
server/src/recovery/journal.cpp
server/src/recovery/system.cpp
server/src/runtime/backend_states.cpp
server/src/storage/normal_repository.cpp
tests/CMakeLists.txt
tests/application/concurrent_execution_test.cpp
tests/application/journal_execution_test.cpp
tests/application/move_recovery_test.cpp
tests/application/mutation_instructions_test.cpp
tests/persistence/persistence_test.cpp
tests/recovery/journal_test.cpp
```

## Multiple interrupted publications

The [obligation audit](backend-verification.md) demonstrated and corrected a mutual
progress block: two valid published Moves each encountered the other's duplicate source
during full graph validation. Under the existing exclusive Recovery Reservation, trusted
continuation obtains other Open Move contexts. NormalRepository validates canonical paths,
identity/type, writable compatibility, exact source/destination Revisions, original strict
base and re-encoded intended content before excluding those redundant sources from its
isolated candidate graph. No Catalog candidate containing unresolved duplicates is adopted.
Each selected Move still establishes its own durable receipt and independently validates
source removal. Conflicting/unknown pairs are not excluded. Full Refresh may remain blocked
after the first source removal; the next bounded attempt can progress the other Move, then
projection and explicit closures complete. Actual process exit followed by another fatal
continuation and restart is covered by the mixed-Move regression.
