# Backend Recovery architecture — R1

**Status:** designer-approved architectural direction; the standalone Journal
foundation and first [Record Move integration](record-move.md) are implemented; broader business integration remains deferred. The
[Reliability Contract Catalog](catalog/README.md) owns normative
reliability requirements. This architecture supports those requirements; its
existence does not establish implementation satisfaction. The system-wide
[foundation](README.md) remains applicable. Frontend draft, restoration and
submission architecture remains separate NR-Draft work.

## Infrastructure and business ownership

Backend Recovery is RC-driven infrastructure providing reusable capabilities,
not a universal business operation executor. Business modules define and evaluate
business conditions and authorization, determine what needs durable protection,
define operation semantics, implement continuation and recovery, assess fulfillment
or legitimate discharge, and encode/decode operation-specific recovery information.
Infrastructure must not absorb these responsibilities unnecessarily.

The Backend Recovery System is itself infrastructure. Journal is a constituent
capability, not the whole system; “Recovery Infrastructure” does not name a separate
architectural entity. Other logical responsibilities include discovery, dispatch,
continuation coordination and applicable service-safety mechanisms. For Move, the instance and existing Command execution integration now provide bounded discovery, active-work claims, retry and service restrictions as described in [Record Move](record-move.md). Other workflow orchestration remains deferred.

The selected **Model A** has independent infrastructure systems exposing capabilities
and enforcing their own contracts. Business modules compose them to satisfy RCs.
Interfaces require neither universal recovery authorization tokens nor unnecessary
inter-infrastructure dependencies. Separate reusable capability implementations
from orchestration so architectural changes can reuse them. Avoid coupling business
logic to a centralized operation representation, execution model or concrete
Journal storage; add abstractions only for demonstrated requirements.

Local encapsulation, restricted execution paths, RAII and type-state techniques
may help prevent omission of required reliability steps. These are candidate local
techniques, not universal patterns. No universal Recovery Unit, PreparedOperation,
persistent execution plan or centralized business operation state machine is approved.

Business validation definitions and evaluation remain business-owned. Appropriate
infrastructure may supply reusable validation, resource coordination, checked execution
and diagnostics. Determine ownership with the existing [Execution System](../command-system.md)
and actual requirements; no separate Validation System is established.

## Error, evidence and exception compatibility

Preserve [mutation results and evidence](../../contracts/mutations.md#results-and-evidence),
[Process results](../command-system.md#results-and-failure-boundaries) and the
[fatal boundary](../../contracts/backend-lifecycle.md#failure-cause-and-invariant-boundary).
ApplicationError and underlying cause, AuthoritativeChangeStatus, MutationEvidence
and retained effects, Process result, operational errors, and fatal exceptions or
invariant violations remain distinct.

Recovery adds an independent dimension: durable work or outstanding responsibility
may remain after a runtime attempt ends. Do not add recovery states to
AuthoritativeChangeStatus. An attempt with no authoritative publication can already
have an outstanding durable completion responsibility. NotApplied therefore does
not preclude subsequent legitimate completion of that same authorized operation.
Distinguish actual responsibility, evidence available to this runtime, and what may
truthfully be reported to a Frontend. Review public mutation result implications
and any necessary protocol changes in subsequent design, without changing current
result meanings here.

Journal persistence errors must distinguish failure causes from established
persistence facts: failure does not prove absence of publication. Consider reuse of
[lower-level persistence evidence](../../contracts/io.md), without identifying
Journal effects with business authoritative effects. Concrete error types, result
fields and evidence structures are now selected for the standalone
[Journal foundation](journal-implementation.md); Process observations are now retained as described below; public mutation and IPC
integration remain deferred.

Unexpected exceptions and invariant violations retain fatal handling; Recovery
infrastructure must not translate them into ordinary recoverable business failures.
Retain known authoritative effects and durably established recovery information
through fatal failure. Subsequent recovery requires appropriate execution and safety
conditions; infrastructure availability alone does not authorize it.

RAII may manage runtime resources and access handles. Runtime handle destruction
must not discharge durable responsibilities, close unresolved Tickets or remove
protected information. Necessary durable persistence and resolution need explicit,
reportable outcomes and must not depend on destructors.

## Execution integration direction

Reuse existing Command IR, typed Result handling, default block failure propagation,
scoped resource management and fatal handling. Prefer required-success semantics
for ordinary Journal instructions whose subsequent work depends on confirmed
persistence, avoiding repetitive manual error propagation in business IR. Preserve
explicitly inspectable outcomes where necessary and the semantics of other
instructions. Concrete integration is documented below and in [Record Move](record-move.md); [Record Save/Create](record-write.md) is also implemented; broader workflows remain deferred.

Business modules may enforce local protocols through encapsulation, scoped
execution, restricted paths, RAII or type-state as appropriate. Required durable
operations still have explicit outcomes; scope exit is not durable discharge.
Normal and Recovery execution should reuse business capabilities rather than
blindly replay a vanished Process. Journal remains independent of Command IR.
Execution is not Recovery's exclusive consumer or interaction point.
[D34 neutral Persistence](persistence.md) supplies generic protocols over I/O,
independently of Recovery, Journal and Command IR. Other infrastructure may consume
Recovery where justified without introducing a reverse I/O dependency.
The [I/O investigation](../../development/reports/journal-io-investigation.md)
records existing layers and open coordination questions.

## Basic persistence and Journal

Neutral shared [Persistence](persistence.md) owns generic atomic publication,
replacement, staging lifecycle, conservative pending-artifact refusal, durability
sequencing and protocol-level evidence. D34 supersedes only D32's ownership
assignment. Shared placement follows actual cross-role consumers; there is no
Persistence runtime or general Operation Layer. I/O owns platform/native access,
namespace, synchronization and locking capabilities. Backend Recovery owns Journal
and future Recovery orchestration, consuming Persistence without recursion.
General Entry reconciliation remains unresolved; [Move](record-move.md#staging-and-interrupted-journal-establishment) adds only its justified owned-staging resolution. Other refusal/protection policies remain in force.

## Journal and orchestration boundary

The [Journal abstraction](journal.md) owns persistent information management,
including Ticket access and management; no separate Ticket Management System exists.
Automatic discovery and dispatch of outstanding work, as required by business
semantics and RCs, belong outside it. The Journal supplies access and enumeration;
an Open Ticket is eligible for discovery and appropriate processing, not proof of
RC activation or an instruction for immediate execution.

Receiving business logic may assess, continue authorized work, identify blockers,
legitimately defer or close where permitted. This is illustrative, not a universal
outcome enumeration. Deferral cannot bypass completion or non-abandonment.
Move discovery is owned by RecoverySystem and admits a Composite to the existing coordinator/workers; no separate RecoveryCoordinator, registry or dedicated thread is introduced. Other workflow organization remains deferred.

The [delivery plan](../../development/plans/recovery.md#remaining-r1-design-work)
owns the remaining design sequence and integration questions. Existing ownership,
executor-only Storage access, Reservations, lifecycle safety and service restrictions
remain applicable; R1 chooses no new execution mechanism.

## Runtime instance and provisioning

[D34](../decisions.md#d34--neutral-persistence-and-backend-recovery-execution) implements
Backend-private [`RecoverySystem`](../../../server/include/recovery/system.hpp).
`initialize(StoragePaths)` returns `JournalResult<unique_ptr<RecoverySystem>>`;
`BackendContext` owns it. Duplicate initialization returns Busy. `instance()` and
`journal()` return borrowed references; access before initialization/after
finalization throws `logic_error`. `current()` provides a nullable lifecycle
observation, not a lifetime lease. Initialization/finalization run only on the
lifecycle thread outside admitted execution. Consumers must not retain raw
references beyond that interval. No static or arbitrary-thread lazy construction.

POSIX Bootstrap acquires RepositoryOwnership, then Recovery, then bounded Move discovery/continuation before ordinary Catalog/session initialization. Unresolved startup work enters Serve with ordinary service restricted, so duplicate representations do not force unsafe Catalog construction. Journal acquisition failure fails Bootstrap;
there is no empty substitute. The lifecycle retains the complete JournalError cause
in its diagnostics. Root selection uses configured durable State:
`state/recovery/backend/<dataset-key>/`. The key is lowercase BLAKE2b-256 of the
length-prefixed canonical Normal and Vault path strings, in that order. This avoids
associating Tickets with a different dataset when roots change while State is reused;
it is not a new user workspace identity. No sensitive payload or path is logged.
The existing Journal lease remains the cooperating ownership boundary.

Finish drains accepted work, closes IPC and releases coordinator/Process resources,
then explicitly calls `finalize()` before releasing Storage/RepositoryOwnership.
Finalization refuses Busy while any native Ticket remains, releases the Journal
lease on success and makes singleton access invalid. It performs no maintenance,
Ticket closure, durable discharge or destructor persistence. A failed finalization
is retained as a lifecycle failure; Recovery and Backend ownership are retained for
retry. Destruction is exception-cleanup fallback only: surviving handles keep their
native lease, but must not be treated as authorized service work after shutdown.

Windows production activation remains blocked: native Journal requires directory
and ancestor durability unavailable through the current Windows primitives.
Bootstrap preserves existing Windows service paths without provisioning Journal;
Journal instructions explicitly return an ordinary unavailable failure with retained
Journal evidence. This is not permission for future business workflows to omit
required protection. Linux implementation exists; native verification remains open.

## Implemented Command integration

[`JournalInstructions`](../../../server/include/execution/journal_instructions.hpp)
is a trusted native adapter at the existing Process instruction boundary, alongside
Catalog-dependent business instruction contracts. It introduces no interpreter,
registry or general operation abstraction. Native Journal has no execution dependency.
The Backend-private instructions are `OpenJournalTicket`, `AccessJournalTicket`,
`ReadJournalHistory`, `AppendJournalInformation`, and `CloseJournalTicket`.
Open associates a stable dispatch key supplied by business code; it identifies
processing semantics, never Process/Ticket identity or a function pointer.

`CommandBuilder::execute_required(instruction)` composes existing `execute` and
`require_success`, returning the typed value and propagating ordinary failures
through existing blocks/recover. `execute` continues to expose inspectable
`InstructionResult<T>`; no other instruction semantics change. These operations
need no business Reservation: Journal serializes native access/maintenance under
its root mutex. This grants no business authorization and does not bypass Storage
execution constraints.

`RuntimeTicket` is a copyable Process value sharing one move-only native Ticket,
constructed only by trusted Open/Access. IR contains typed runtime references,
not native handles allocated at build time. Each Process execution creates its own
values. Calls, branches and loops reuse the existing ValueStore semantics; replacing
or destroying values releases references only. Handles may remain until Process
frame destruction, rather than exactly at block exit. There is no handle registry.
No cleanup implicitly closes an Open Ticket, including on ordinary/fatal failure.

Each Journal instruction reserves one of at most 64 `JournalEffect` observations
before invocation. It starts with conservative Unknown evidence, then retains
successful durability or the native JournalError/cause/evidence. Sequence may be
unknown; no extra history scan is required to populate it. `InstructionResult`
exposes this separately from authoritative effects. `ProcessCompletion` and
`RequestCoordinator::Completion::journal_effects` retain the observations; the latter
also survives fatal completion. JournalFatal retains its original exception cause
and classification. Evidence retention does not add public mutation or IPC fields.

## Business composition and future orchestration

Prefer justified granular native capabilities composed through Composite Commands.
Record Move now exposes destination publication, source removal and Catalog synchronization
through its [Composite Command](../../development/plans/domain-foundation-design.md#meaningful-composite-existing-record-move). The [Move integration](record-move.md) adds intent protection, continuation and automatic orchestration; native owners still enforce their invariants. Do not expose unchecked arbitrary filesystem mutations or mechanically
split every native operation. PreparedOperation/PreparedMove, mandatory phases,
universal RecoveryScope and a new business execution paradigm are not selected.
Local encapsulation/scopes/type-state remain techniques, not prescribed structures.

Move automatic discovery/dispatch belongs to RecoverySystem and lifecycle-injected polling in the existing RequestCoordinator, not business callers or Journal. There is no handler registry or dedicated Recovery thread; Save/Create reuse this orchestration; Directory Create also reuses it. [Bounded maintenance](lifecycle-maintenance.md) now shares the existing execution facilities; broader workflows remain deferred. Normal and recovery execution reuse business capabilities;
vanished runtime Processes are not blindly replayed. The
[resolved D35 Repository review](../backend-consolidation.md)
will evaluate residual ownership after business integration, not before it.

## First business integration

The [Record Move implementation](record-move.md) owns the concrete normal and
Recovery Composite structure, durable payload/Codec, validated receipt reconstruction,
owned-staging reconciliation, startup ordering, active-work coordination, bounded
retry and conservative service restrictions. It also qualifies RC verification and
records remaining limits. D31–D34 and the normative Catalog/model are unchanged.

## Directory business integration

[Directory Create](directory.md) shares exact-byte envelope association, discovery,
exclusive claims and Backend-originated bounded execution. Continuation runs before
ordinary Catalog initialization and retains restrictions for conflicts. Rename
keeps existing weak atomic replacement semantics without a distinct durable
completion obligation. Directory semantics remain outside Journal/Persistence.
