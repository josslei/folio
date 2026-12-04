# Command System

This document owns the accepted Application execution architecture. Its DF
foundation, including structured IR and the generic coroutine evaluator, was
formally accepted on 2026-11-27. Extended capabilities remain governed by their
own Work Packages. [Current status](../development/status.md),
the [completion record](../development/reports/df-completion.md)
and the [DF plan](../development/plans/domain-foundation.md) separate evidence,
implementation scope and remaining verification limits. Existing role boundaries,
authoritative files, immutable Catalog views and lifecycle safety remain in force.

## Vocabulary and responsibilities

| Term | Meaning |
| --- | --- |
| Command | An instruction understood and executable by Folio |
| Process | A runtime execution instance of a Command or Composite Command |
| Command System | Interpretation, planning, scheduling and execution of Commands |
| Resource | An object or scope requiring coordinated access or protection |
| Reservation | A granted scope of resource access |
| Request | Communication/submission, including IPC |

Operation and Action remain descriptive words or established narrower names
(Navigation Action, Action History, Mutation Evidence, execution callbacks). They
are not additional general execution abstractions. Access and Mutation describe
execution behavior: one Process may analyze and then modify authoritative data.
Existing `OperationRequest`, lane and handler names describe current code, not a
mandatory target taxonomy. Backend/Frontend **OS processes** remain distinct from
Command Processes; context must make this explicit.

The Command System uses a strongly typed, domain-specific Command IR describing
what to execute. Planning determines how to execute it under current state and
constraints. Interpretation, planning, scheduling, resources and execution have
distinct responsibilities without requiring distinct modules. Do not add separate
Planner/Coordinator components just to label these responsibilities. Coordinator
retains its existing meaning of coordinating otherwise decoupled components.

The instruction-set/VM analogy specifies organization and execution contracts,
not binary bytecode, registers, a stack machine or a general VM. The instruction
set can evolve; no optimal or complete instruction inventory is fixed here.

### Structured executable IR

The in-memory Command IR is an immutable, AST-like program. It has ordered regions
for Sequence and a finite node set for typed Instructions, pure Computation,
Conditional, Resource Scope, Composite Call, bounded Iteration, Return and
ordinary-error Recovery. Nodes refer to blocks and typed value slots with local
indices; no node, value, Process or Reservation receives a domain identity.

The C++ Builder exposes typed references while the interpreter confines type
erasure to its Process-local value store. Expressions have explicitly typed value inputs and outputs. Trusted C++ computations,
including capturing lambdas, are permitted; the Builder supplies no authoritative
services. Handler and contract dispatch are private to checked execution. This
prevents accidental bypass through supported interfaces, not malicious native code. A
single-instruction Command is normalized into a small program and uses the same
evaluator. The IR is not serialized and permits no textual language, arbitrary
jump or dynamic code loading.

The current evaluator is a generic coroutine interpreter. Business ordering and
dependencies live in IR; the coroutine merely advances blocks and yields at a
Resource Scope wait. This reuses the established suspension, accepted-work,
Reservation and scheduler machinery without preserving programmer-authored
coroutine business logic. Another evaluator could replace it without changing
Command semantics.

TUI/GUI, bottom-line commands, CLI, external editors/integrations, Record content,
Backend work and future scripts may supply different representations. Text may be
parsed/translated; typed sources construct Commands directly. No mandatory
independent translation layer is required. Shared values/contracts belong in
`lib/`; Backend execution and Storage remain Backend-private. Frontends use IPC.

## Processes and instruction contracts

A Composite Command describes business ordering, data dependencies, runtime
branches, ordinary-failure handling, completion conditions and its business result.
Those decisions are represented by IR nodes; a Process is only the retained runtime
execution instance. The Command System enforces mandatory constraints without
understanding the complete business intent. User-defined executable Processes or a
scripting language are not implied.

Every executable instruction has a trusted contract defining typed parameters and
results, minimum resources/access, handler behavior, preconditions, context and
side/effect semantics. Requirements may be derived from parameters/state. A Process
may request broader protection spanning several instructions, but every instruction
is replanned and checked against the live Reservation immediately before execution.
IR declarations cannot waive mandatory safety checks, and Program authors cannot
supply an authoritative mutation callback.

Resource-free IR is executed through the checked free path. A Composite error may
be handled by Recovery, while fatal implementation or system state bypasses IR
error handling. Save's Revision, Ownership and authoritative-owner checks execute
under its final Resource Scope. The persistence instruction independently validates
the actual candidate, Revision, Ownership and authoritative owner immediately
before writing under its runtime-derived resources. It accepts no reusable
authorization proof. Composite validation nodes cannot waive these preconditions.

Hybrid planning permits static declarations and dynamic discovery:

```text
explicit submission → Process
  discover dependencies
  determine resource requirements
  request Reservation → wait without occupying an execution Worker
  grant → revalidate observations and business conditions
        → execute ordered instructions → release Reservation
  analyze results / branch / request a later Reservation
  complete with business result and authoritative-effect evidence
```

The entire path need not be known at admission. Relevant dependencies observed
before acquisition must be revalidated under protection; individual revision
comparison alone may not validate a cross-Record business condition. A Reservation
can span one or several instructions. Composition implies neither transactions nor
independent scheduling of every instruction.

A Composite may declare a scheduling conflict intent for discovery before it can
know its final resources. Intent affects queue ordering only; it neither grants
access nor satisfies an instruction. The Process must still release discovery
protection and acquire the complete final Reservation.

## Reservations and scheduling

A Process has at most one active **or pending** Lock Request. A request contains
one or several resource requirements and is granted all-or-none. A waiting Process
holds none of those resources; its single request slot remains occupied. A granted
Reservation cannot expand. End it before requesting another. Reliable scoped
release covers applicable failure paths; RAII describes lifetime/ownership, not a
required synchronous C++ technique.

Reject/fail invalid requests through execution results; ordinary Process handling
may respond to that failure. A Process cannot evade the rule by waiting on
independently scheduled work requiring resources it holds. Waiting for its own
ongoing I/O is not inherently prohibited. Single-request/all-or-none coordination
prevents circular resource waiting due to partial acquisition; it does not prove
arbitrary program logic, external dependencies, loops or I/O cannot block. General
deadlock detection/victim termination is not required without a concrete need.

Allow unrelated eligible Processes to progress past resource waiters. Later
conflicting requests must not indefinitely overtake earlier waiting requests.
Respect intra-Process ordering/control flow; speculative or out-of-order execution
within a Process is not required. Admission, Process lifetime, Reservation lifetime,
Worker allocation and completion need not have equal granularity. Bound admitted
Processes, waiting state, continuations and execution resources; do not replace
worker bounds with unbounded suspended work.

Start with actual persistence conflicts: Read/Read compatible, Read/Write and
Write/Write conflicting. Add Directory, Ownership, identity/path allocation or
Maintenance scopes only for demonstrated correctness needs. Long-lived editing
ownership is not a scheduling Resource. Do not invent a comprehensive taxonomy.

## Writers, Catalog and Maintenance

Global Single Writer is no longer a permanent constraint. Independent writes may
run concurrently only when their complete resources and consistency conditions do
not conflict. Serialized writes remain a valid temporary implementation restriction.
Do not enable parallel writers before reviewing Repository, creation checks,
Catalog/Coordinator, callbacks, Maintenance, evidence and error-state assumptions.

Captured immutable Catalog views must not unnecessarily block writes/publication.
Synchronize publication; do not replace the active Catalog with independently
modified stale candidates and lose updates. Support coordinated publication of
multiple changes where semantics require it. Intermediate states violating required
Domain Invariants must not be exposed as valid states. Revalidate dependencies
under protection before modifying authoritative files. Neither Reservations nor
coordinated publication provide crash atomicity.

Repository owns file persistence/scan; MetadataCatalog owns projection state and
candidate manipulation; CatalogCoordinator owns synchronized capture/publication
and status; CatalogMaintenance owns applicable construction/reconstruction and
maintenance workflows. The Command System must reuse these boundaries, not move
file loading, parsing or rebuild orchestration into Catalog. Preserve coarse
Maintenance exclusion of authoritative writers unless a replacement is justified;
fine-grained Maintenance is not required.

Catalog Inconsistent still means divergence between authoritative data and its
projection, not general business invalidity. Prohibit new authoritative write
permissions when the consistency contract requires it. With eventual parallel
writers, already executing work must reach an appropriate safe boundary, not be
arbitrarily killed. Grant-time readiness checks, in-flight progress and publication
failure handling need implementation review before enabling that concurrency.

## Editing and revision validation

Separate editing ownership, revision/dependency validation and execution Reservation.
Exclusive editing remains the default policy: ordinarily one Editor in Edit Mode
per Record, with other readers allowed. An Edit Lock is no longer universal
permission for authoritative changes; non-editor Commands are not universally
blocked by it. It must not become a long-lived resource-wait dependency.

Revision validation prevents stale saves after another Command changes a Record.
Modified context is not a revision. Concrete tokens, conflict results, merge UX and
exceptional editing policies remain design gates. Keep existing lost-update
protection until replacement validation is available on every affected path;
removing lock checks alone is not an acceptable transition.

## Origins, context and lifecycle

Every execution requires explicit submission or explicit invocation in an existing
Process. Semantics are independent of origin. Frontend Session is optional
Execution Context, never fabricated for Backend work. Instructions needing
session authorization or editing ownership check it explicitly. Commands generated
inside a Process ordinarily run within that Process/context, not unrelated queue
admissions or nested queue waits. No autonomous background system is required.

Records are passive. Parser, Repository and Catalog do not implicitly submit
business Processes. Bootstrap, shutdown, cleanup and Push production remain runtime
housekeeping unless a concrete business instruction requires otherwise. Internal
business work must obey admission/accepted-work lifetimes and shutdown rules.
Disconnect does not cancel accepted work. Retain required resources/context through
completion and drain before safe finalization; preserve existing hang limitations.

## Results and failure boundaries

A Process's business result differs from its authoritative effects. Failure can
follow successful writes; success can handle ordinary instruction failures. Preserve
NotApplied, Applied, PartiallyApplied and Unknown meanings, publication versus
durability, mutation evidence and missing-confirmation distinctions. Represent
multiple modifications where applicable rather than forcing a whole Process into
one Mutation status/one Entry evidence object. Concrete aggregate types remain open.

No receipt, deduplication, automatic replay, rollback or exactly-once promise follows
from composition. Unknown is never confirmed NotApplied. Ordinary failures may be
handled by Process business logic; fatal errors and system safety cannot be
caught/ignored to bypass enforcement. Review exception translation accordingly.
[Failure-cause boundaries](../contracts/backend-lifecycle.md#failure-cause-and-invariant-boundary)
still distinguish supported interruptions/environment/sync conflicts, misuse and
known invariant-breaking implementation defects; an invariant observation alone
does not prove its cause.

## Reliability and Recovery boundary

The [Reliability Contract Model](recovery/reliability-contracts.md) specifies responsibilities
and guarantees; the [Recovery System](recovery/README.md) handles applicable contracts under
abnormal conditions. A Command, its acceptance commitment and its runtime Process
are distinct. Process disappearance alone does not discharge responsibility.
Existing disconnect retention, draining, effects and fatal boundaries remain in
force, but durable execution responsibility across Backend crashes is unresolved.

The IR's ordinary-error Recovery node handles errors within execution; it is not
the system-wide Recovery architecture. Reservations protect execution, not durable
commitment or crash atomicity. Full up-front planning of every business transition
is a prior Recovery mechanism proposal under review, not a replacement for this
Command System's accepted hybrid/dynamic planning. Operation-specific durable
preparation requirements must be reconciled at their Recovery design gates.

## Content integration

[Content](../domain/content.md#drafts-save-and-declaration-resolution) owns draft,
Save and declaration-resolution semantics; [Ownership](../domain/ownership.md)
remains authoritative for existence, Owner Authority, explicit Root, Composition
and tree invariants. Saving may be a Composite business operation; persisting a
file never implicitly executes its content. Parsing may return semantic values or
appropriate typed IR without executing it. DO/SC extend DF foundations; complete
compound Save and Recovery are not automatically DF scope.


## Journal execution capabilities

[D34](decisions.md#d34--neutral-persistence-and-backend-recovery-execution) adds
Backend-private Open/Access/History/Append/Close Journal instructions at the existing
trusted Process boundary. `execute_required` composes typed execution with
required-success propagation; `execute` retains explicit ordinary outcomes and
`recover` still handles only operational failures. No new interpreter or general
Operation/Action abstraction is introduced. Native Journal remains independent.

Process values use a copyable `RuntimeTicket` reference owning a shared move-only
native Ticket. Repeated IR execution allocates fresh handles; copying runtime
references in calls/branches/loops does not copy persistent Tickets. Runtime
cleanup releases handles without closure. Journal evidence has a separate bounded
retention list in InstructionResult, ProcessCompletion and scheduler completion
Tickets, including fatal paths; authoritative effects and public IPC are unchanged.
The [Backend owner](recovery/backend.md#implemented-command-integration) documents
actual instructions, availability, scope, lifetime and evidence semantics. Business
Move/Save/Create use the existing Composite/Instruction runtime; see [Move](recovery/record-move.md) and [Save/Create](recovery/record-write.md).

## Production Move capability composition

Record Move now composes `PublishRecordDestination`, `RemoveMovedSource` and
`SynchronizeMovedRecord` under one Reservation after protected revalidation.
A runtime publication receipt links continuations to one cumulative authoritative
effect and the original Process/Reservation; it grants no independent authorization.
Scope exit notifies CatalogCoordinator about unfinished changed work before release.
The [implementation design](../development/plans/domain-foundation-design.md#meaningful-composite-existing-record-move)
records native checks, lifetime, evidence and future Journal insertion boundaries.
Save/Create now use their cohesive guarded persistence capability; Journal semantics and unrelated instructions retain their existing behavior.

## Record Move Recovery execution

[Move Recovery](recovery/record-move.md) is the first production use of the Journal
instructions within business Composite IR. Normal intent establishment/closure use
required-success semantics in the same complete Move Reservation. Backend-originated
Recovery uses the existing evaluator and workers with an explicit Recovery purpose,
scoped protection and conservative exclusive dispatch. Lifecycle activates periodic
bounded attempt admission only after observers/resources are wired. No Frontend
Session, new interpreter, general Operation layer or universal effect framework is
introduced. Native Journal remains independent of IR. Runtime work claims coordinate
continuation and keep the root lease; they grant no business authorization.

For the reserved Move dispatch key, the existing Instruction contract additionally
plans the full Move resources and applies an optional business-owned Journal guard
before native Open. Missing contracts, a stale payload or unscoped execution cannot
establish Move continuation authority. The generic Journal adapter remains separate
from business validation; other Journal keys/instructions retain their semantics.

## D35 typed native integration

[D35](backend-consolidation.md) removes the general Access/Mutation Orchestrators.
Trusted typed access/write/move/Catalog implementations borrow native capabilities;
Composite Commands remain the sole compound business execution representation.
Backend-owned EditLocks authorizes editing across Processes, independently of scoped
Reservations. Native CatalogMaintenance lives with Catalog infrastructure and returns
native errors; instruction implementations own application adaptation. Existing
Repository receipts, evidence retention and Recovery ordering are unchanged.

## Directory protection through existing checked execution

The [Directory protocol](recovery/directory.md) keeps Create's cohesive native
capability inside its existing scoped Composite and typed Instruction. Process
allocates a separate bounded Journal-evidence slot for `CreateDirectoryRequest`,
as for protected Record persistence. Missing evidence refuses effects. The shared
Backend-private continuation Instruction is now `ContinueEntryWrite`; immutable IR
still stores no native Ticket handle. Directory continuation, full Catalog Refresh
and explicit closure use the existing Recovery Composite, claims and required-success
propagation. Rename retains its required Revision and weak replacement semantics;
there is no second interpreter or new general operation abstraction.
