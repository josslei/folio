# Catalog views and concurrent Access execution

**Status:** combined Steps 5–6 baseline implemented: structurally shared Catalog
views, ownership-only Edit Lock acquisition, short request coordination, concurrent
query/Load execution and one temporary write worker. Current guarantees live in
[IPC](../../contracts/ipc.md), [Access](../../contracts/access.md),
[Mutations](../../contracts/mutations.md) and [Storage](../../contracts/storage.md).
Browser Push consumption and read-only Viewer reloads are implemented; Editor reactions, caching and other later directions remain deferred; recording
them does not authorize implementation.

## DF execution revision

The [Command System](../../architecture/command-system.md) supersedes permanent
single-writer and universal Edit-Lock mutation permission assumptions. The sequence
and implemented flows below retain their historical scope. [DF](domain-foundation.md)
implements Process/resource coordination with globally serialized writes temporarily
retained. Metadata views, publication, Load protection, conflict fairness and
Maintenance isolation survive. Edit Locks remain Editing Policy; Revision validation
protects affected existing writes, and non-editor Commands are not universally
blocked by locks. Multi-resource coordination extends the original single-Entry plan.
Production parallel writers require review of creation/path claims, Repository
thread safety, synchronized current-state publication, multi-change visibility and
already-running work when Catalog synchronization fails. CAT-FACTORY-01 follows accepted DF; CatalogMaintenance retains reconstruction
orchestration and MetadataCatalog retains intrinsic candidate construction.

## Work sequence and scope

The focused refactor baseline preceded Backend Check/Refresh; this document also
records its implementation sequence, later architectural direction and remaining
work. Current capability status belongs to [development status](../status.md).
This plan authorizes neither implementation nor Git staging, commits, history
changes or pushes.

### Agreed implementation sequence

Steps 5 and 6 form one combined implementation-and-review stage, with incremental
reviews and verification throughout. Earlier steps were separate review rounds.
Steps are not authorization to create commits or
to implement subsequent work without the user's instruction.

| Step | Implementation and review scope |
| --- | --- |
| 1. Evaluate persistent containers | Verify C++/platform fit, structural sharing, memory and performance; select the dependency and metadata representation |
| 2. Refactor Catalog storage | Introduce immutable states, retained views and complete-state publication; preserve validation, membership, ordering and no-op behavior; keep runtime sequential |
| 3. Integrate consumers | One view per Browse/Query; adapt Coordinator, rebuild, Index encode/decode and persistence bookkeeping; preserve formats and failure semantics |
| 4. Split Edit Lock acquisition from Load — implemented | Public API, IPC and handlers return ownership-only success; accepted-request ownership/disconnect cleanup preserved; execution remains sequential |
| 5. Concurrent Access execution — implemented | Separate short in-memory coordination from a shared query/Load Access pool; retain one Mutation executor; implement conflict scheduling, queued Loads, configurable bounded Access concurrency, resource accounting and safe draining |
| 6. Integrated baseline review — combined with Step 5 | Verify queries/updates, Load/Move ordering, locks, failures and shutdown; measure retained memory/responsiveness and resolve findings before returning to the roadmap |
| 7. Consistency Check/Refresh — implemented | Public Check, explicit Scoped/Full Refresh and Directory-count checks integrated with immutable publication/execution coordination |
| 8. 4.4a Push Notifications — implemented | Distribution, connection retention, result/event ordering, bounded delivery state and invalidations |
| 9. 4.4b Frontend integration — partially implemented | Browser view updates/requery are implemented; remaining Editor reactions, bounded reconnection, buffers and outcome presentation remain |

The combined Steps 5–6 stage may be subdivided after code inspection. Do not enable concurrency before
the safety mechanisms required by that increment are complete. Reviews may lead
to corrections or redesign before the next round.

Later work is scheduled by demonstrated need and its own design/authorization:

- Load forwarding/content caching: measure duplicate reads and define eligibility
  of authoritative results before implementation; see CAT-LOAD-FORWARDING below.
- Query extraction/full-text search: separate design; retain
  [APP-QUERY-SEPARATION](application.md#query-responsibility-follow-up).
- Batch scheduling/Recovery: define safe execution boundaries and durable Recovery
  prerequisites before implementing Batches.
- Parallel Mutations: conflict/thread-safety review first.
- Asynchronous public submission: optional separate API decision.

These optional items are not automatic prerequisites for later roadmap stages.
The [Work Package roadmap](../roadmap.md) replaces the former strict post-Phase-4
sequence. DF preserves these foundations; NR-Core expands safety as required,
NA/NR-Draft co-develop the usable Editor, and DO adds compound domain operations.
TS/EH, SC and per-capability FV work need no invented total order. VE/VR/VA and GS
retain later security/sync responsibilities. The sequence above remains historical
implementation context; its outstanding UI work is assigned to NA/NR-Draft.
Each WP retains its own design gate and authorization.

### Implementation timing

| Scope | Placement |
| --- | --- |
| Catalog state/view refactor, execution/ownership coordination and split lock API | Implemented before Check/Refresh |
| Query/notification ordering, distribution, connection-side retention and delivery | Push transport and Browser consumption are implemented; remaining Editor reactions retain their own gates |
| Frontend UI/IPC worker, event-driven requery and reconnect presentation | Workers and Browser requery are implemented; bounded reconnection and remaining presentation remain |
| Forwarding, content caching, query extraction, Batch/Recovery and parallel Mutations | Deferred or open under their follow-ups; not prerequisites for 4.3b |

Catalog publication and view ownership made room for Push without adding an
alternate protocol during the refactor. Browser query invalidation now consumes the
implemented invalidations; remaining UI reactions keep their own feature gates.

## Motivation and terminology

The previous shared sequential executor safely serialized all operations, but a
slow filesystem operation can delay unrelated browsing or starting an editor.
Separate operation scheduling from the resources each operation accesses:

- **Catalog query:** Browse, Metadata Query and Directory Listing inspect metadata
  in memory, without authoritative file reads or implicit scans/Refresh.
- **Authoritative Load:** a Frontend supplies a UUID; the Backend resolves its
  private Catalog locator and reads the authoritative Entry file.
- **Mutation:** changes authoritative data and subsequently synchronizes Catalog
  through the established Repository/Coordinator path.

Catalog queries remain a kind of Access Operation; this does not rename the
implemented operation taxonomy or introduce C++ base types. Metadata stays
locator-free in public Core/Application results. Internal Catalog records retain
`Located<Metadata>` composition.

## Rules applying to every mechanism

- Editing-policy requirements cannot be bypassed by scheduling priority. Read-only
  viewing remains possible during editing. Editor Saves use the editing policy;
  non-editor changes use revisions and Reservations rather than universal Edit
  Lock rejection.
- Long-lived editing ownership differs from short-lived execution conflicts.
  Scheduling may track active readers/writers without introducing another public
  lock API or a named short-lived lock subsystem.
- Unrelated eligible work should progress independently. IPC/admission and short
  in-memory coordination must not perform filesystem work. In-memory query
  evaluation can itself be expensive and must not monopolize that coordination.
- Prevent starvation of ready conflicting work. Do not implicitly reserve every
  future Batch target just because the Batch is queued.
- Bound workers, queues, buffers, retained views and notification state. Do not
  claim arbitrary operation-completion or shutdown bounds.
- Preserve Accepted versus final confirmation, authoritative outcome/evidence,
  request-specific error routing and no automatic Mutation replay. Scheduling is
  runtime-only and is not durable Recovery.
- Preserve Bootstrap → Serve → Stopping → Report → Finish. Drain accepted work
  and end execution before eligible Catalog finalization and ownership release.
- Frontend state stays current through Backend events, not periodic freshness
  polling. Push transport is implemented; remaining Editor reactions are deferred.

## Responsibility overview

```text
Frontend workflows compose micro operations
             │
             ▼
Existing IPC connection workers
  Receive/admit requests; own outgoing response/event ordering
             │
             ▼
Shared Backend scheduling / in-memory coordination
  Ownership decisions, conflicts, bounded dispatch, completion accounting
             │
             ├── Shared Access workers
             │     ├── Query: capture immutable view → evaluate
             │     └── Load: capture current locator → authoritative read
             └── Sequential Mutation executor
                       └── Repository → Coordinator → Catalog publication

Catalog changes → shared notification distribution
                       └── originating/affected connection outgoing handling
                           retains or sends events relative to its response
                           [later Push integration: 4.4a / 4.4b]
```

This defines responsibilities, not a mandatory class/thread for each box.
No dedicated main notification thread is required. RequestCoordinator needs completion
facts to release workers/resources; it need not route result bodies or own
notification retention. Keep short in-memory coordination separate from query
evaluation and filesystem execution. Filesystem execution worker count will be
configurable, within bounded resource accounting. Exact classes, queue plumbing,
worker counts/defaults and configuration representation are implementation details
for the staged review, not new operation semantics. Do not expose the internal
container library or worker machinery through the public Application API.

## Execution modules and combined Steps 5–6

The [Backend module boundaries](../../architecture/system.md#backend-module-responsibilities)
separate business semantics from runtime execution policy:

- `operations/` owns Composite business Commands and typed access/mutation
  Instructions. Instructions enforce prerequisites and adapt results; Backend-owned
  EditLocks owns Session editing authorization. Neither owns execution scheduling.
- `execution/` contains RequestCoordinator and any justified private worker support.
  It owns scheduling, conflict reservations, capacity and completion accounting.
  Moving RequestCoordinator here is implemented without changing execution behavior.
- `runtime/` continues to assemble Backend resources and control lifecycle,
  draining and finalization; `ipc/` owns connection handling and delivery.

Access/Mutation classifies Application behavior. Execution groups classify resource
and concurrency requirements, so they need not map one-to-one. Catalog queries
and authoritative Loads are both Access operations but have different resource
needs. A Mutation may read files, persist changes and synchronize in-memory state.
Do not add a generic operation hierarchy or a class for each worker category.

The combined stage evolves RequestCoordinator into one short in-memory
coordination thread with shared bounded execution capacity for Catalog queries
and authoritative Loads, plus one temporary Mutation stream. These are initial
execution policies, not permanent business modules. The request coordination thread must not do
filesystem work or long query evaluation. ExecutionPool provides private worker support: one shared Access pool (default 4 workers, positive worker count) and one temporary Mutation writer.

Coordination reserves access before dispatch. typed access Instructions on the Access
worker then captures a consistent view for a query or resolves the current locator
for a Load; both preparation and execution run on that same worker. Shared Catalog publication, Coordinator
status and editing ownership require explicit synchronization before concurrent
dispatch. Native capability and publication contracts must be reviewed before enabling parallel writers.
Business validation stays in operation handling; scheduling requirements and
reservations must not become a second implementation of those rules.

Workers report completion to release reservations/capacity and wake eligible work;
connection workers retain response delivery. Conflicting Loads wait without
occupying filesystem workers, and Mutation execution remains sequential. Complete
failure paths and draining across all execution groups before safe finalization.
No general pipeline, forwarding, cache or Push protocol is introduced here.

Step 6 verification is part of each Step 5 increment, not a postponed final pass:
test concurrent views/publications, query responsiveness during slow filesystem
work, Load/Move ordering, editing ownership and disconnect lifetime, resource
limits, failures and shutdown. Measure retained memory and responsiveness before
returning to the roadmap. See the current contracts for implemented boundaries and
[status](../status.md#verification-evidence) for actual platform coverage; later roadmap work still requires authorization.

## Implemented thread and request flows

### Names and connection ownership

RequestCoordinator owns admission, scheduling and completion/drain coordination.
One request coordination thread performs short preparation and dispatches execution
workers. CatalogCoordinator remains the separate Storage consistency component.
The generic internal handler seam stays sequential; Backend Serve supplies prepared
concurrent operations.

Keep one bounded connection worker per connection. It receives/decodes, submits,
sends Accepted/Rejected, waits for completion/disconnection and sends the final
response. It owns no execution queue or conflict policy and does not occupy an
execution worker while waiting. A shared transport event loop remains unnecessary
for this baseline. Push outgoing delivery during waits is a 4.4a follow-up.

### Lifecycle and thread ownership

The authoritative current [thread/state flow](../../contracts/backend-lifecycle.md#backend-lifecycle-call-flow--implemented)
shows construction, normal/failure draining, reporting and finalization. It replaces
the earlier proposed diagram here. All execution ends before eligible Catalog
finalization; usable connections remain available through Report.

### Request dispatch and completion

The authoritative [request/thread diagram](../../contracts/ipc.md#current-thread-and-request-flow)
shows connection admission, preparation, workers and completion. Its
[execution safety rules](../../contracts/ipc.md#execution-safety-and-bounds) describe
capacity, fairness and reservations. No per-connection executor, new public lock,
Busy response, cancellation or second ownership registry was introduced.

## Immutable Catalog design

### Ownership and view lifetime

Keep MetadataCatalog as the owner of current metadata, invariants and publication.
The Backend-private immutable view retains one shared state through
`MetadataCatalogView` and `MetadataCatalog::read_view()`.

```text
MetadataCatalog ── current ──► S2
Query A ────────────────────► S1
Query B ────────────────────► S2

S1 and S2 share unchanged container structure.
Publishing S2 does not modify S1; Query A finishes normally.
```

One Application query/Browse uses one view throughout all its lookups, filtering,
sorting and result assembly. Root browsing must not obtain Records from one
state and Directories from another. Convenience Catalog methods may acquire a
view internally, but multi-read callers must explicitly retain a common view.
Query functionality stays in the Catalog module for now; see
[APP-QUERY-SEPARATION](application.md#query-responsibility-follow-up).

### State and containers

Publish a single state containing all four typed metadata maps, three Root
membership sets and Directory-to-member sets. Preserve UUID uniqueness across
Entry types, valid locators, Directory-kind checks and membership invariants.
Metadata/locator changes and reverse membership changes become visible together.

Replace mutable containers with persistent immutable containers using structural
sharing: a new state copies small root handles; updates allocate affected paths
and values while sharing unchanged branches. Wrapping the existing mutable maps
in `shared_ptr` alone does not provide this behavior. Do not deep-copy the whole
Catalog for every Mutation or implement a custom MVCC/search engine.

The implemented baseline uses Immer v0.9.1 maps/sets with boxed metadata values.
Its persistent containers preserve in-memory versions, not durable files. See the
[implemented publication walkthrough](../../contracts/storage.md#how-a-metadata-change-is-published)
for candidate construction, structural sharing, publication and failure diagrams.
Platform coverage and memory/performance evaluation remain scoped to actual
verification; choosing the dependency does not establish those results.

Preserve existing observable UUID ordering and query tie-breaking explicitly if
the chosen persistent containers are unordered. Existing listing and deterministic
Index encoding behavior must not depend accidentally on container iteration order.

### Construction and publication

Retain one writer initially. Validate against the current state, construct a
private candidate, then publish its complete state reference once. Validation or
allocation failure before publication preserves the previous current state.
Identical updates remain successful no-ops and preserve `unpersisted` behavior.

Use CatalogCoordinator::read_state() to capture status and roots under the same
short publication mutex used by managed callbacks. One Mutation writer owns changes. No query-long or per-Entry Catalog
read lock is required. Do not claim lock-free operation.

Internal versions identify Catalog states, not Entry revisions, timestamps,
Mutation receipts or execution proofs. Numeric generation identifiers are not
required merely to retain views; their use for notification handoff is undecided.

Queries release views after constructing owned result metadata, rather than
retaining whole Catalog states in connection sessions. Reference ownership reclaims
obsolete structures when no longer needed. Long readers can still retain old
changed data; measure this and bound concurrent work. No arbitrary expiration or
forced destruction of an active reader is introduced.

Historical synthetic native Debug measurements exercised 10,000 Entries, 10,000
view handles, 512 updates and 32 retained changed versions with an old-view reader.
Two scoped runs captured the handles in 765 and 1,255 microseconds, with about
0.44 MiB additional RSS for the handles. Update/query/version RSS also includes
allocator and result-copy costs; releasing handles need not immediately reduce RSS.
These observations support structural sharing, not latency thresholds, a hard RSS
cap or a current Command-runtime benchmark. The reproducible workload remains in
[Catalog resource tests](../../../tests/resource_limits/catalog_concurrency_resource_test.cpp).

### Coordinator, status and persistence

Preserve Repository persistence followed by the matching stored Coordinator
callback; do not add a second Catalog synchronization path. If authoritative
persistence succeeded but Catalog construction/publication fails, retain the old
state and mark Coordinator Inconsistent under existing failure semantics. A
structurally valid old view does not prove agreement with authoritative files.

Concurrent reads also require synchronized Coordinator status handling. Capture
a view and applicable availability/consistency assessment under a coordinated
read-start boundary. Coordinator remains the status owner; do not independently
duplicate readiness in every state. Implementation must preserve a consistent
publication/status/notification ordering. Retaining a view must not hide subsequent availability
failures or silently authorize unsafe writes.

Rebuild and Index decode construct and validate a complete candidate before
adoption. Failed reconstruction preserves current contents and applicable existing
status. Index encoding uses one retained view. Keep Index schema/ordering,
authoritative Entry formats, session marker eligibility and shutdown save rules.
`unpersisted` means Index projection changes, not unsaved Entry content; writer-owned
bookkeeping may remain serialized with shutdown saving. Concurrent background
Index saving is not introduced. Coordinator preserves the borrowed Catalog object
while adopting synchronized state, including decoded candidates.

### Why this supersedes earlier traversal proposals

Per-Entry or batched reader–writer locking with writer preference, resumable UUID
cursors and full-input copying were considered earlier. Immutable views replace
that proposed Catalog query mechanism. Stable readers no longer require iterator
repair, writer-driven pausing, coroutines or full-Catalog copying. This does not
remove authoritative filesystem coordination or scheduling fairness rules.

## Filesystem execution and Edit Locks

Editing APIs now provide ownership-only acquisition/release and separate existing
Loads. This replaces the earlier combined `acquire_edit()` plus authoritative
Snapshot behavior. Frontends compose workflows:
acquire then load, or view first and acquire later. Acquiring ownership does not
certify that previously displayed content is current; reloading under ownership
is the safe editing workflow. Load failure does not implicitly release ownership;
the composing Frontend must decide/release it, with connection cleanup as fallback.

The revised ownership-only contract is:

- Acquisition returns identifiable success or an Application error, with no
  Snapshot or authoritative file read.
- Same-owner reacquisition succeeds without changing ownership or reloading data.
- Another owner's lock produces Lock Conflict, not temporary Busy or a queued
  ownership request.
- Release preserves existing ownership checks and harmless unlocked release.
- Acquisition/release consult synchronized in-memory ownership state. Authoritative
  work uses a scoped execution Reservation rather than the long-lived Edit Lock.
  Read-only Loads do not own editing rights and do not prevent acquisition.

`BackendConnectionHandle::acquire_edit(id)` returns
`AccessResult<std::monostate>` through the shared IPC protocol. This split is
implemented together with the concurrent coordination described below.

Concurrent Loads may proceed. A conflicting Move/Mutation and Load must be ordered
across current-locator lookup and authoritative access; a retained old Catalog
view does not preserve an old file location. No implicit UUID discovery/Refresh
repairs such conflicts. A Load encountering an actively mutating Record waits in
Backend scheduling, without occupying a filesystem execution worker while waiting.
After the Mutation resolves, it obtains the current locator and performs its normal
authoritative read. It returns a normal final result/error; no Busy, freshness
polling, resubmission or implicit cancellation is required. Later conflicting Loads
must not indefinitely overtake a ready waiting Mutation. If the Mutation fails,
the subsequent Load follows the resulting Repository/Coordinator safety state;
waiting itself does not certify successful persistence or repair inconsistency.

```text
Mutation A: persistence → Catalog synchronization / failure handling → release
                                                                       │
Load A:     pending in coordination ───────────────────────────────────────┘
              → current locator → authoritative read → final response
```

This replaces the earlier Busy proposal for both lock acquisition versus active
Mutation and Load versus active Mutation. Ownership conflicts remain explicit
Application failures; ordinary bounded admission rejection remains separate.

**TODO CAT-LOAD-FORWARDING — Deferred Optimization / Open Design Details:**
Consider serving a pending Load from the preceding Mutation's in-memory result
instead of rereading the file. This is not needed for correctness of the scheduled
waiting baseline. Revisit after that baseline is implemented and duplicate-load
cost is measured. Define eligibility, publication/durability and failure behavior,
content/locator identity and lifetime before forwarding; prepared content must not
be silently presented as confirmed authoritative data. This TODO does not
authorize a general content cache or speculative read protocol.

Long-lived Edit Locks remain connection-owned and accepted actions retain ownership
after disconnection, preventing cleanup from racing ahead of queued work. Editing
does not monopolize a Worker and priority does not bypass its policy. Editing
ownership is separate from execution Reservations; Revision validation rejects stale
non-editor full replacements and Editor Saves retain explicit editing-policy checks.

Keep sequential authoritative Mutations initially. Future independent parallel
Mutations may still serialize brief Catalog publications, but the Backend must
verify independence and Repository/Coordinator thread safety; a request's promise
is insufficient. Directory UUID identity means Rename alone is not grounds to
lock every member; inspect concrete conflicts before adding broad reservations.

## Query results and Push handoff

**Timing:** Push coverage/retention is implemented in 4.4a; Frontend
integration, now assigned to NA/NR-Draft. This section does not expand the historical pre-4.3b refactor scope.

A query uses one coherent captured Catalog view; it does not chase every change
until completion. This replaces the earlier requirement that the initial result
itself include every update completed before returning. Later publications must
be covered by ordered notifications, including changes made while it executes.
No Frontend freshness polling is required.

Shared notification distribution routes safe relevant events to connections;
connection outgoing handling retains them until its query result is queued first.
Events arriving during the handoff must follow the same ordering. Registration/
view acquisition and notification coverage need a gap-free boundary. A dedicated
notification thread, generation counter or per-Entry event journal is not yet
required. Notifications do not belong in RequestCoordinator's resource accounting path.

A Catalog-changed invalidation recommending an event-driven requery is an accepted
simple initial payload direction; precise deltas/filter-aware subscriptions remain
open. Changes can make previously absent Entries match, so relevance cannot be
limited to the returned UUIDs. Determine coalescing, slow-connection bounds and
how to avoid excessive repeated requeries. No Push wire protocol or new IPC
functionality is approved by this document.

Keep synchronous final-result APIs and one outstanding request per connection.
Future Push reception must work independently of waiting for those responses,
with result-before-retained-event ordering. The subsequently approved
[paired-session design](application.md#paired-push-and-request-connections--implemented)
uses separate Request and Push connections with dedicated I/O workers under one
session. Cross-stream arrival order is not guaranteed: receipt ACK remains prompt
while event application may need Frontend retention; the implemented receiver retains request-time events; remaining NA/NR-Draft work must preserve serialized UI result/event application.
One connection is not synonymous with one Frontend process. Separate submission/completion APIs remain an optional open
decision, not a required part of this refactor.

## Implementation review gates and deferred work

### CAT-FACTORY-01 — Catalog candidate construction

**Status:** closed (2026-11-27).

Post-DF review found `reconstruct_full()` and `prepare_initialization()` already
prepare isolated candidates in CatalogMaintenance. No separate factory is needed.
Renamed MetadataCatalog's bulk `rebuild()` to `replace_metadata()` to distinguish
intrinsic in-memory validation/replacement from reconstruction orchestration.
It retains Directory/membership, UUID/locator and Ownership graph validation,
failed-candidate isolation, dirty bookkeeping and immutable retained views.

Maintenance now owns `refresh_full()` orchestration as well as scoped Refresh;
Coordinator's existing `refresh_all()` delegates for lifecycle/testing callers.
Coordinator retains session establishment, synchronized publication, consistency
state and finalization; Repository retains authoritative scanning and persistence.
Index decoding uses the same intrinsic replacement primitive on a temporary Catalog.
No format, Reservation, effect or concurrency contract changes are intended.

Verification on macOS Debug:

- `cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON` and
  `cmake --build build --config Debug --parallel 4`: passed.
- `ctest --test-dir build -C Debug -R 'Catalog|Maintenance|Ownership|Concurrent'
  -LE resource_limits --parallel 4 --output-on-failure`: 170/170 passed natively.
- `ctest --test-dir build -C Debug -LE resource_limits --parallel 4
  --output-on-failure`: 625/625 passed natively.
- Resource build configured with `FOLIO_BUILD_RESOURCE_LIMIT_TESTS=ON`;
  `folio_resource_limit_tests` built; `ctest --test-dir build-resource-limits
  -C Debug -L resource_limits --parallel 1 --output-on-failure`: 8/8 passed.
- `python3 scripts/validate.py --checks docs whitespace`: passed (660 links).
  Changed C++ files pass `clang-format --dry-run --Werror`. Repository-wide
  formatting still reports the seven unrelated pre-DF files, left untouched.

The new `CatalogMaintenance.ReconstructionPreparesIsolatedCandidateWithoutPublication`
test covers preparation without active publication and retained-view isolation.
Existing rejection, Ownership diagnostics, Index, scoped/full Refresh and concurrency
assertions remain unchanged. Socket-restricted test attempts failed native IPC/process
checks; the passing focused/full results above use execution outside that restriction.
No new sanitizer or non-macOS runtime campaign was performed for this localized change.

### Existing review gates

The architectural choices above are settled for this refactor. The following
table distinguishes implementation checks from work deliberately left for later;
neither this table nor recording the design authorizes implementation. Raise a
design question only if code inspection or measurements expose a concrete conflict
or an actual change to these agreed rules.

| Area | Status / next decision |
| --- | --- |
| Persistent container and metadata representation | Implemented with Immer immutable values, validated candidate publication and bounded retention tests |
| View/update interfaces | Implemented as `MetadataCatalogView`, `read_view()`, synchronized state adoption and failed-candidate isolation |
| Publication/status boundary | Implemented with synchronized view/readiness capture and ordered invalidation |
| Push notification handoff | Implemented transport and Browser/Viewer consumption; remaining Editor reactions are deferred |
| Runtime execution | Implemented baseline under IPC-06: independent query/Load execution, short in-memory coordination, a configurable bounded Access pool, shared scheduling and memory budgets |
| Filesystem conflicts | Implemented through Process Reservations, queued Loads and persistence/Catalog protection without generic Busy |
| Directory interactions | Implemented with Directory Entry/Placement resources; Rename does not lock every member |
| View retention | Implemented bounded shared-view retention and resource-limit measurements |
| Push notification retention | Later Push integration: coalescing, bounded state and slow-consumer handling; not a pre-4.3b prerequisite |
| Lifecycle integration | Implemented drain/report/finalize sequencing with accepted-work retention |
| Query extraction | APP-QUERY-SEPARATION remains deferred/open; no separate query engine now |
| Load forwarding | CAT-LOAD-FORWARDING above; scheduled waiting is the complete baseline |
| Content cache / availability subscriptions | Deferred optimization/open details: measure duplicate Loads; queued waiting does not require a ready-notification subscription |
| Batch execution | Deferred design: safe step boundaries, admission/resource scope and Recovery prerequisites; not implemented here |
| Parallel Mutations / asynchronous public submission | Deferred/open; one write worker and the current blocking public API remain |

Validation must include old-view stability while new state is published,
metadata/membership atomic visibility, unchanged query ordering and Index round
trips, no-op/failed-update behavior, failure containment, actual concurrent-reader
tests, long-reader/frequent-update retained memory, and query/update performance.
Measurements and native platform tests must be reported as executed, not inferred
from the architecture. Do not weaken existing tests or change persistence formats.

The application, IPC and Mutation plans continue to own existing Recovery,
receipts, RequestId/multiplexing, deduplication, exactly-once, Push and UI-worker
follow-ups. This plan introduces no competing receipt/recovery mechanism.
