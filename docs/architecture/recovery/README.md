# Recovery System

**Status:** shared conceptual foundation retained; Backend R1 and the Journal
abstraction are designer-approved architectural directions. The
[standalone Journal foundation](journal-implementation.md) is implemented; broader
The first [Record Move business integration](record-move.md) adds automatic discovery/continuation and conservative service restrictions. Other business Recovery and orchestration remain deferred. [Backend architecture](backend.md) owns R1 infrastructure and business
boundaries; [Journal](journal.md) owns persistent work information management. This is a major
system-wide architectural concern, not a subordinate Repository feature or merely
a journal. The Reliability Contract Model is part of the Recovery System’s
conceptual design. Its [formal specification](reliability-contracts.md) owns formal
responsibility semantics; the [Recovery plan](../../development/plans/recovery.md)
owns delivery, retained requirements and prior mechanism proposals.

Shared [basic persistence protocols](persistence.md) provide atomic publication,
staging and durability independently of Journal, over [cross-platform I/O](../../contracts/io.md).
Backend Journal remains a separate capability within the same Recovery System.

## Contract-driven Recovery

Recovery is designed around Reliability Contracts rather than a predetermined
classification of failures, storage states or mechanisms. Begin with:

- What responsibilities does Folio undertake, and which participants undertake them?
- Under which circumstances do they apply?
- What constitutes fulfillment or violation?
- What can available evidence establish?
- Which mechanisms maintain the applicable guarantees under abnormal conditions?

Recovery maintains applicable Reliability Contracts under abnormal conditions,
including preservation of required information and handling interrupted or
uncertain state transitions. It need not restore an earlier state. Neither
rollback nor forward completion is a universal policy.

Structural validity alone does not establish successful recovery: a structurally
valid state can violate semantics, lose required information or leave an
obligation unfulfilled. Correctness criteria follow from the applicable RCs.
The initial [concrete Catalog](catalog/README.md) normalizes existing guarantees
and separates future/review-pending specifications. Existing declared guarantees
remain in force unless explicitly superseded by subsequent decisions.

## Conceptual model

$$
\mathcal M=(\mathcal C,\mathcal S,\mathcal T,\mathcal E).
$$

Contracts come first as the normative foundation:

| Element | Meaning |
| --- | --- |
| $\mathcal C$ — Reliability Contracts | Responsibilities and guarantees determining acceptable behavior; organized as the Reliability Contract Catalog |
| $\mathcal S$ — State | Information existing within the modeled system |
| $\mathcal T$ — State Transitions | Changes in system state and the responsibilities associated with them |
| $\mathcal E$ — Evidence | Facts that can be established to assess state, transitions and obligation fulfillment |

The tuple is a conceptual modeling foundation, not a C++ representation or a
requirement for four corresponding modules.

### State and transitions

Authoritative, derived, pending and runtime information are useful descriptions,
not a mutually exclusive or exhaustive partition. Applicable RCs determine
recovery requirements, rather than classification, storage location or lifetime
alone. A runtime Process can disappear while responsibilities associated with its
accepted work or authoritative effects remain relevant.

A logical business transition may pass through multiple intermediate physical
states. A state legitimate during execution may be unsuitable as a final or
indefinitely retained state. Model transitions and responsibilities, not only
static validity.

### Evidence and history

Actual history and available evidence are distinct. Inability to confirm a result
is not confirmation that it did not occur. The formal execution history in the
[Reliability Contract Model](reliability-contracts.md#execution-history) need not
be completely observed, recorded or persisted. Existing Mutation Evidence,
publication/durability distinctions and confirmation semantics remain valid;
they do not constitute the complete future Evidence Model, which remains open.

## System boundary and participants

The model covers the entire Folio System: Frontend, Backend and their interactions.
It does not prescribe one recovery implementation spanning all participants.

The **Backend** fulfills guarantees assigned to it, including applicable
authoritative-data and execution guarantees. Backend Recovery must not depend on
optional capabilities of any particular Frontend. Repository remains the owner of
authoritative persistence/filesystem access, not the owner of all Recovery.

A **Frontend** may provide draft preservation, reconnection or editing-state
restoration. Backend contracts must not unnecessarily prescribe its internals.
All Frontends comply with applicable API/protocol contracts; optional official
TUI capabilities do not automatically become requirements for every Frontend.
Existing official-Frontend draft requirements remain planned in NR-Draft.

**Interactions** are subject to RCs in their own right. Information may be
asymmetric. As an illustration, Backend acceptance of a Request, transmission of
an Acceptance response and Frontend receipt are distinct events. A responsibility
may apply before another participant can establish that fact. Different
participants may simultaneously hold distinct or overlapping responsibilities;
responsibility need not transfer exclusively. This example adds no new durable
acceptance guarantee.

No separate general participant observation model is required. Individual
Obligations can express receipt, awareness and other relevant conditions.

## Responsibilities and runtime representation

A Command, the commitment associated with acceptance, and its executing Process
are conceptually distinct. Loss of a runtime representation does not itself prove
that a responsibility was discharged.

The current [IPC](../../contracts/ipc.md#disconnection-and-lifecycle) and
[lifecycle](../../contracts/backend-lifecycle.md) contracts retain accepted work across
disconnect and attempt orderly draining. They do not establish durable execution
across Backend crashes. Whether Command Acceptance should entail such a durable
responsibility remains unresolved. Reservations and synchronized Catalog
publication do not establish crash atomicity, receipts or safe automatic replay.
IR ordinary-error handling is an execution construct, not the entire Recovery
System; fatal failures retain their established boundaries.

## Design scope and retained constraints

NR-Core is the initial implementation stage of the broader Recovery System. Its
initial implementation is intended for the Normal Repository; exact scope is not
finalized. The system-wide model does not authorize speculative Vault abstractions,
a general transaction framework or unrelated redesign. NR-Lifecycle, NR-Draft,
DO and VR extend relevant capabilities at their own gates.

Existing basic persistence protocols, ownership, Session Marker, Catalog, Revision, effects,
privacy and lifecycle guarantees remain in force. The
[delivery plan](../../development/plans/recovery.md) preserves their distinctions and
outstanding MUT/IPC/ENTRY obligations without claiming implementation of Recovery.

Two-sided durable preparation for future cross-Normal/Vault operations is retained
**provisionally**, pending RC-based review. It is not a finalized RC: necessity,
applicability and precise semantics remain open. Separate journals, a shared
transaction ID and universal complete planning are prior mechanism proposals,
not settled architecture; their rationale is retained in the
[Persistence contract](../../contracts/storage.md#planned-transactions).

## Unresolved design questions

These are open, not decisions to infer from examples or existing mechanisms:

- Workflow-specific delivery and evidence gates in the [Catalog review](catalog-review.md).
- Whether Command Acceptance entails durable execution responsibility across Backend crashes.
- Obligation Composition and derivation of higher-level guarantees.
- General Obligation Composition; the selected Assumption Assignment remains conjunctive.
- Detailed Execution History semantics, including incomplete histories and liveness evaluation.
- Detailed Correctness, Fault and Evidence Models.
- Recoverability conditions and limitations.
- Workflow-specific resolution authorization and intervention details within the
  selected Group B/C containment and service boundaries.
- R1 integration with execution, persistence and lifecycle, and discovery/dispatch orchestration.
- Journal integration and platform/repair refinements beyond the implemented
  [standalone foundation](journal-implementation.md).
- Further development-time tooling; initial YAML conventions are selected.
- Final NR-Core implementation and verification scope.

Earlier accepted-Command, storage-failure and other hypothetical guarantees are
illustrations, not normative RCs. Tests and implementation references supply
scoped evidence; they do not establish universal satisfaction. General Contract
Graph or executable RC frameworks are not requirements. The formal model keeps
Assumptions distinct from activation and from RC organizational boundaries.

## Parameterized responsibility specifications

The [revised formal model](reliability-contracts.md) supports Obligation families
$O(x)$ and independently reusable parameterized Assumptions. Applicability is
computed for each declared specification instance before universally requiring
its activated Guarantees; unrelated failures need not exempt other instances.
Parameters describe semantic instances/context, not new runtime IDs. State position
$i$ remains distinct from parameter instance $x$. Parameterless specifications
retain singleton-domain semantics. E-I–E-III select declaration-local `name`,
`symbol`, `domain` and uniform explicit application objects. The
[Catalog](catalog/README.md) records resolved arguments; D30 closes the final pending
external-invalidation proposals, while workflow refinements retain their own gates;
no existing Guarantee is silently changed.

## Concrete specification engineering directions

The [Catalog conventions](catalog/README.md) select YAML, symbolic IDs and recursive
predicate objects without changing the formal Obligation tuple or satisfaction.
The [review questions](catalog-review.md) distinguish selected principles from
incomplete concrete boundaries. No generic Commitment object, mandatory
establishment/discharge field, temporal DSL or runtime interpreter is introduced.

Established Information, Draft Information, Submitted Information, Reconciliation
Information and Derived Information are useful overlapping descriptions, not an
exhaustive partition or independent preservation rules. Catalog/Index are derived;
loss of a fully reconstructible projection is not itself authoritative information
loss. Authoritative Reconciliation resolves authoritative transitions, while
derived-state reconciliation aligns projections with authoritative facts.

Preserving information differs from fulfilling operation intent: a recoverable
Record at Source need not fulfill a protected Move to Destination. Preserving
intent need not preserve the original Process. Once a concrete durable completion
obligation activates, interruption alone does not discharge it, and unrestricted
rollback is not equivalent fulfillment. Completion-oriented Recovery must pursue
the required result under the applicable assumptions and specified discharge
conditions. Not all operations undertake identical completion responsibilities;
neither completion nor rollback is a universal policy independent of contracts.

Activation is operation-specific, not universally Acceptance, first write or a
transaction boundary. Durable Move intent/context may activate completion before
destination creation. Save needs the actual replacement information; persisting
that payload may itself establish activation without a separate journal write.
Frontend protection and Backend completion may overlap; assuming responsibility
does not automatically discharge another participant's protection.

The selected ordinary Replacement principle is weak interruption preservation:
an admissible previous OR intended replacement state remains recoverable in the
applicable interval/scope. It does not require retaining both or general Version
History. It excludes arbitrary intermediate payloads, loss of both states,
unrelated information loss, reversal of established durable success and abandonment
of stronger outstanding completion. Exact fault/activation/discharge boundaries
remain in review; current atomic primitives do not prove all physical histories.

Recovery Actions are part of Execution History and may themselves be interrupted.
Surviving responsibilities constrain repeated recovery; individual actions need
not each be idempotent, nor does infinite interruption imply eventual success.
A valid structure alone cannot establish that those responsibilities are fulfilled.

Protocol messages are not intrinsically protected business information. Preserve
facts needed for outstanding duties rather than every original message.
Acceptance establishes admission, not persistence; a final Response can establish
outcome facts. Neither implies universal persistent receipts, historical ledgers,
deduplication or exactly-once execution. Latest timestamps do not select authority;
discovery of recoverable information does not authorize its application.

Review activation coverage: could implementation avoid a proposed activation while
performing effects that the intended protection should constrain? Add concrete
obligations where required. This is an engineering guideline, not a mathematical
axiom or mandatory establishment/preservation/fulfillment decomposition.

Mechanisms retain implementation freedom. Official draft requirements do not
prescribe Vim swap thresholds, timers, checkpoint frequency or naming for all
Frontends. Emacs and other Frontends may fulfill their undertaken duties differently.
The approved Journal abstraction is available persistent information infrastructure,
not a universal operation representation. Action Plans remain an unselected mechanism.
Backend obligations do not rely on optional Frontend protection except for a
specifically scoped workflow. Unfinished checkpoint, submission, completion and
workflow-specific service-resumption prerequisites remain concrete specification
questions within the selected conditional restoration direction.

## Initial Fault Coverage

**Selected target responsibility policy (2026-11-30), not implementation satisfaction
or a completed formal Fault Model.** “Covered” means the fault alone does not
exclude the relevant responsibility from its Applicability Domain. It neither
activates every Obligation nor promises automatic repair or completion of every
interrupted operation. Actual applicability remains instance-specific.

| Fault or condition | Safety and preservation direction | Completion direction |
| --- | --- | --- |
| Frontend abnormal termination | Covered where applicable | Determined by concrete responsibilities |
| Backend abnormal termination | Covered where applicable | Applicable durable completion responsibilities survive |
| External forced process termination | Covered where applicable | Applicable durable completion responsibilities survive |
| OS failure or power loss | Covered subject to applicable storage semantics | Completion under applicable liveness assumptions |
| IPC disconnection | Covered | Disconnect alone does not discharge accepted or durable responsibilities |
| Response loss | Covered | Concrete reconciliation responsibilities determine required handling |
| Interrupted persistence or replacement | Covered | Operation-specific completion responsibilities apply |
| Temporary storage exhaustion | Covered | May depend on eventual external resource availability |
| Temporary storage unavailability | Covered | May depend on eventual external resource availability |
| Repeated Recovery interruption | Covered | Completion under applicable liveness assumptions |
| Indefinitely repeated external forced interruption | Applicable preservation remains required | No unconditional eventual-completion guarantee |
| Permanent physical storage destruction | No general disaster-recovery guarantee beyond selected storage fault coverage | No unconditional completion guarantee |
| Uncoordinated external authoritative modification | Independently applicable containment and safety remain | Concrete operation-specific treatment |
| Folio-owned implementation defects | Not generally excluded by assumptions | Remain subject to applicable guarantees |

### Physical storage boundary

The initial system need not provide independent storage-media redundancy or general
disaster recovery after arbitrary physical destruction of its permitted storage
dependencies. Process termination, OS failure and power loss remain within target
coverage for applicable durable preservation. Respect documented platform durability
semantics; exact permitted storage failure domains and protection intervals require
concrete specification.

Target RCs, external platform capabilities, mechanisms, implementation satisfaction
and verification evidence are distinct. Do not weaken a target merely because a
current platform mechanism is insufficient. Existing atomic replacement and POSIX/
Windows synchronization do not prove every target guarantee. The [I/O contract](../../contracts/io.md),
[Storage contract](../../contracts/storage.md) and [platform verification policy](../../development/status.md#platform-release-verification-policy)
retain their limitations and outstanding work, including ancestor/bootstrap
durability. A documented failure or lack of capacity does not itself violate
Conforming Storage Semantics; Folio omitting synchronization is a Folio failure.

### Liveness boundary

Concrete eventual-completion duties may depend on appropriate storage semantics,
absence of excluded external irreversible destruction, eventual external service
resumption, external execution opportunities and specified external resources.
These are potential conditions, not mandatory assignments to every liveness duty.
Eventual resumption allows repeated interruption before an eventual sufficiently
stable execution opportunity; it assumes neither successful initialization nor
successful Recovery. Stable-opportunity and progress strength need concrete refinement.

No unconditional eventual completion is required under indefinitely repeated
external forced interruptions or permanently unavailable external resources.
Absence of applicable liveness does not permit discarding protected information.
Internal Reservations, locks, scheduling, Recovery work selection, business identity
conflicts and Ownership prerequisites are not external resource availability.
Ordinary accepted-work draining retains its attempt/safety semantics and does not
become an unconditional termination guarantee.

## Authoritative Recovery boundaries

Group B selects the [Move, Save, Create, discharge and authorization/conflict
entries](catalog/review.yaml) as future responsibilities, with operation-specific
semantic domains and explicit application arguments. D30 resolves the external-
invalidation boundary under Policy A. Their YAML owns the
concrete predicates; this section explains their boundaries. Durable intent or
payload establishment, authoritative completion, derived-state consistency and
outcome confirmation are distinct. Existing API success still additionally requires
necessary Application synchronization under the [Mutation contract](../../contracts/mutations.md#results-and-evidence);
this separation does not weaken successful-response semantics.

Same-location Move retains its existing no-op behavior and does not require a
placement transition. For non-trivial Move, context protection begins at durable
intent establishment, including interruption before placement changes. Current-state
and strict expected-Revision modes remain distinct. Recovery respects original
permission/Revision semantics and cannot recreate missing Entries/Children merely
because it found retained context. Later authorized placement changes or Saves do
not retroactively invalidate already completed operations.

Create determines and protects its intended identity when durable responsibility
is established; fulfilling that same responsibility cannot generate unintended
additional independent Records. This is not recognition of separately submitted
requests as the same intent, universal exactly-once execution, receipts or historical
lookup. Save uses existing weak Replacement Preservation without permanent
previous-version retention, while durable completion additionally protects the
actual replacement. Persisting the payload may itself establish responsibility;
no separate journal or durable plan before payload persistence is required.

### Directory scope

Existing Directory identity, non-overwrite, Revision and authorized replacement
contracts continue to apply. [Backend Directory Recovery](directory.md) implements
Create protection with an explicit durable-envelope activation before physical
folder establishment, complete-folder publication and automatic continuation.
Fulfillment requires durable identity and metadata, never a bare folder. Rename
retains its logical-name-only, exact-Revision atomic replacement semantics; no
separate durable Rename completion obligation is inferred from Record Save.
The YAML Catalog remains unchanged: its general Directory activation/liveness and
Rename-completion review questions are not silently rewritten by these concrete
implementation choices. Directory lifecycle remains NR-Lifecycle work.

### Applicability and discharge

For an instantiated Obligation, $h\notin\mathcal D_{O(x)}$ means its Guarantee is
not required by that qualified satisfaction relation for that history. It does not
establish an event or fact discharging an outstanding responsibility. Applicability
and discharge are distinct under the existing model; independent preservation,
containment and truthful reporting may remain required when eventual completion
is outside its domain.

The discharge contract in YAML supplies the integrity conditions for any permitted
non-completion resolution. It grants no general cancellation interface or blanket
right to abandon or supersede. Concrete workflows must establish such permission;
missing evidence, unavailable resources, assumption failure and interruption alone
are not authorization. No previously successful effect may be reversed through an
otherwise impermissible discharge action.

### Relevant external changes

Folio need not automatically complete an interrupted operation despite arbitrary
relevant uncoordinated external changes invalidating its prerequisites. The scope
is the individual operation and its authoritative prerequisites, not unrelated
Dataset changes. Such invalidation leaves the responsibility unresolved until
fulfillment or legitimate discharge, with independently applicable preservation,
containment and truthfulness intact; it never authorizes destructive conflict
resolution. Ordinary out-of-session editing retains its existing treatment.

Coordinated Authoritative Storage Access covers specified managed-access intervals;
bypassing that coordination boundary is unsupported interaction or misuse. Its
interval is not extended over Backend downtime. Otherwise permitted out-of-session
editing is not necessarily misuse, but may invalidate a particular outstanding
operation's authorization or authoritative prerequisites. The separately established
[completion-prerequisite Assumption](catalog/assumptions.yaml), approved in
[D30](../decisions.md#d30--external-invalidation-and-catalog-closure), governs that
operation-specific completion boundary, not a universal external-editing ban.

Policy A — No External Invalidation excludes a completion history when relevant
external invalidation occurs while its durable responsibility remains outstanding.
Later restoration does not retroactively satisfy the complete-history condition;
no general eventual-completion guarantee under eventual prerequisite stability is
selected. Unrelated/harmless changes, process or OS failure alone, Folio defects,
Folio-managed API mutations and changes after responsibility resolution do not
violate this condition. Supported API requests remain subject to Folio-owned
admission, authorization, concurrency and responsibility management.

Failure of this Assumption does not discharge or erase a responsibility. Independent
preservation, authorization, containment, truthful reporting and non-abandonment
remain applicable under their own assignments. Once authorized progress becomes
possible again, earlier conflict cannot justify indefinitely neglecting available
work. No destructive overwrite or unsupported success claim is authorized.

## Reconciliation and service boundaries

Group C's [YAML requirements](catalog/review.yaml), approved in
[D27](../decisions.md#d27--reconciliation-and-service-responsibilities), distinguish:

| Property | Meaning |
| --- | --- |
| Authoritative Integrity | Authoritative information satisfies applicable structural and semantic constraints. |
| Responsibility Resolution | An established responsibility is fulfilled or legitimately discharged. |
| Derived-state Consistency | Projections satisfy their applicable consistency contracts. |
| Outcome Knowledge | A Participant has sufficient evidence for a specified operation outcome. |

None implies the others in general. A valid structure or successful Full Refresh
alone cannot resolve a Move responsibility. An outstanding responsibility need not
mean current structural inconsistency. Historical completion need not leave its
result current after later authorized modifications, and does not establish
Frontend confirmation. Unknown history can coexist with valid current state.
These are specification distinctions, not additional mathematical objects or a
mandatory runtime representation.

Recognition concerns actual durable responsibilities, including undiscovered ones.
When evidence is missing or inaccessible, dependent behavior may need conservative
restriction rather than a successful identification of every operation. Empty
Assumption assignments require withholding unsupported conclusions, not retrieval
of physically unavailable evidence. Blocking facts, missing evidence, interruption
and Assumption failure do not discharge responsibilities. Operation-specific Group B
completion and retention already supply continuation across interruption; Group C
adds non-abandonment of available authorized progress without a second general
completion guarantee. No scheduler, retry interval, work order, duration bound or
completion during initialization is selected.

### Service restriction and restoration

**C-I:** scoped restrictions are permitted when correctness and isolation, including
indirect dependencies, can be established. The initial implementation may restrict
globally. Existing global Catalog Inconsistent restrictions on ordinary mutations
and Index persistence remain binding even if a narrower Recovery scope is isolated.
Service admission concerns behavior dependent on preconditions, not IPC Acceptance;
checked execution-time validation need not precede Accepted.

| Service | Boundary under unresolved Recovery |
| --- | --- |
| Ordinary Mutation | Restrict when applicable safety cannot be established. |
| Authoritative Record Load | Require established read semantics. |
| Metadata Browse | Preserve snapshot and inconsistency-warning semantics. |
| Catalog Check / Refresh | Existing preconditions apply; neither certifies responsibility resolution nor authorizes authoritative repair. |
| Recovery inspection / authorized resolution | Not inherently prohibited; authorization and mutation constraints apply. |
| Diagnostics | Truthfully report established facts and uncertainty. |

These permissions do not require every service to remain available under every
fault. No new Recovery Mode or readiness-state enumeration is required.

**C-III:** remove a particular Recovery-induced restriction eventually once its
justification has disappeared and removal prerequisites become and remain satisfied,
under applicable external progress conditions. Activation tests current prefix
facts; continued prerequisites are temporal Guarantee conditions. Renewed legitimate
justification can prevent removal, while speculative future justification cannot
excuse indefinite restriction. Independent restrictions may remain. No bounded
restoration time or automatic conflict resolution is required.

Derived reconciliation retains authoritative-source, validated candidate, retained
immutable snapshot, failed-inspection and classified-divergence distinctions.
Inaccessible sources cannot be treated as absent. Full Refresh may restore Catalog
Ready under existing conditions; Scoped Refresh cannot clear global Inconsistent.
Check is not a consistency certificate. None establishes all responsibilities
resolved. Services may rely only on appropriately consistent information; these
requirements do not prescribe globally serialized Recovery/reconciliation phases.

### Outcome interpretation and intervention

**C-II:** require evidence-based classification, uncertainty handling and justified
workflow-specific reconciliation, without universal historical outcome lookup.
Backend and Requesting Frontend each owe their own assessment duties. Existing
NotApplied, Applied, PartiallyApplied and Unknown semantics remain unchanged;
NoMutationResponse is a Frontend observation, not confirmed Backend Unknown.
Current-state equivalence alone does not prove historical execution; insufficient
evidence does not prove no effect. MutationId remains correlation only.

Authorized continuation of an outstanding durable responsibility differs from
replaying an independently submitted operation with uncertain outcome. Continuation
may use its established authorization; uncertainty alone cannot authorize replay.
No receipt ledger, general deduplication, durable Acceptance, persistent response
delivery or universal historical retention is required. Retain evidence needed by
outstanding duties; no indefinite retention is imposed after all applicable duties
are legitimately resolved. D28 selects evidence-based authoritative protection as a possible Frontend
preservation discharge basis; content equality alone is insufficient.

Structural validity does not imply authorized resolution. Removing a conflicting
representation merely to rebuild Catalog or restore service is not authorization.
Independent protection and Group B discharge boundaries continue to apply. Required
additional authorization workflows remain open; no conflict-resolution UI or command
is mandated.

Core recognition, containment, readiness, authorization and truthful interpretation
have no liveness Assumptions. Relevant external progress, actual-interruption
resumption and resource availability applications for non-abandonment/restoration
now use explicit ordinary/post-interruption bindings. They exclude no Folio-owned work-selection,
deadlock or starvation defect and require no restart in a normal execution. Existing
projection contracts supply authoritative basis and publication safety; their
Recovery application introduces no new Assumption exemption for false readiness.
D30 establishes the tenth Assumption only for operation-specific completion;
these independent Group C assignments remain unchanged.

## Frontend Preservation boundaries

[D28](../decisions.md#d28--frontend-preservation-responsibilities) and the
[Catalog](catalog/README.md#group-d-consolidation) own the selected Group D future
requirements. Ordinary editing may have an unprotected window under a meaningful
checkpoint policy; no bounded-loss setting is selected. Established durable
protection survives runtime termination and Backend unavailability. Official
content submissions must obtain exact-version protection and reconciliation context
before transmission, even if preparation was skipped or resources are unavailable.
Backend responsibilities remain independent of Frontend preservation.

Discharge requires scoped evidence of authoritative protection, valid abandonment,
legitimate protected supersession or another established workflow condition.
Matching current content alone is insufficient; historical execution need not be
proved to discharge information protection where adequate independent evidence
exists. A later durable draft may supersede ordinary prior-draft protection while
submission duties for the earlier version remain. Cleanup must respect every
independent responsibility. Voluntary release of the last effective representation
requires sufficient alternative protection or authorized abandonment; navigation
and orderly exit do not imply Discard.

Actual outstanding protected drafts, including undiscovered ones, must eventually
be accessible under applicable external conditions. Restore is distinct from Apply;
authorization, Revision, Ownership and compatibility remain binding. Inaccessible
evidence does not authorize abandonment or a no-draft claim. Age alone does not
end protection; permanent edit history is not required. No persistence format,
Editor architecture, checkpoint settings or restoration interface is selected.
Current Viewer and session-state retention do not implement durable draft recovery.
The [Vim reference](../../development/plans/application.md#draft-preservation-behavior-reference)
is non-normative future behavior guidance.

## Catalog consolidation checkpoint

[D29](../decisions.md#d29--catalog-parameter-and-application-representation) records
E-I–E-III. The Catalog uses individual declaration symbols and explicit semantic
application arguments; RC-level shorthand and bare-ID Assignment syntax are retired.
Ordinary and explicitly interruption-paired liveness duties cover zero or multiple
interruptions without changing the resumption Assumption. Independent safety and
preservation have no new liveness conditions. Binding is ordinary application under
the existing model, not a runtime representation or new relation.

The [remaining review questions](catalog-review.md) retain workflow-specific
refinements and deferred scope. D30 resolves the final general external-invalidation
blocker: ten established Assumptions and all concrete applications now provide a
sufficient normative foundation for Recovery System Architecture. Specific delivery
and evidence gates still apply; readiness is not implementation satisfaction or
complete specification of every future feature. D30 itself authorized no architecture or implementation. Subsequent R1 approval
selected the [Backend](backend.md) and [Journal](journal.md) directions. Subsequent
explicit authorization implements the standalone Journal foundation only, without
changing RCs or establishing business Recovery satisfaction.

## Record Save and Create implementation

[Save/Create Recovery](record-write.md) defines the implemented protected-envelope,
Journal association, validated continuation and automatic orchestration protocols.
The normative Catalog remains unchanged; verification and platform limits are qualified.
