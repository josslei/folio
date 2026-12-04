# Mutation and editing contracts

Phase 4.3a implements Normal Create/Update/Move, Directory Create/Rename,
immediate Todo status changes, and connection-owned Entry Edit Locks through
`BackendConnectionHandle`. Public inputs live in
`folio/application/mutation.hpp`; result/evidence contracts and
`MutationId` retain their Phase 4.2b ownership. The Backend implementation uses `server/src/operations/record_processes.cpp` for Composite ordering and
`server/src/operations/write_instructions.cpp` for native business validation. Query APIs, protocol version 1, bounded
complete-message transport and admission remain. One temporary write worker preserves
sequential writes while queries/Loads execute independently through RequestCoordinator.
See the [unified IPC protocol](ipc.md).

[Ownership and Composition](../domain/ownership.md), [Domain Commands](../domain/content.md)
and [business lifecycle](../domain/lifecycle.md) define evolving domain meaning.
Their [integration plan](../development/plans/domain-integration.md) preserves this
execution/locking/evidence contract. Embedded Commands and compound ownership
operations are not implemented by the existing Create/Update/Move APIs.

## Target execution and safe transition

[Command System](../architecture/command-system.md) is canonical for Processes,
Reservations, editing/revision separation and multi-effect results. DF implements
content-fingerprint Revision validation and separates editing ownership from
execution permission under the
[DF plan](../development/plans/domain-foundation.md). Exclusive editing remains
default policy; it is not universal mutation authorization. Every affected
full-replacement path validates Revision before weakening its previous blanket lock
check. Save business
semantics explicitly interpret candidate content; Repository persistence never
executes embedded Commands. Process business success/failure and each actual
authoritative effect must remain distinguishable; current single-Entry evidence
is not a complete future Process result model.

Concrete revision/result implementation decisions live in the
[DF Implementation Design](../development/plans/domain-foundation-design.md#4-revision-validation).
DF implements exact-file content fingerprints, mandatory full-save/Directory Rename
preconditions and current-state semantics for immediate status/Move unless the
caller supplies a revision. These are current API/wire fields.

The shared error reason vocabulary includes `DependenciesChanged`,
`InvalidReservation`, `RevisionConflict`, `OwnershipInvalid` and
`UnsupportedCreationIntent`. A Process whose protected dependency changes before
authoritative work returns `DependenciesChanged`. Nested, duplicate or otherwise
invalid Reservation requests return `InvalidReservation`. Managed Save rejects
invalid ownership syntax as `OwnershipInvalid`, Creation Intent that DF cannot
execute as `UnsupportedCreationIntent`, and unsupported removal/retargeting of an
established relationship as `OwnershipInvalid`. These are typed outcomes; parser
source ranges remain private diagnostics until the later semantic interaction
protocol is designed.

## Principles and invariants

Failure cause, authoritative outcome, evidence and confirmation are independent.
Preserve known facts and Draft content; no status alone authorizes replay. Check
current state and ownership before writes, then reuse the existing persistence and
Catalog synchronization path. Exact contracts and mappings follow below.

Repository replacement paths also enforce [Entry write eligibility](storage.md#entry-compatibility-and-version-domains).
Trusted mutation Instructions check the current Catalog read-only assessment before
filesystem work; Frontend claims cannot override it. A readable Entry with
unrecognized properties returns `EntryWriteProtected` with
`NotApplied` before persistence. Matching schema numbers do not bypass this check.

## Application request taxonomy

The [Command System](../architecture/command-system.md) is the accepted execution
contract.
Command is the execution concept; Access/Mutation describe behavior and may occur
within one Process. No additional general Operation or Action system is defined.
The current API/wire still groups Browse, Query, Directory Listing and Loads as
Access, and Create/Update/Move/status as Mutations; these are implemented names,
not a restriction on Command composition. Existing `OperationRequest` and callback
names need contextual review, not mechanical renaming.

A fresh query after reconnect may observe newer state. An authoritative change may
have happened despite a missing response; blind replay remains unsafe.

A `MutationId` identifies one mutation intention, independently of an Entry UUID
or Draft identity. The Frontend generates it before submission, associates it
with the request and confirmed result, and retains it with submission evidence
for future Recovery. Reconnection does not replace it; a genuinely new intention
gets a new ID. This stable logical identity does not imply a persistent Backend
receipt or automatic persistence of Frontend recovery information.

| Identifier | Meaning | Scope / current status |
|---|---|---|
| `MutationId` | One mutation intention across submission and future Recovery | Mutation Operations only; implemented strong type |
| `RequestId` | One IPC request/response exchange | Potentially any Application Operation; not implemented or required by current synchronous sequential exchanges |

Mutation IDs do not guarantee deduplication, idempotency, exactly-once execution,
or cross-restart status lookup. Concurrent requests or Push Events may motivate a
separate Request ID; one is not currently implemented.

## Mutation identity — Implemented

`MutationId` is defined with editing data and result contracts in
`folio/application/mutation.hpp`; its implementation is `lib/src/application/mutation.cpp`.
`MutationResponse<T>` and `NoMutationResponse` carry a `mutation_id` member.
The draft mutation-specific naming has been updated in tests and CMake without
changing UUID generation, result/evidence semantics, or any wire format. No
compatibility alias is retained for the earlier, unfinalized draft name; source
consumers of that draft must update their includes, type names, and members.

## Results and evidence

`MutationResult<T>` distinguishes a trustworthy `MutationResponse<T>` from the
Frontend's `NoMutationResponse` observation. A confirmed response contains the
echoed Mutation ID and either success data or `MutationFailure`. The latter
combines the existing `ApplicationError`, `AuthoritativeChangeStatus`, and
`MutationEvidence`. Backend-reported Unknown is a confirmed failure response;
connection loss without a trustworthy response is a separate alternative.

NotApplied means the requested change was not published; incidental temporary
artifacts may remain. Applied requires the operation's specified durability steps,
even if later Catalog synchronization fails. PartiallyApplied means confirmed
durable partial effects; Unknown retains known publication facts without claiming
durability. Success additionally requires necessary Application synchronization.

Evidence identifies the Entry, optional logical source/destination, and relevant
write/destination/source-removal observations. NotCompleted means that step did
not publish its change; Published does not confirm durability. Evidence describes
execution history, not current state. Future operations must specify applicable
steps/order and validate evidence combinations before returning them. No physical
locators, temporary filenames, Record contents, or Vault secrets belong here.

The Frontend generates a Mutation ID for one intention before submission. A
distinct intention gets a new ID; investigation after connection loss retains
the old ID. The shared confirmed-response decoder now validates the echoed ID; the exchange caller invalidates the connection on mismatch.
Local SubmissionState distinguishes NotSent, MayHaveBeenSent, admission Rejected,
and Accepted without a confirmed final result. Rejected is not a final execution
failure; it is represented by NoMutationResponse with the admission error, not a
fabricated MutationFailure. Accepted is session-only responsibility. These local
states are not encoded as Backend final responses.
Neither correlation nor content equivalence proves execution. There is no receipt,
deduplication, automatic retry, or exactly-once guarantee.

The [Reliability Contract Model](../architecture/recovery/reliability-contracts.md) provides
the responsibility semantics for future Recovery design; current result/evidence
contracts remain in force. Actual history, established evidence and participant
receipt differ. Runtime Process loss does not determine fulfillment, and no
durable Acceptance commitment across Backend crashes is established here.

For future Editor workflows, preserve buffers and evidence for failure/unconfirmed
results; current read-only Viewer retention is not durable draft protection. Applied confirms
persistence of the submitted intention, not necessarily subsequent buffer edits.
Notification dismissal, Draft deletion, and Recovery resolution are separate.
No outcome alone grants permission to retry or apply Recovery.

## Normal execution and field semantics — Implemented

Three logical property categories are explicit:

1. **Modification Context:** Frontend-supplied `TimestampContext modified`, shared
   by Update and Move; Create supplies both `created` and `modified`. The Backend
   preserves timestamp, timezone and optional location, without enforcing equality
   or monotonicity. This is not a revision token.
2. **Membership / Location:** Move manages Document/TODO `directory_id` and the
   corresponding Normal physical location. Directory Rename changes only the
   logical name; the UUID folder and member files remain fixed.
3. **Editable Content & Metadata:** Update supplies complete LogEditableFields, DocumentEditableFields
   or TodoEditableFields, excluding identity, creation, privacy, membership and locators.
   Backend loads the current authoritative Snapshot, applies those fields and
   Modification Context, then calls the existing full-file Repository Update.

Categories 2 and 3 are independent responsibilities; category 1 is shared context.
These are not three new persisted structures. Directory has no creation/modification
context in its persisted model; Directory Create/Rename do not invent one.

The Backend generates one Entry UUID for Create. Frontend-generated MutationId is
independent. Successful operations return the canonical Core metadata appropriate
to the Entry type. Full Editable Fields are not a patch API; immediate Todo status
changes read the current Snapshot and preserve every unrelated field. Frontend Move
and SetTodoStatus expose optional expected Revision overloads. Omitting it preserves
current-state semantics; supplying it requires exact equality under the final
Reservation and returns `RevisionConflict` without a silent retry.

Execution requires Ready, checks current Catalog existence/type/membership and
lock permission before writing, and uses current Catalog locators without UUID
discovery or implicit scanning. The same Catalog metadata validators are reused
before publication. Directory paths are fixed by kind/UUID and checked against
the Catalog locator. Repository serialization, atomic publication and matching
Coordinator callbacks remain the sole persistence/Catalog synchronization path;
Application does not update the Catalog a second time. A disagreement returns an
explicit error. No Full Refresh or automatic reconciliation is performed.

## Edit-lock ownership — Implemented

`acquire_edit(id)` checks Catalog readiness, Entry existence and connection-owned
editing rights entirely in memory. It returns empty success (`std::monostate`),
not a Snapshot; it does not read or verify the authoritative file. Same-owner
reacquisition succeeds without reloading. Another owner's lock returns
LockConflict. `release_edit(id)` is harmless if unlocked and explicitly rejects
another owner's lock.

Frontend workflows compose acquisition and existing typed Loads. Acquire then
Load is the safe editing workflow: acquiring ownership alone does not certify
that previously displayed content is current. A failed Load does not release the
lock; the Frontend explicitly releases ownership when abandoning editing, with
connection cleanup as fallback. Directories use the same ownership-only operation;
Directory metadata remains available through Browse/Directory Listing.

Acquisition and Load are separate requests. RequestCoordinator schedules concurrent
Access while preserving Edit Lock ownership and conflicting-operation ordering; see
[execution safety](ipc.md#execution-safety-and-bounds).

Full replacement Update requires the Revision captured by the caller's authoritative
Load or successful mutation response. Editor Saves additionally set the editor
policy flag and require their real Session's owned Edit Lock. Non-editor Update,
Move, Directory Rename and TODO status changes do not universally require that
lock. Move/status default to current-state patch semantics and optionally accept
a base Revision; Rename requires one. Validation occurs while holding the final
execution Reservation, before authoritative changes. A mismatch or missing
required token returns verified NotApplied/RevisionConflict; the Backend never
retries against a freshly loaded base. Keep the complete stale Draft and its base
for later reconciliation. Rename remains a display-name change, not relocation.

Revision is BLAKE2b-256 over a length-framed Type domain and exact authoritative
bytes, including retained readable extensions. It denotes state equality, not
chronological history, authorization or execution evidence; identical bytes may
produce the same token after intervening changes. Tokens are transmitted as
exactly 32 binary bytes on existing annotated Load and mutation envelopes. They
are neither Core Snapshot fields nor metadata-query projections and are not
persisted as schema counters or Index fields. Directory Load supplies its token.

Workers and their accepted executor actions share a private connection-lifetime
token. The lock registry holds weak ownership. Disconnect cannot expire ownership
while an accepted action still retains that token, so a queued owner Update remains
eligible under editing policy; competing Editors cannot bypass that ownership.
A non-editor change can still invalidate its base Revision. After the worker and accepted
work release the token, ownership expires; the next executor operation removes
expired entries. No cleanup request competes with a full or closed admission
queue. No worker accesses the lock registry, Catalog or Repository.

## Failure mappings and evidence — Implemented

| Boundary | Status | Evidence |
|---|---|---|
| Execution prerequisite rejection | NotApplied | Applicable steps NotAttempted |
| Atomic write fails before publication | NotApplied | WriteEntry NotCompleted |
| Publication known, durability unconfirmed | Unknown | WriteEntry Published |
| Required write durability confirmed, artifact cleanup or Catalog synchronization fails | Applied | WriteEntry DurabilityConfirmed |
| Move destination durable, source removal does not publish | PartiallyApplied | Destination DurabilityConfirmed; source NotCompleted/NotAttempted |
| Move destination durable, source removal published but sync fails | Unknown | Destination DurabilityConfirmed; source Published |
| Both Move steps durable, Catalog synchronization fails | Applied | Both steps DurabilityConfirmed |
| Transport/protocol failure without final confirmation | NoMutationResponse | Original MutationId and local SubmissionState, never fabricated NotApplied |

Storage adds internal per-step observations to RepositoryMutationError; I/O retains
`durability_confirmed` separately from `replacement_completed`. The latter still
means publication only. This records completed destination sync even if subsequent
temporary-link cleanup fails, without changing the atomic algorithm. Unexpected
writer exceptions remain uncertain. Failure cause and these execution facts are
independent; error codes alone never determine persistence status.

Production Directory Create publishes its complete owned folder as WriteEntry.
Metadata publication inside staging is not an applied logical Entry. Standalone
native callers retain their explicit protection policy; canonical partial folders
without justified context require resolution. A same-location Move remains
a no-op and does not apply modified; callback failure then reports no new write.

Durability means the existing operation's implemented synchronization boundary,
not a new whole-filesystem transaction or power-loss proof. Protected Directory
Create now confirms bootstrap ancestor links; standalone legacy native creation
retains its caller-owned policy. POSIX Move syncs source removal; Windows
currently does not establish equivalent removal durability. On Windows an otherwise
completed location-changing Move reports confirmed Unknown with durable destination
and published source removal, rather than claiming fully durable success. Stronger
Windows guarantees and native verification remain deferred.

Post-publication failures retain the original cause and mark the Coordinator
Inconsistent through existing callbacks, blocking Index publication and clean
Marker removal. Missing final delivery does not cancel accepted work. Oversized
Mutation final encoding closes that exchange without replacing its result with
an uncorrelated error or asserting NotApplied; it does not terminate the Backend.
Evidence is historical; it authorizes neither replay nor filesystem repair.
Session Marker/Index remain derived-state recovery mechanisms, not mutation receipts.

## Record Move composition

The [implemented Move design](../development/plans/domain-foundation-design.md#meaningful-composite-existing-record-move)
separates destination publication, source removal and Catalog synchronization as
trusted instructions in one complete Reservation. Execution-time native checks,
Revision policy, ordered two-step evidence and public results remain unchanged.
The Process retains one cumulative Move effect, including ordinary/fatal failures
between instructions. Abandoned changed work notifies CatalogCoordinator before
protection is released. No Journal Ticket or business Recovery is established.

## Traceable follow-up work

| ID | Status | Missing capability, reason, and revisit point |
|---|---|---|
| MUT-01 | Open design / deferred verification | Current Normal operations use the documented existing sync boundaries. Stronger bootstrap-ancestor and Windows source-removal durability require platform/Recovery review; Windows native runtime is unverified. |
| MUT-02 | Implemented for current Normal operations | Per-step Repository evidence and I/O destination durability distinguish publication, durable writes and cleanup failure. Extend and approve evidence when new compound/Trash/Vault operations are designed; empty-folder reconciliation remains Recovery work. |
| MUT-03 | Open design | Persistent Mutation Receipts and cross-restart Mutation status lookup are absent. Both require a crash-consistent persistence design; revisit with Recovery before promising history or lookup. |
| MUT-04 | Open design | Mutation deduplication and idempotency are absent and need mutation-specific safety rules before replay is considered. |
| MUT-05 | Open design | Separate `RequestId` is not implemented because present exchanges are sequential; reconsider with concurrent requests or Push Event protocol design. |
| MUT-06 | Foundation implemented; advanced handling deferred | DF supplies exact-content Revision tokens and protected rejection of stale full replacements, then relaxes universal Edit Lock checks. NA/NR-Draft retain stale-buffer/draft presentation and reconciliation; richer dependency validation remains operation-specific. Edit Locks do not prove offline drafts conflict-free. |
| MUT-07 | Deferred implementation | Shared persistent Draft Recovery and correlation using `MutationId` are not implemented. They require retained submission evidence and distinct buffer restoration/application contracts; revisit in NA/NR-Draft under the [Work Package roadmap](../development/roadmap.md). |
| MUT-08 | Deferred implementation / security review | Vault-safe Draft and evidence persistence requires encryption and visibility review in VE/VR; do not persist sensitive content in plaintext. |
| MUT-09 | Deferred implementation / further design | Compound Move recovery and Delete/Trash semantics require explicit partial-failure resolution in their respective design phases. |
| MUT-10 | Deferred implementation | Frontend reconnection and concrete notifications are assigned to NA/NR-Draft (remaining Phase 4.4b work); preserve drafts and do not replay unknown outcomes. |
| MUT-11 | Not Guaranteed | Exactly-once execution, safe automatic replay of Unknown mutations, and proof of execution from MutationId alone are not provided. Correlation is not a receipt; reconsider only with mutation-specific safety evidence and justified persistence mechanisms. |
| MUT-12 | Implemented for current Normal operations | Concrete payloads, correlated final results and dispatch are implemented in 4.3a through the existing protocol/queue. Unsupported or malformed wire tags are rejected before acceptance; no fake handler or speculative Delete/Trash payload exists. |
| MUT-13 | Confirmed pre-v1.0 policy; release compatibility guarantees deferred | All schema versions remain 1 before v1.0 under the [Storage policy](storage.md#pre-v10-refactor-policy), without negotiation or a separate Mutation version. DF needs no existing-Dataset migration implementation; review release compatibility promises in RL. Version-domain independence and field/write-protection safeguards remain. |

## Public arguments and wire requests

Public mutation methods take explicit Entry identity, destination, timestamps,
and descriptive `LogEditableFields`, `DocumentEditableFields`, or
`TodoEditableFields` values. Create takes editable fields and Frontend-supplied
creation/modification contexts (plus initial membership for Document/TODO).
Directory creation takes kind/name; rename takes Entry identity/new name.
Operation-specific request structs belong to the implementation-facing IPC
namespace in `application_protocol.hpp`; they are not public argument bundles.
The wire field ordering and execution semantics are unchanged.

## Overloaded public operations

Create and Update use overloaded `create()` and `update()` methods: editable-field
types select the Record contract and typed metadata result. Directory creation
uses its kind/name overload. The unified `move()` accepts Entry UUID, optional
destination Directory UUID (absent means Root), and Modification Context; the
Backend resolves the current Record type and validates membership compatibility.
Move returns `core::RecordMetadata`. Typed Repository handlers and their existing
persistence/evidence rules remain in place. No typed Entry IDs are introduced.


## Application orchestration boundary — reviewed

D35 removes the general Access/Mutation Orchestrators. Typed trusted instruction
implementations borrow Repository and CatalogCoordinator. They enforce readiness,
Revision, Ownership, editing authorization and current-placement requirements,
construct authoritative Snapshots and select matching Coordinator callbacks.
Composite Command IR owns compound business ordering. Native Repository capabilities
retain layout, compatibility, identity, persistence and receipt invariants.

BackendContext explicitly owns EditLocks. Its synchronized weak Session registry
provides editing authorization across Processes; Reservations provide execution-time
resource protection. Session cleanup performs no Storage I/O or durable closure.
Accepted actions retain Sessions after disconnect. Late cleanup uses a weak registry
reference and is inert after finalization. Observers enqueue notifications only.

Save/Create keep cohesive guarded writes: native validation invokes the existing
WriteProtection callback before authoritative effects. Operation-specific
EntryWriteResponsibility owns envelope/Ticket establishment and explicit retirement
and closure. Move remains composed publication, removal and synchronization in IR.
The matching Repository/Coordinator callback is the single managed Catalog update
path; no instruction performs a second projection update.

## Operation terminology

Access Operations are Browse, Metadata Query, Directory Listing and Entry Loading.
Mutation Operations and editing-control requests retain their existing public wire
representations. Internal access handlers return typed Results rather than passing
through OperationResponse. Public response construction stays at the Command boundary.
No Vault behavior or replacement general operation layer is introduced.

## Concurrent execution and editing control

RequestCoordinator's unified Reservations protect authoritative access across
persistence, Catalog synchronization and failure handling. Queries retain immutable
views; Loads reserve Read access; writes reserve all applicable resources and the
temporary WriterPermit together. The write worker remains serialized, without
implying compound atomicity or permanent single-writer architecture.

EditLocks retains the weak, Session-owned editing registry behind its
short mutex. The old active-mutation protection map has been removed; execution
resources belong to RequestCoordinator. Editing acquisition is independent of a
write Reservation and retains its existing exclusive-owner policy. Accepted
captures keep ownership alive after disconnect. Connection workers access neither
Storage nor the registry. See [IPC execution safety](ipc.md#execution-safety-and-bounds)
for scheduling, waiting, fairness, bounds and draining.

### Checked persistence preconditions

Save/Create composition can perform early validation, but the trusted persistence
instruction independently checks its actual candidate under the final Reservation.
Its resource plan derives candidate target reads, Entry/Placement/Ownership access
and the current owner read. Exact-content Revision and authoritative owner/declaration
resolution are rechecked immediately before persistence. No constructible authorization
aggregate or reusable proof can waive those checks. Typed native handlers and Instruction Contract callables are trusted implementation interfaces; Command authors
execute typed IR instructions instead.

## Record Move durable responsibility

[Move Recovery](../architecture/recovery/record-move.md) now establishes required
durable context before nontrivial production placement changes. Genuine no-op Move
needs no Ticket. Existing result meanings and IPC are unchanged: NotApplied describes
that attempt's authoritative publication, and does not discharge an independently
established durable completion responsibility. Closure failure after authoritative
and Catalog completion retains Applied/evidence. Recovery confirms current durable
conditions without rewriting an earlier response or proving historical success.
No public receipt/deduplication/retry authority is added. Missing Journal protection
(including current Windows limitations) rejects dependent Move effects.

## Record Save and Create durable responsibilities

[Save/Create Recovery](../architecture/recovery/record-write.md) protects intended
content and authorized context before dependent authoritative effects. Save
retains its exact Revision base; Create continues its original allocated identity.
A self-contained envelope can establish responsibility before Journal association;
ordinary failure and NotApplied do not discharge it. Explicit closure follows
confirmed authoritative completion and Catalog reconciliation. Redundant envelopes
are durably retired before closure, with validated authoritative bytes providing
continuation protection across that interval. Conflicts remain protected and
restricted; neither missing confirmation nor current equality proves an earlier
historical outcome. Frontend draft/submission retention and IPC remain unchanged.

## Backend Directory protection and continuation

[Directory Recovery](../architecture/recovery/directory.md) owns the concrete Create
activation and owned-folder publication protocol. Production Create requires
Process-owned Journal evidence and durable exact-metadata envelope protection
before physical effects. Complete-folder publication is its authoritative
WriteEntry step; staging metadata alone is NotApplied. Native and automatic
continuation share Repository validation and the managed Catalog path. Rename
retains existing Revision, Edit Lock and weak replacement semantics without a
new durable completion obligation or stale-intent replay.
