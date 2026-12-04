# DF implementation design — accepted DF baseline

**Implementation state:** DF was formally accepted on 2026-11-27 under the accepted
Command architecture, concrete design, scope and seven increments, including the
unified declaration, structured IR, scheduling-progress, instruction-outcome and
consistency corrections below and the targeted final corrections. Confirmed audit
defects are closed; DF-AUD-008 remains a deferred performance observation. Actual
coverage and verification remain in [status](../status.md). Requirements remain in the
[Command contract](../../architecture/command-system.md) and domain specifications.
The [DF plan](domain-foundation.md) owns scope/sequence; the
[completion record](../reports/df-completion.md) records acceptance, review closure
and verification. This document owns the current structured-IR design. C++ sketches show the accepted shape; the
linked headers and sources are the current signatures.

## 1. Command values and module disposition

### Typed IR

Use ordinary structs, `std::variant`, typed result traits and explicit visitors.
Keep portable request arguments/results under `lib/include/folio/application/`;
the single executable Command variant and Process machinery are Backend-private.
Frontends construct typed business values and encode them directly. Backend decode
adapts existing wire values into the variant without textual translation or an
independent translation service. Backend-originated callers construct it directly.

Illustrative normalized values:

```cpp
// Shared application values; editing/session context is deliberately separate.
struct Revision {
  std::array<std::byte, 32> fingerprint;
  bool operator==(const Revision&) const = default;
};
struct MoveRecord {
  core::Id id;
  std::optional<core::Id> destination;
  core::TimestampContext modified;
  std::optional<Revision> expected; // omitted means current-state Move
};
struct SaveDocument {
  core::Id id;
  DocumentEditableFields fields;
  core::TimestampContext modified;
  Revision expected;               // mandatory for full replacement
};
template<class Snapshot> struct Loaded {
  Snapshot snapshot;
  Revision revision;
};
template<class Metadata> struct Written {
  Metadata metadata;
  Revision revision;
};

// Backend-private logical instructions; none carries a trusted caller locator.
struct InspectPlacement { core::Id id; };
struct PublishRecordDestination {
  core::Id id;
  core::RecordType type;
  std::optional<core::Id> source, destination;
  core::TimestampContext modified;
  Revision inspected_revision;
};
using Command = std::variant<Browse, QueryRecords, ListDirectories,
  LoadLog, LoadDocument, LoadTodo, LoadDirectory,
  CreateLog, CreateDocument, CreateTodo, SaveLog, SaveDocument, SaveTodo,
  MoveRecord, CreateDirectory, RenameDirectory, SetTodoStatus,
  AcquireEdit, ReleaseEdit, CheckConsistency, Refresh,
  InspectPlacement, PublishRecordDestination, RemoveMovedSource, SynchronizeMovedRecord>;

template<class C> struct CommandTraits; // result type + minimum resource function
```

Types omitted from sketches follow existing field semantics. `LoadDirectory`
exposes an existing Repository read for revision-safe directory editing; it is
not a new domain capability. Shared business value structs are not a second IR
or a runtime hierarchy. Wire decoders admit only supported public alternatives;
private instructions such as PublishRecordDestination cannot be submitted through a generic
wire tag. There is no dynamic registration, virtual Command base or generic
executable closure accepted from clients. Commands are owning values; requests
cannot retain spans into decoded transient buffers.

A top-level public Command that needs composition normalizes to a Composite
`CommandProgram`; a single instruction normalizes to a one-node program. Internal
leaf instructions belong to the same variant/traits/checked execution path; do not
add separate public handlers duplicating business meaning. The initial instruction
inventory follows existing requests and the implemented Move capabilities below,
not a hypothetical complete instruction set. Normalized Backend Create values
include a Backend-allocated UUID generated once by the request/process factory
before their Lock Request (external Root Create arguments do not supply it).
Their minimum resource function therefore knows the exact Entry identity. Rejected
admission may leave an unused generated UUID, never an authoritative file.

### Implemented files and components

Paths below now exist with matching `src/`
implementations under existing targets; no additional library/target is required.

| Location/component | Disposition |
| --- | --- |
| `lib/include/folio/application/mutation.hpp`, `revision.hpp`, existing shared request headers | Small portable argument/result/token values; preserve existing query/maintenance/mutation owners where useful instead of moving all declarations |
| `server/include/execution/command.hpp` | Backend Command variant, typed result/resource contracts and explicit dispatch declarations |
| `server/include/execution/command_ir.hpp` | Immutable structured Command IR, Builder, typed local references and Process-local value store |
| `server/include/execution/process.hpp` | Generic IR interpreter, ExecutionContext, checked Instruction execution, Reservation and retained Process state |
| RequestCoordinator, same files | Evolve into the single Process admission/scheduling owner; keep its name through DF to limit churn. Replace lane/one-Entry Plan with Process state and resource requests. Do not add a second Planner or Coordinator |
| ExecutionPool | Retain bounded worker plumbing. Dispatch ready continuation segments rather than whole request callbacks |
| Typed access Instructions | D35 removes the AccessOrchestrator object; typed Results use an explicit immutable Catalog capture and reserved authoritative reads |
| Typed mutation Instructions and EditLocks | D35 removes MutationOrchestrator dispatch; typed write/move helpers enforce contracts, while Backend-owned EditLocks owns weak Session authorization |
| `server/include/operations/record_processes.hpp` | Built-in typed Instruction Contracts and structured Move/Save/Create Command definitions in the existing operations responsibility group |
| Repository/Coordinator/Maintenance | Retain actual persistence, synchronized publication/readiness and construction/rebuild ownership respectively; extend results/scan inputs for revisions and ownership |
| `lib/include/folio/content/semantic_parser.hpp` | Shared side-effect-free parsing values/API; implementation hides Markdown library |
| Existing IPC/Frontend/runtime files | Adapt codecs/call signatures and lifecycle captures; retain one outstanding request, independent Push/ACK and async Frontend completion |

Remove the obsolete general Operation taxonomy, lane-based permission inference,
one-Entry reservation representation and duplicate request routing as their
replacements become active. Keep established narrow `OperationRequest`, MutationId,
MutationEvidence, Navigation Action and Action History meanings. No source path or
public signature is changed outside this design.

## 2. Structured Command IR and execution

### Principal interfaces

Command IR is the executable business representation. An immutable
`CommandProgram<R>` owns local regions and nodes. A Builder emits typed
`ValueRef<T>` handles for slots, pure computations, Instructions, Conditionals,
Resource Scopes, bounded loops, Composite calls and Return/Recovery. Slot and block
indices are local implementation references, not identities. The current evaluator
is a generic interpreter implemented with C++20 coroutines: its frame persists
across Resource waits, while all business control and dependencies remain in IR.

```cpp
template<class R> class CommandProgram;
template<class T> class ValueRef;

template<class R> class CommandBuilder {
public:
  template<Instruction I>
  ValueRef<InstructionResult<ValueOf<I>>> execute(ValueRef<I>);
  template<class T, class... A, class F>
  ValueRef<T> compute(F, ValueRef<A>...);
  template<class T, class Then, class Else>
  ValueRef<T> if_(ValueRef<bool>, Then, Else);
  template<class R, class Body>
  ValueRef<R> scope_for(ValueRef<Instruction>, Body);
  template<class State, class R, class Body>
  ValueRef<R> bounded_loop(unsigned, ValueRef<State>, Body);
  void return_value(ValueRef<R>);
  CommandProgram<R> finish();
};
```

Builder callbacks construct IR before execution. Runtime computations receive
explicit typed values and may use trusted C++ captures; no authoritative service
access is supplied by the Builder. Handler entry points and contract callables
are private, with explicit test-only access. Native C++ sandboxing is not a goal. Instruction nodes
are resolved by the trusted `InstructionContracts`; each execution replans the
actual typed instruction and verifies live Reservation identity, coverage, purpose,
context, step budget and effect budget. `PersistMutation` carries only the actual
mutation candidate. Its trusted handler derives and validates target/type, exact
Revision, Ownership state and the authoritative owner under the final Reservation.
No authorization aggregate or reusable validation token is accepted.

The Process-local `ValueStore` owns intermediate values. Constants and callbacks
are not consumed from shared IR. Each computation evaluates a private callable
copy; mutable captures are not a substitute for explicit loop state. Returns and
result extraction preserve their input values. Lexical slot ownership rejects
sibling/child escapes, while each built Composite call has its own slots. Builder references are
checked for originating program and structure; runtime type checks turn malformed
unreachable slots into fatal implementation failures. Slots, blocks, call depth,
nodes, steps and effects are bounded. A single instruction normalizes to one
Instruction node plus Return; a free instruction bypasses Reservation acquisition
through the checked free path.

### Suspension and failure handling

A Resource Scope evaluates its typed request from prior IR values, registers one
all-or-none Lock Request and suspends without holding a Worker. Resume continues the
same Process body under the granted Reservation. Scope exit, ordinary error and
fatal unwinding release the complete grant. Nested/expanded acquisition is rejected.
Conflicting requests keep queue age; a scheduler-only conflict intent derived from
the decoded Command prevents later work overtaking discovery before the final
Reservation exists.

Instruction outcomes contain the typed success/error and read-only authoritative
effect evidence. Recovery nodes may handle ordinary `ApplicationError`; exceptions,
confirmed invariant defects and unexpected unclassified execution failures bypass
Recovery and reach the runtime's fatal boundary. Errors never erase already-recorded
effects. Accepted suspension remains owned by RequestCoordinator until completion
or fatal unwind, independent of Frontend disconnect.

### Meaningful Composite: existing Record Move

Move's production composition is implemented in
[`record_processes.cpp`](../../../server/src/operations/record_processes.cpp), with
trusted types in [`command.hpp`](../../../server/include/execution/command.hpp).
The former `RelocateRecord` and native `move_document`/`move_todo` compound APIs
are removed. Public Move arguments, responses and IPC are unchanged.

```text
MoveCommand Composite
  InspectPlacement under Entry Read
  acquire full Move Reservation
    InspectPlacement again; rediscover changed placement (maximum three attempts)
    check optional caller Revision
    InspectMoveProtection; nontrivial Move: OpenJournalTicket (required success)
    PublishRecordDestination with durable Ticket association -> PublishedMove
    RemoveMovedSource(PublishedMove)
    SynchronizeMovedRecord(PublishedMove) -> NormalMutationResponse
    business success: CloseJournalTicket (required success)
  release Reservation
```

All three mutation instructions require Entry Write, source/destination Placement
Write, applicable Directory Entry Read, Ownership Read and WriterPermit Write.
Each is planned and checked immediately before execution. Reinspection may use
Write to satisfy Read. Rediscovery occurs only before publication; no failed or
uncertain persistence step is retried. Current-state Move accepts the revalidated
content Revision; caller `expected` requires strict equality. These instructions
retain existing non-editor authorization semantics: an Edit Lock is not universally
required. No additional authorization token or resource system is introduced.

`PublishRecordDestination` independently checks Ready, Catalog existence/type,
read-only state, destination kind/existence, current locator, authoritative metadata,
source membership and exact inspected Revision. Candidate context validation is
preserved even for no-op Move. NormalRepository independently enforces source
identity, write eligibility/unknown-field protection, encoding, path safety and
no-overwrite publication. Same-location Move preserves modified and performs no
Entry write. Inspect/Composite validation cannot waive these native checks.

`typed publish_move helper` owns business validation, not compound
ordering. NormalRepository exposes `publish_document_destination`,
`publish_todo_destination`, `remove_published_source` and
`synchronize_published_record`. Publication returns a copyable `PublishedRecord`
receipt sharing private runtime progress, source/destination paths, the saved
Snapshot, Revision and cumulative persistence observations. It is evidence of
actual publication (or a verified no-op), not preparation or authorization.
No raw path mutation instruction is exposed. The receipt is Repository-bound;
removal/synchronization enforce ordering, reject consumed/failed receipts and
share progress across copies. Callers must exclude external filesystem mutation
through the complete sequence, as before. There are no durable actions on cleanup.

`PublishedMove` adds a private runtime identity for checked continuation. It is
created by the trusted adapter; IR constants cannot contain it or its dependent
instructions. The Process records one authoritative effect before publication.
Remove/synchronize find and update that same effect only in the originating
Process and original Reservation generation. Reacquisition, another Process or
insufficient resources cannot authorize continuation. Receipt references may
survive runtime scopes but confer no later execution permission. Separate Move
executions create independent receipts/effects; there is no general registry or
effect framework.

Destination durability is confirmed before removal. Destination failure ends
composition with the original cause and publication/durability observations;
source failure retains durable destination and NotCompleted/Published/Unknown
source evidence. Only synchronization publishes metadata through the existing
Coordinator callback, after source removal. Both durable steps with a Catalog
failure remain Applied; a durable destination alone is PartiallyApplied; published
but unconfirmed effects remain Unknown. Windows retains its published-but-unconfirmed
source-removal limitation. No-op callback failure still reports no new write.

If a scope ends between instructions (ordinary IR failure, budget exhaustion or
fatal service signal), its runtime cleanup notifies the existing Coordinator
before releasing the Reservation. It never removes files, retries, rolls back or
performs Journal actions. Incomplete changed work marks Catalog Inconsistent;
original causes and retained effects survive. Fatal native failures preserve the
existing InvariantError/persistence evidence path. Move final delivery uses the
one retained Move effect if IR failure bypassed normal result construction.
Authoritative effects remain separate from Journal evidence; IPC is unchanged.

Repository still owns native source loading/identity and compatibility checks,
Entry encoding, safe locator resolution, atomic publication, durable source removal,
metadata projection and callback error classification, plus existing Save/Create,
Directory, discovery and scan capabilities. It no longer owns compound Move business
ordering. D35 resolves REC-REPOSITORY-01 by retaining Repository; this refactor
does not authorize broader restructuring.

The [Move Recovery integration](../../architecture/recovery/record-move.md) now
composes durable intent before publication and explicit closure after authoritative
and Catalog completion, with business-owned continuation and automatic dispatch.
It reconstructs a receipt from validated persistent state; the vanished runtime
receipt is never reused. Other REC-BUSINESS-01 workflows remain deferred. The
capability decomposition and its tests alone do not establish RC satisfaction.

The production Save IR parses the candidate before exclusive protection, then loads
current content and Ownership facts under its final Resource Scope, revalidates the
expected Revision and authoritative owner declaration, applies the shared Ownership
resolver, rejects unsupported changes and invokes a persistence instruction that independently revalidates its actual
candidate and authoritative dependencies. Unsupported creation or Ownership changes return before authoritative
writing.

### Submission and retention

```cpp
// On decoded IPC work; typed adapters preserve existing final-response handling.
auto program = make_command(CommandSubmission{Command{move_value},
                                              real_context});
auto admitted = coordinator.submit(/* scheduling plan */, real_context,
                                   std::move(program), ipc_completion);
// Send Accepted only after retention succeeds. Final delivery is separate.

// Explicit Backend caller, no fabricated editing ownership:
auto internal_program = make_command(
    CommandSubmission{Command{query_value}, {}});
auto internal = coordinator.submit(/* scheduling plan */, {},
                                   std::move(internal_program), internal_completion);
```

Accepted work survives disconnect; context/encoder captures remain retained through
completion. Last-Frontend disappearance closes new admission and drains all accepted
Processes, including sessionless ones and resource waiters. Already accepted
Processes may issue their subsequent Reservations while draining. Do not close the
internal reservation loop when closing external submission. No autonomous producer
or new daemon lifetime is introduced. Edit instructions reject a missing real
Session; ordinary authorized Normal business instructions do not require one.

## 3. Resources and scheduling algorithm

### Small concrete resource set

```cpp
enum class AccessMode { Read, Write };
struct EntryResource { core::Id id; }; // Record or Directory identity
struct PlacementResource {
  core::RecordType type;
  std::optional<core::Id> directory;    // absent = physical Type root
};
struct OwnershipResource {};           // graph structural conditions
struct WriterPermit {};                // temporary global writer/Maintenance gate
using ResourceKey = std::variant<EntryResource, PlacementResource,
                                 OwnershipResource, WriterPermit>;
struct Requirement { ResourceKey key; AccessMode mode; };
using ResourceSet = std::vector<Requirement>;
```

Identical keys conflict for Read/Write or Write/Write, not Read/Read. Different
keys do not conflict. Normalize duplicate keys to the stronger mode and stable
ordering, reject unknown/invalid combinations before queuing. No ancestor-range
locks, arbitrary path strings, Catalog-view locks or Edit Lock resources are added.
`OwnershipResource` is deliberately coarse: tree validation/Root insertion needs
a coherent relation set. Finer ownership scopes wait for concrete DO needs.

| Instruction / workflow phase | Minimum protected resources |
| --- | --- |
| Browse/Query/ListDirectories | None; capture synchronized immutable view/readiness; no Record-body I/O |
| Load Record / InspectPlacement | Entry Read; resolve current locator and read the exact authoritative file within it |
| LoadDirectory | Directory Entry Read, exact UUID metadata path |
| Root Record Create | Allocated Entry Write, destination Placement Write, destination Directory Entry Read if applicable, Ownership Write, WriterPermit Write |
| Directory Create | Allocated Directory Entry Write, Type-root Placement Write, WriterPermit Write; Directory is not an ownership node |
| Full Save existing Record | Entry Write, owning Record Entry Read when non-root, Ownership Read, WriterPermit Write; supported Save cannot alter membership or established ownership edges |
| PublishRecordDestination / RemoveMovedSource / SynchronizeMovedRecord (one scope) | Record Entry Write, source/destination Placement Write, source/destination Directory Entry Read when present, Ownership Read, WriterPermit Write |
| SetTodoStatus | TODO Entry Write, WriterPermit Write; current-state patch, no ownership change |
| RenameDirectory | Directory Entry Write, WriterPermit Write; no member-entry locks for a display-name-only rename |
| Acquire/Release Edit | Short registry mutex and real Session policy checks; no long-lived execution resource grant |
| Check / scoped or full Refresh | WriterPermit Write, Ownership Write; coarse maintenance mutual exclusion and writer exclusion. Immutable queries and protected Loads continue |

Create allocates its UUID **before** its request; availability is rechecked under
protection. Root `PlacementResource` distinguishes physical organization from Folio
Root ownership. Path construction remains private, fixed by the existing layout.
Move's Directory reads conservatively protect metadata validation; they do not lock
every member. Existing maximum file/message sizes still apply.

WriterPermit is injected/verified by runtime resource contracts for every persistence
instruction and Maintenance; callers cannot omit it by supplying smaller sets.
It is acquired atomically with every other requirement, never taken later by a
worker mutex or separate queue. A waiting writer holds no Entry/Placement/graph
resource. Keep the existing dedicated one-worker write pool as dispatch capacity,
not an additional blocking dependency. A continuation holding WriterPermit dispatches
there; query/Load/discovery segments use bounded Access workers. Grant only when
the appropriate worker slot is available. Later parallel writers remove this
implementation requirement only after the already-recorded design gates.

### Scheduling and fairness

One Coordinator mutex protects Process states, pending requests, grant records and
worker-slot counters. One coordinator loop owns selection. Per Process:
`Ready → Running → Waiting → Running → … → Completed`; a grant is an orthogonal
optional scope, not an entire Process state. Resource-request slots are exactly
None/Pending/Granted. Release clears Granted before another request is registered.
No worker runs concurrently with itself, including completion/exception cleanup.

For each waiting request in enqueue order:

1. Reject invalid slot use or unmet structural permission requirements without a grant.
2. Require compatibility with every existing grant.
3. Ordinary requests cannot overtake an older conflicting eligible request. A
   pending Refresh is a scheduling barrier: it precedes all ungranted ordinary
   writers, including older ones. Those deferred writers do not block Refresh.
   Multiple Refreshes retain queue order; active grants are never preempted.
4. Require appropriate bounded worker capacity; for writes recheck Catalog Ready
   and fatal safety immediately before granting. Readiness is instruction-specific:
   ordinary authoritative mutations require Ready; recovery-capable Refresh does
   not and may obtain WriterPermit when Inconsistent. Closing external admission
   during drain does not prevent accepted internal progress.
5. Install the complete grant and schedule resumption atomically with its state
   transition; resume outside locks. On release/completion, wake selection.

Unrelated compatible requests can pass blocked requests. Conflict ordering can
create deliberate convoying through overlapping resource sets; this conservative
trade-off avoids starvation without inventing priorities. It does not promise
bounded completion under hung holders. CONS-03 remains the separate general
priority review; pending Refresh keeps the existing writer-deferral rule. New
write requests cannot jump a pending Refresh, even if it is waiting on an existing
grant. Checks/Refresh sharing retains per-scope/pending-execution behavior, not
general Command deduplication.

Admission capacity continues to count every accepted ticket until final completion,
including waiters and shared-maintenance subscribers. Reserve bounded bookkeeping
before Accepted: one pending request and one completion slot per Process, at most
32 normalized resource requirements, depth 16, and at most 64 authoritative-effect
A Process is limited to 256 checked instruction/reservation steps;
reject budget exhaustion **before** the next step with existing effects retained.
These are initial internal limits, not new user configuration options. Payloads and
retained values remain charged to existing IPC/operation byte budgets; internal
submissions receive the same limits and cannot use arbitrary unbounded closures.
Do not impose a new aggregate RAM guarantee beyond those explicit bounds. Arbitrary
C++ loops before the next checked step still have the existing hang limitation.

## 4. Revision validation

### Representation and lifecycle

Use a 32-byte unkeyed BLAKE2b content fingerprint via the existing libsodium
`crypto_generichash` facility, after existing initialization. Hash a fixed
`folio-entry-revision-v1` domain prefix, Entry Type discriminator and **the exact
persisted file bytes**, with length framing. Use one implementation for records
and Directory metadata. This reuses the existing dependency; it is not encryption,
an authentication token, a mutation identity or a chronological version counter.
[Libsodium's API](https://doc.libsodium.org/hashing/generic_hashing) supports fixed-size
fingerprints; no new cryptographic primitive is implemented by Folio.

Compute during the same bounded read used to decode the Snapshot, including
front matter/unknown fields/line endings. Do not hash a reserialized Snapshot;
that could discard information. Persist no revision field and no revision ledger.
No clocks, revision-counter recovery, epoch reset or dataset migration is needed.
A byte-identical reversion has the same token: this validates state equality, not
proof that no intervening operation occurred. Readability-only whitespace changes
cause conservative conflicts. These trade-offs are appropriate for DF full-save
protection; future business history must not infer chronology from the token.

Revision travels as an opaque fixed-length binary field in shared `Loaded<T>`
results, full Save requests and successful write results. Malformed lengths reject
before admission. Frontend buffers retain the revision of their loaded base, not
one obtained from a later Push. A successful save supplies the revision of the
bytes actually written; capture it from the encoded write input rather than a
second unprotected read. Same-location no-op returns the unchanged revision.
Published/uncertain failures may expose observed new revision as evidence, never
as confirmation of durable success. No general Lookup-by-revision API is added. Revision tokens are Normal-only
in DF and must not be logged/broadcast in Push. VE must review token visibility
and equality leakage before applying this representation to protected content.

Revision is Application/Repository read evidence, not universal Core business data
or indexed public Metadata. Add a private `ReadEntry<T> { snapshot, revision,
compatibility }` Repository result envelope; preserve Core Snapshot separation.
Catalog metadata listing remains body-free and need not compute fresh revisions.
Directory editors explicitly LoadDirectory for a base token before Rename.
Index need not store revision tokens; Refresh/restart does not invalidate equal
byte tokens or convert them into permission to overwrite.

### Validation boundaries

| Command | Required validation while holding its final grant |
| --- | --- |
| Full Save Log/Document/TODO | Mandatory expected Revision; read/decode current file and compare; verify identity, compatibility, unchanged membership and permitted unchanged ownership declarations, then apply full editable fields and persist |
| RenameDirectory | Mandatory expected Revision obtained from LoadDirectory; compare exact metadata file before changing name |
| SetTodoStatus | Current-state instruction loads under Entry Write and preserves unrelated fields; optional expected Revision enables caller-specific compare-and-set, otherwise intentional last requested state applies to current data |
| Move | Current-state semantics by default, optional caller expected Revision; after discovery compare source/Type and preserve newly loaded unrelated content; final Relocate verifies the freshly inspected revision under the same grant |
| Create | No existing revision; new UUID/path absence and permitted Root placement are validated under the grant |
| Acquire/Release Edit | Real session/editing policy only; does not assert a content revision or filesystem freshness |
| Refresh/Check | Never executes or rewrites content; no stale-save bypass |

Hash and parse the same read; preserve Repository's existing safe-path/identity/
compatibility checks before replacement. Keep resource protection through persistence,
matching callbacks and effect capture. An independent external writer is not covered
by Backend Reservations: re-reading detects edits completed before validation, but
no check/hash can make atomic replace a filesystem compare-and-swap against an
uncooperative external writer. Preserve the existing exclusion of external writes
during managed operations; no universal cross-program lost-update guarantee is made.

For business dependencies, validate actual conditions (Directory kind/existence,
current membership, owning declaration/Composition/tree status) under resources;
do not substitute a child Revision for Owner state. DF Save cannot modify relation
edges; compare its parsed established edge multiset to the authoritative/projection
expectation under Ownership Read. Root creation uses Ownership Write. For non-root Save, discover the Owner from the validated view, include its Entry
Read in the final request, and revalidate that exact owning declaration/identity
under the grant; if Owner changed, release and rediscover before writing. Unchanged
child declarations compare current candidate/current-file edges to the validated
graph; DF does not reread every Child on each body save. Any resolver path that
does read another authoritative file must declare its Entry Read; graph protection
alone is not a substitute for file access protection. The trusted projection still
has existing external-edit freshness limits. More complex cross-Record dependencies
remain DO design.

### Safe transition

First carry revision values through Repository results, codecs and all affected
Frontend call sites while retaining old Edit Lock checks. Add atomic validation
and conflict results, then verify every newly allowed mutation path. Only afterward
remove cross-session Edit Lock rejection for non-editor Commands and require owned
Edit Mode only on explicit editor-save context. Backend/sessionless full Save may
use a valid expected Revision without fabricated editing ownership. Stale editor
save returns `RevisionConflict`/NotApplied; preserve buffer/base token for NA conflict
presentation. An Editor cannot silently refresh its expected token and retry.

AcquireEdit remains exclusive and session-owned; accepted work retains its token.
Delete the active-mutation pseudo-edit map once Reservation protection is active.
Push remains invalidation, never replacement of drafts or proof of a new base.
Advanced merge/conflict presentation and durable draft reconciliation remain NA/
NR-Draft, not prerequisites for detecting/rejecting stale writes in DF.

## 5. Completion, IPC and fatal boundaries

```cpp
struct AuthoritativeEffect {
  std::uint32_t instruction_sequence;
  core::Id entry_id;
  AuthoritativeChangeStatus status;
  MutationEvidence evidence; // current per-Entry steps, extended only as required
  std::optional<Revision> observed_revision; // only when publication is known
};
template<class T> struct ProcessCompletion {
  core::Result<T, ApplicationError> business_result;
  std::vector<AuthoritativeEffect> effects;
};
```

Mutating leaf instructions return `InstructionResult<T>` containing typed success
or ApplicationError plus read-only authoritative status/evidence for that invocation.
Processes can branch on NotApplied, Applied, PartiallyApplied and Unknown; the
runtime-owned ordered effect collector is independent and cannot be altered by
that business control flow. Read-only instructions need no fabricated mutation status.

The runtime owns the effect collector, not arbitrary business return values. Before
an instruction capable of writing begins, reserve an effect slot; preserve/update
its facts as Repository steps report publication/durability. Record attempted
NotApplied writes as well as successful/uncertain ones. The Process cannot erase
prior effects or replace them by returning success. Preserve repeated changes to
the same UUID as ordered effects rather than overwriting evidence by identity.
Allocation failure after persistence must not lose the pre-reserved effect slot.
Reserve its known small step vector before writing as well. Extend Repository
execution with a borrowed caller-owned `RepositoryMutationEvidence` progress value,
updated at each existing I/O step even if a later exception escapes; translate it
into the reserved Process effect on completion/unwind. This non-owning progress
output is evidence only, not a callback that can execute content or synchronize
Catalog. Matching final Repository/Coordinator callbacks remain the sole Catalog
synchronization path. When a step throws without a trustworthy completion
observation, retain known prior facts and classify that step Unknown.

Business failure is independent of effects. Aggregate status is not a mandatory
field. Do not silently choose the last effect as a whole-Process result. For DF's
existing public one-intention mutations, assert that the supported composition
maps to one logical Entry effect (Move can still have destination/source steps),
then adapt to existing correlated MutationResponse semantics. Public mutation successes use
`Written<Metadata>` and Loads retain `Annotated<Loaded<Snapshot>>` warnings. Pre-write rejections synthesize only a
verified NotApplied intention result with unattempted steps. Missing delivery is
still NoMutationResponse. Unsupported multi-effect public submissions reject
before acceptance; do not truncate their eventual result into the old envelope.
Multi-effect collector tests need not expose new compound business operations.

IPC preserves MutationId echo checking, Accepted/final ordering, one outstanding
Request, Push/ACK, bounded encoding and no blind replay. `RevisionConflict`,
`DependenciesChanged`, `InvalidReservation`, `OwnershipInvalid` and
`UnsupportedCreationIntent` are implemented `ErrorReason` values. Parser diagnostics
remain private structured evidence with source ranges and are not raw content
interpolated into errors or Push; the interactive semantic protocol is later work.
All pre-release schema/protocol versions remain 1; breaking clients must use
matching builds. No compatibility alias, persistent receipt or general RequestId
is introduced solely for this design.

Known-defect reporting sets a runtime fatal latch **before** propagation; revokes
new write grants, reports to FatalErrorReporter and bypasses ordinary business
failure handling. Every checked instruction and completion consults that latch.
Use an explicit Backend `raise_fatal` path/marker for confirmed invariant-breaking
defects. Repository and Access catch-to-error adapters must rethrow that marker
rather than translate it into an ordinary operational failure; catch-all for
unexpected unclassified execution exceptions routes to fatal with retained effects.
Known parse/I/O/compatibility failures remain ordinary typed results. Do not label
externally malformed ownership as a confirmed implementation defect.

For a fatal exception after potential persistence, publish whatever evidence is
already known, conservatively Unknown where needed, and notify Coordinator of
possible projection divergence using existing contracts. Fatal reporting cannot
rewrite Applied into NotApplied. If final encoding/delivery fails, retain session
submission uncertainty rather than inventing a trustworthy final response.
Already active instructions reach their existing safe boundaries before draining;
DF's WriterPermit means no other writer is concurrently mid-persistence when one
marks Catalog Inconsistent. Waiting write requests are rejected at grant with
MetadataUnavailable; read behavior retains existing inconsistent-view warnings.
Future parallel-writer boundaries remain deferred.

## 6. Common Record and Composition representation

Use `core::RecordProperties`, a composed value with its own local validation
and edit/tag/context behavior. Its Snapshot is an owning field value; Record
Snapshots compose it rather than inheriting. Directory has no RecordProperties.

```cpp
struct RecordPropertyValues {
  Id id;
  std::string title;
  TimestampContext created, modified;
  Privacy privacy;
  std::vector<Tag> tags;
  bool declares_root; // explicit local declaration only; not a child Owner UUID
};
class RecordProperties {
public:
  static RecordProperties restore(RecordPropertyValues);
  RecordPropertyValues snapshot() const;
  void edit_title(std::string, TimestampContext);
  void set_tags(std::vector<Tag>, TimestampContext);
  // Identity/creation and root-declaration transitions are not arbitrary setters.
};
```

Log retains Log Date/content; Document retains content/optional Directory; TODO
retains notes/state/priority/temporal fields/Checkboxes/optional Directory.
Do not add nonempty-title validation, timestamp monotonicity, Tag registry or
Directory to the common component. Serialization can keep current flat field
layout despite C++ composition. Global tree invariants cannot be enforced by a
single object's local component; authoritative root intent is local, resolved
Owner is a derived operation/Catalog result.

Use a small shared-Core `CompositionType` enum describing the five conceptual Types
and a distinct `RootOwner` alternative, not a fake Root UUID. This is a rule/query
vocabulary, not nonfunctional Event/Habit model or storage implementations.
`CompositionPermission { Allowed, Forbidden, Unresolved }` comes from one constexpr
matrix; expose `composition_permission(OwnerType, CompositionType)` and
`permitted_children(OwnerType)` returning allowed and unresolved sets distinctly.
An implemented operation must never treat Unresolved as Allowed or silently
Forbidden. No Habit operation needs permission invented in DF. Runtime existing
RecordType maps to the rule vocabulary through an exhaustive typed switch.

## 7. Minimum persistence and semantic grammar

### Root and physical format

Use top-level `root_owned = true` in each Root Record's existing TOML metadata
(front matter for Log/Document, TOML for TODO). It is mandatory for Root status.
For a Record-owned Record, omit the field entirely. Explicit false, a child Owner
UUID field or a persisted Children List is not emitted or accepted as this known
field's alternative meaning. Absence alone grants no status: resolution must find
one established permissible owning declaration or report an orphan.

```toml
# Within Log/Document front matter, or TODO's existing top-level metadata:
schema_version = 1
id = "11111111-1111-4111-8111-111111111111"
root_owned = true
# Existing title/time/privacy/tags/Type-specific fields retain their own encoding.
```

Directory metadata is unchanged by ownership. DF completes the physical
terminology transition to `documents/` and Document filename/type tags together
with model/API/IPC changes and preserves flat Logs, UUID-backed single-level physical
Directories and existing locator acceptance rules. The current refactor has no
Dataset to migrate; no runtime folder rename/migration tool is required. Existing
unknown-field protection still applies to new formats and stale pre-release
indexes must rebuild if required fields/Type tags fail validation. Versions stay 1.

### Unified Ownership Declaration

Use one actual Markdown link form in Log/Document content and TODO Notes:

```markdown
[Child](folio://document/?id=22222222-2222-4222-8222-222222222222&rel=owned)
```

The Parser returns an OwnershipDeclaration; pending creation and established
ownership are resolved meanings, never separate mandatory syntax. The Process
compares authoritative current content and candidate content, intended UUID,
actual target files and valid owning declarations. A newly added declaration to
an absent target can require creation in an appropriate future Save Process.
An unchanged established declaration with a missing target must not recreate it.
Existing-but-conflicting and ambiguous/interrupted states require diagnostics,
not inferred successful or unperformed creation. Revalidate under resources.

Recognize exactly the five conceptual Type tokens, one UUID `id`, and `rel=owned`.
Query order is immaterial. Preserve optional auxiliary paths without using them
for identity. Duplicate/unknown keys in this reserved subset, fragments and
malformed percent escapes are diagnostics. Labels do not define identity or
complete creation properties. DF supports inline links; code spans/blocks and raw
HTML are passive. Reference-style owning links/images are unsupported forms.
Broader Command arguments, aliases, anchors and structured values remain SC work.
Do not persist intentionally unexecuted creation declarations through managed DF
Save or add another execution-progress representation. Externally supplied content
remains passive; ambiguity requires future evidence/Recovery, not syntax markers.

### Parser API and library

```cpp
namespace folio::content {
struct SourceRange { std::size_t begin, end; }; // half-open UTF-8 byte range
struct OwnershipDeclaration { core::Id target; CompositionType type; SourceRange source; };
struct ParseResult {
  std::vector<OwnershipDeclaration> ownership;
  std::vector<Diagnostic> diagnostics;
};
ParseResult parse(std::string_view source, ParseLimits limits = {});
}
```

The reusable parser accepts a field's bytes without Backend context. Its caller
attaches Record UUID and Body/Notes context in `ContentDiagnostic`. Structural
Ownership errors carry issue, Record UUID, optional target, field and source range
where available through reconstruction, Maintenance and Application/IPC errors;
retention and wire encoding are bounded to 128 structural diagnostics. No body text
or physical path is included. Neither absent source ranges nor truncated diagnostic
lists imply that an invalid candidate became valid.

No Catalog/Repository/session access, submission, UUID generation or execution.
Own all values that outlive the call; ranges refer to the caller's retained source
buffer identified by the caller's Record/field wrapper. Carry both whole-link and URI ranges in the
real structure where available; diagnostics may use the enclosing link range when
more precise offsets are not available. TODO Notes locations are offsets in the
decoded Notes field, not fictitious offsets in escaped serialized TOML. Existing
codec diagnostics retain physical TOML line/column. Markdown front-matter/body
mapping preserves body offsets for full-source diagnostics.

Recommend **cmark 0.31.2** privately behind the content adapter for CommonMark recognition
and source-position-aware AST traversal; retain toml++ for TOML. The
[upstream API](https://github.com/commonmark/cmark/blob/master/src/cmark.h) exposes
link destinations and start/end line/column. Folio still owns its small URI grammar
and diagnostic mapping. No library headers escape the adapter. Reuse the original
source plus a line/column-to-byte map; verify tabs, UTF-8, CRLF, escapes and
reference-link ranges against the pinned library before exposing exact spans.
Do not locate nodes by searching repeated normalized URL strings. Ownership edits
must not rely on guessed offsets; no source rewriting is needed for DF.

MD4C's [callback API](https://github.com/mity/md4c/blob/master/src/md4c.h) is compact,
but its attribute substring offsets describe attribute text rather than a complete
original-document source map. Prefer cmark here to avoid building source recovery
around callbacks. DF pins cmark 0.31.2 commit
`eec0eeba6d31189fd828314576494566d539b1e3`, records the license and verifies
source-range behavior with adapter fixtures. The [upstream release notes](https://github.com/commonmark/cmark/releases/tag/0.31.2) include inline-source-position fixes.
A library limitation is not permission
to substitute a regex Markdown parser or weaken passivity/source-awareness.

Cap input through existing Record limits and cap retained expression/diagnostic
collections (propose 4096 expressions and 128 diagnostics per Record, returning a
resource-limit diagnostic on overflow). This bounds projection growth per file;
it is not a newly imposed limit on total Records. Parse failures never leak body
text to logs/Push. Source-aware diagnostics carry stable code, Entry UUID/field,
ranges and relevant target IDs; public errors exclude physical locators.

## 8. Resolution, invalid structures and DF Save policy

### Authority resolution

Use one shared pure ownership-validator over collected typed declarations, explicit
Root flags and actual Record identities/Types. It produces a validated relation
set or structured diagnostics. Parsing is syntax; this validator evaluates domain
state and is reusable in Maintenance/operation validation, not a new generic
semantic-interpretation service. Catalog input is a derived convenience, not an
alternative authoritative source.

Authoritative scans gather metadata plus only required parsed relationship data;
bodies are not retained by Catalog or returned by Browser. Index persists enough
derived direct relations and validated Root status to reconstruct its projection.
Load eligible Index candidates only if the new structural fields and whole-tree
validation pass; existing Marker/invalid-index fallback still triggers full scan.
This preserves existing trusted-Index startup policy rather than scanning every
body on every launch. It does not add protection against arbitrary offline edits
that the existing Index policy cannot detect; Check/explicit Refresh retain their
limits. A scanned file's presence establishes actual existence, not its ownership.

Ownership declarations provide non-root claims when validated against actual
files and execution context. Validate exactly explicit Root or one permissible
Owner; enforce UUID uniqueness, duplicate claims even within one Owner, Type
agreement, no self-links/cycles and reachability from Root.

| Current/candidate authoritative evidence | Resolution |
| --- | --- |
| Candidate introduces declaration, current content has no such declaration, intended target absent | CreationRequired in an appropriate Save Process; unsupported in DF |
| Existing declaration and target have valid unique Ownership | EstablishedOwnership; no execution |
| Target exists with Root/another Owner, incompatible Type or invalid claims | OwnershipConflict; never implicit reassignment |
| Previously established declaration's target is missing | MissingEstablishedTarget; no recreation |
| Current files/declarations or interrupted state do not establish the above | AmbiguousOwnership; no inferred execution/replay/repair |

A passive reconstruction has no Draft/current-to-candidate creation context:
missing targets are diagnostics, never execution opportunities. The same UUID
cannot acquire duplicate authoritative claims. Equal Titles with different UUIDs
remain distinct. DO/NR-Core own evidence and interrupted creation resolution.

### Invalid authoritative ownership

Reject an invalid **whole reconstruction candidate**, retain the previous valid
Catalog/views and return structured errors. Do not publish a partially valid tree
as valid or invent local/global Inconsistent states. On startup with no usable
candidate, follow the existing unavailable/startup-error path with safe diagnostics;
no writable Ready session is established. This is an authoritative-data error,
not automatically a fatal implementation defect or business data repair trigger.

An already running Load can return a typed local file with an OwnershipInvalid
warning if its local fields are readable; it must not assert a resolved Owner from
invalid evidence. Graph queries use the last valid view with the existing scope/
freshness limitations; a failed explicit Refresh reports diagnostics and does not
certify current file agreement. An isolated Domain validation error alone does not mark Catalog Inconsistent.
If failed Refresh establishes that the retained view disagrees with authoritative
files, Maintenance reports that evidence to Coordinator, which marks the existing
Inconsistent state and blocks new ordinary write authorization. Retained-view
validity never proves freshness or continuing write safety. A supported mutation that actually changes data but fails projection
synchronization still uses the existing Inconsistent contract. Do not set Ready
merely by excluding offending records or automatically assigning them to Root.

DF Save validates the changed file's candidate declarations and relevant relations
under Ownership Read, using authoritative data for dependencies it relies on.
It does not rescan every body for each save or claim to discover every concurrent
external edit. Root Create uses Ownership Write and atomically publishes its
metadata/Root relation together. New relation indexes remain immutable direct
Owner/Children indexes with traversable ancestors/descendants.

### Concrete DF Save behavior

1. Parse candidate content before reserving write resources where practical; report
   syntax/resource diagnostics without a write. Root Create parses its candidate too.
2. Resolve semantic differences against protected authoritative current content,
   target state and graph evidence. CreationRequired returns
   UnsupportedCreationIntent/NotApplied and retains the whole Draft. Unsupported
   ownership additions/removals/retargeting return OwnershipChangeUnsupported.
   No authoritative changes, intent consumption or automatic rewriting occurs.
3. Preserve valid existing ownership relationships while allowing ordinary content
   and Ref changes. Existing missing/conflicting targets and ambiguous states return
   diagnostics, never inferred creation. Syntax alone does not determine execution.
4. Validate other editable fields/compatibility, persist using existing managed
   Repository callbacks and capture results/revision. Metadata and derived relation
   changes for one file form one private Catalog change set and publication.

Externally authored declarations are read and diagnosed without execution. Their
interpretation depends on authoritative context; missing targets are never an
automatic creation opportunity. Rejecting unsupported managed Save is the DF
feature boundary, not a permanent restriction of Ownership semantics. The draft remains editable/discardable. Plain literal
examples in code blocks are inert and can be saved normally.

Use an internal `CatalogCoordinator::apply_changes(span<const CatalogChange>)`
under its existing publication mutex for required coordinated projections. Build
against its current state, validate the entire candidate, publish once and emit
invalidation afterward. Existing per-Entry callbacks adapt into this same path,
not a second publication channel. DF uses it for one saved file's metadata and
ownership projection together; multi-Record authoritative writes remain DO work.
CatalogMaintenance still constructs/reconstructs candidates; MetadataCatalog only
builds/validates in-memory state. No crash atomicity follows from this API.

## 9. Sequence and review boundary

Keep the accepted seven increments. Refine their internal dependencies as follows:

- Increment 1 settled these concrete types and syntax, pinned cmark/source-map
  expectations and obtained exact Metadata/Snapshot guard approval. Resource/effect
  tables are exercised as tests.
- In 2, introduce common values, explicit Root persistence, Document/Checkbox/Tags
  and revision-bearing Repository envelopes. Keep old edit restrictions. Coordinate
  codec/API/Frontend renames; no Dataset migration or schema increment.
- In 3, implement Parser/validator/Index relation candidate rules. Reject unsupported
  pending Save and relation changes before any persistence path can bypass them.
- Establish a **minimal Process runtime and Reservation lifetime slice from 5 before
  switching dispatch in 4**. Route operations in coherent slices through that one
  path; do not temporarily execute new IR outside reservation checks. Complete
  multi-resource waits/fairness/composition in 5 using the existing Move workflow.
- Define effect slots/completion capture while building that runtime slice, before
  any new Process can write; complete IPC adaptation and revision validation in 6.
  Remove old permission/protection mechanisms only after replacements pass tests.
- In 7, run the accepted regression/concurrency/fault verification plus design-
  specific checks below. Retain all later WPs and CAT-FACTORY-01 after DF.

Additional verification cases: no simultaneous frame resume; immediate-grant
suspension handshake; exception destruction/release; same-Process nested requests;
child invocation depth/budgets; WriterPermit plus all other resources granted
atomically; draining permits internal progress; conflict fairness under overlapping
sets; content-fingerprint whitespace/ABA/restart behavior; external-race limitation;
revision conflict before write; byte-accurate parser ranges and inert code/HTML;
current-to-candidate resolution including existing-but-unowned target; invalid
candidate retains old views and does not change Inconsistent meaning; unsupported
Save preserves Draft and performs zero writes; effects survive fatal/encoding
failure. These cases are implemented in the DF test suites.

The ownership spelling, strict DF Save policy, private cmark dependency and exact
coverage classifications were approved and implemented. No confirmed conceptual
decision is reopened by this record.

## Implementation refinements

The implementation preserves existing Application response value shapes: Revision
is attached to the existing annotated Load and Mutation response envelopes instead
of nesting every caller's value in another Loaded/Written wrapper. It remains
Application read/write evidence, never a Core Snapshot or public Metadata property.
Metadata-only queries carry no file Revision. This reduces Frontend/result-adapter
churn without changing mandatory stale-save validation or confirmation semantics.
Repository read helpers capture the digest from the same decoded bytes; successful
persistence passes the digest of its actual encoded input through the matching
projection callback. An optional private cached token need not survive Index rebuild.

Root/non-root authority is projected together with saved metadata and extracted
ownership declarations in one immutable Catalog state. Root-only creation and
unchanged-relation edits use persistent-index updates; full reconstruction performs
whole-tree validation once. This avoids a whole-Dataset scan per ordinary save.

### Record Move durable continuation

The [canonical Move Recovery design](../../architecture/recovery/record-move.md)
supersedes the capability-decomposition checkpoint's absence of production Journal
usage. Both normal and Recovery sequencing use Composite IR, reusing the same
publication/removal/projection capabilities and one logical effect per attempt.
Recovery reconstructs its receipt from exact durable intent and validated current
authoritative state; it never reuses a vanished Process receipt. Repository retains
encoding, safe layout/identity/compatibility checks, individual persistence, receipt
validation and scans. D35 resolves REC-REPOSITORY-01; Directory Recovery remains separate.
