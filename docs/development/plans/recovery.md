# Recovery design and delivery plan

**Status:** Backend R1 and the Journal abstraction are approved architectural
directions, implemented through D35. The current Backend Record/Directory Recovery,
orchestration and maintenance implementation stage and obligation-level audit are
**formally closed conditionally for macOS on 2026-12-04**. Retained evidence gaps
are not unconditional RC satisfaction or multi-platform acceptance.
The canonical [Recovery System](../../architecture/recovery/README.md) owns system-wide
foundations; the [Reliability Contract Model](../../architecture/recovery/reliability-contracts.md)
owns formal semantics. This plan owns delivery gates and retained requirements,
not a competing Repository-centered Recovery architecture.

Single-file atomic writing, mutation failure classification and internal Session
Marker lifecycle are implemented. Compound Recovery, Trash and Frontend draft
recovery are not implemented. The [R1 Backend architecture](../../architecture/recovery/backend.md) and
[Journal abstraction](../../architecture/recovery/journal.md) select infrastructure
boundaries and logical Ticket semantics. The [foundation design](../../architecture/recovery/journal-implementation.md)
records the implemented native interface and persistence protocol. Orchestration
placement is implemented in RecoverySystem using RequestCoordinator; earlier complete-plan proposals remain unselected. See [Storage](../../contracts/storage.md) for existing guarantees.

## Conceptual design checkpoint

Reliability Contracts determine required behavior under abnormal conditions.
Neither rollback nor forward completion is universal; structural validity alone
is insufficient. The model covers Backend, Frontends and interactions without
requiring a shared implementation or prescribing optional Frontend capabilities.
Existing requirements below retain their scope; official TUI draft requirements
are not automatically mandatory for all Frontends.

The [open design questions](../../architecture/recovery/README.md#unresolved-design-questions)
include [concrete Catalog review](../../architecture/recovery/catalog-review.md),
durable Acceptance, Composition, history/liveness,
Correctness/Fault/Evidence, recoverability, policy, architecture/persistence,
specification tooling and final NR-Core scope. Prior illustrative guarantees are
not normative RCs. Existing MUT, IPC and ENTRY follow-ups remain with their
contract owners; this checkpoint neither closes them nor authorizes code.

Group B and Group C responsibility directions are designer-approved in
[D26](../../architecture/decisions.md#d26--authoritative-recovery-responsibilities)
and [D27](../../architecture/decisions.md#d27--reconciliation-and-service-responsibilities).
The Catalog owns their future predicates; workflow-specific refinements and
implementation gates remain open. Group D directions are selected in D28; A–D are complete at the
approved responsibility-direction level. E-I–E-III representation and scoped applications are consolidated in
[D29](../../architecture/decisions.md#d29--catalog-parameter-and-application-representation);
[D30](../../architecture/decisions.md#d30--external-invalidation-and-catalog-closure)
resolves the final general blocker under Policy A. The Catalog is ready as the
normative architecture foundation, with workflow-specific delivery gates retained.
Catalog closure itself selected no architecture. Subsequent R1 approval selects
the linked Backend and Journal directions. Subsequent explicit authorization
implements only the standalone Journal foundation, without business integration.

## Command Process boundary

The [Command System](../../architecture/command-system.md) does not create a durable
execution engine by itself. Business completion and multiple authoritative effects
are separate; preserve Unknown and evidence through handled failures and missing
confirmation. Reservations/coordinated Catalog publication do not provide crash
atomicity. DF supplies execution/result foundations; NR-Core/DO/VR define durable
preparation/reconciliation for concrete operations, including the implemented guarded composite Save.
No receipt, deduplication, automatic replay or rollback is inferred. A Command,
its acceptance commitment and its runtime Process are distinct. Whether future
Acceptance entails durable responsibility across Backend crashes is open; current
disconnect retention and orderly draining establish no such crash guarantee.

## Work Package scheduling

The [roadmap](../roadmap.md) distributes this design across NR-Core (authoritative
safety), NR-Lifecycle (Delete/Trash/Restore), NR-Draft (editing recovery alongside
NA), DO (expanded ownership compounds) and VR (Vault-aware extensions).
A generalized engine for every future operation is not an early-use prerequisite;
every exposed operation still needs guarantees matching its actual failure modes.
Design the needed increments at their gates; no exactly-once, safe automatic replay
or crash-atomic compound guarantee follows from sequential Mutation execution.

## Separate mechanisms

| Mechanism | Purpose | Planned delivery |
| --- | --- | --- |
| OS lock | One active authoritative owner; OS releases ownership after process death | Implemented with Backend lifecycle integration |
| Durable Session Marker | Previous session may have left stale Index | Implemented internally in Phase 3.4.3 |
| Journal (standalone foundation) | Persistent work information with append-only Ticket History and explicit durable closure | Native foundation, Execution instructions, POSIX provisioning and Record/Directory integration complete; broader workflows deferred; business modules determine required protection |
| Frontend draft / pending request | Preserve user edits and uncertain acknowledged outcomes | NR-Draft co-designed with NA; Vault extension in VR |

None replaces Catalog synchronization or another mechanism. The table distinguishes
implemented mechanisms from approved future capabilities; it is not an exhaustive Recovery
architecture. Marker and required durable recovery information, including applicable
journals/drafts, belong in durable state, never independently clearable Cache.
A lock file's existence alone proves neither a live owner nor a previous clean exit.

## Existing session-safety foundation

OS ownership and the durable Session Marker are implemented with Backend lifecycle
integration. They are distinct: locks provide live exclusivity, while a previous
Marker causes Catalog reconstruction. Neither provides per-mutation receipts or
repairs compound authoritative conflicts. The authoritative details are
[Storage session safety](../../contracts/storage.md#session-lifecycle--implemented-internal-support),
[platform durability limits](../../contracts/storage.md#durability-scope), and
[Backend sequencing](../../contracts/backend-lifecycle.md#backend-lifecycle-call-flow--implemented).
Future Recovery must preserve these contracts rather than redefine Marker cleanup.

## Normal Trash and compound recovery — Decided/Planned

NR-Lifecycle provides Trash/Restore with the NR-Core guarantees its operations
require before those workflows are exposed. NA Editor design/implementation and
NR-Draft recovery can proceed together; completion of all generalized Recovery is
not a prerequisite. Establish operation-specific guarantees, necessary durable
preparation and candidate/reconciliation contracts at the operation's design gate.
Universal complete planning and earlier concrete journal mechanisms remain prior
proposals; R1 approves only the linked Journal abstraction; required information must be preserved before dependent changes.
Single-file atomic writes do not automatically require a transaction Journal. Moves
and Directory operations already expose partial completion; do not silently roll
back or repair them.

Nonempty Directory deletion/restore semantics, Journal format, idempotency, interruption points, and user-resolution rules remain Open/Deferred. Recovery data must survive Cache cleanup. No current code implements Trash or permanent deletion.

## Frontend drafts and pending operations

Preserve three distinct states: unsubmitted local edits; submitted requests without acknowledged outcome; acknowledged authoritative persistence. Backend may publish and then disconnect before acknowledgment. Absence of acknowledgment is not failure.

Reconciliation should be largely automatic and safe: no blind mutation retries, duplicate creation, or silent overwrite. Prevent conflicts using Revision/dependency validation and execution Reservations, with exclusive editing as a separate default policy. DF implements exact-content Revision checks on affected existing writes and retains one temporary write worker. Preserve disconnected editing work while suspending unsupported Backend-dependent actions; reacquire applicable permissions and consult authoritative state after reconnect. Avoid user prompts for conflicts caused solely by internal failures where safe resolution is possible.

MutationId and confirmed-versus-unconfirmed result semantics are implemented; see the [Mutation contract](../../contracts/mutations.md#results-and-evidence). Separate Request IDs and the persistent Draft reconciliation algorithm remain open. DF implements exact-content Revision representation and stale-write rejection; advanced conflict presentation and dependency rules remain NA/NR-Draft work. Restoring a Draft to a buffer does not apply it to authoritative data; unpersisted content is not automatically conflict-free. Current-state equivalence does not prove that a particular Mutation executed. Durable drafts must remain writable while Backend is unavailable and live in the Recovery area, not Cache.

Group D future requirements are owned by the [Catalog](../../architecture/recovery/catalog/README.md#group-d-consolidation)
and [D28](../../architecture/decisions.md#d28--frontend-preservation-responsibilities).
Exact submission protection precedes transmission; voluntary release requires
protection or valid abandonment. Protected drafts require eventual authorized access,
not automatic Apply. Latest legitimate draft supersession is allowed without
abandoning independent submission duties. Age alone cannot discard unresolved data.
The [Vim behavior reference](application.md#draft-preservation-behavior-reference)
guides future behavior discussion without prescribing checkpoint settings.

## Vault extension and security

Vault-related drafts must be encrypted before durable persistence. A Frontend may hold displayed/edited plaintext but must not possess Vault decryption keys. It must be able to encrypt recovery drafts without decryption capabilities. Mechanism, key distribution, and recovery decryption protocol are deliberately deferred; do not pick a cryptosystem here.

Vault-aware Recovery extends the relevant Normal Recovery foundations, without
selecting a Vault Journal representation now. Preserve two-sided durable preparation for
future cross-Normal/Vault operations provisionally, pending RC-based review of its
necessity, applicability and precise semantics. It is not a finalized RC. The prior
proposal prepared Normal and Vault intent before coordinated mutation, using
separate journals with a shared transaction ID, to retain cross-domain context if
execution was interrupted. Those mechanism choices and universal complete planning
are subject to reconsideration; see [Persistence](../../contracts/storage.md#planned-transactions).
Do not put sensitive Vault plaintext in unencrypted recovery information. Vault
lock state, encrypted candidates and two-sided failure handling require later
design with [Vault](vault.md); no speculative Vault implementation is authorized.

## Entry Migration boundary

[ENTRY-MIG-01/02](../../contracts/storage.md#compatibility-follow-up-work) track
required historical and Vault-aware Migration. Persistent conversion will need
explicit data-preservation and failure-recovery rules; those rules are not yet
designed. Migration is distinct from rebuilding Catalog/Index, replaying an
unconfirmed Mutation, or restoring a Frontend Draft. Compatible reading may avoid
conversion, but does not establish safe editing or remove the Migration obligation
for incompatible historical data.

## Domain lifecycle and compound operations

[Lifecycle](../../domain/lifecycle.md) owns business vocabulary: Cancel is not
deletion or Trash; Delete is associated with temporary Trash retention and original
ownership-representation removal. Archive is separate and undesigned. This plan's
Trash/Restore work must respect those meanings rather than rename Delete to Cancel.

Owner/descendant deletion, Extract Subtree, ownership-representation updates,
relevant title/state propagation and low-priority URI path maintenance may reuse
future compound planning/recovery foundations. Current basic persistence protocols, Mutation Evidence,
scheduling, Session Markers and Catalog reconciliation do not implement those
compound guarantees. RequestCoordinator's temporary sequential Mutation worker and
scoped multi-resource Reservations do not establish crash-atomic multi-Record
transactions or a durable Batch engine.
Action History remains meaningful contextual facts, distinct from recovery intent.

Retention/Restore, partial application, traversal/reservation/publication boundaries,
recovery candidates and coordinated Normal/Vault work require later design.
Preserve the provisional two-sided preparation requirement for later review and the
existing encrypted recovery constraints. The
[domain register](domain-decisions.md#lifecycle-and-compound-consistency) owns the
remaining business decisions; no cascade/extraction implementation is authorized.

## Initial concrete Catalog drafting

The [YAML Catalog](../../architecture/recovery/catalog/README.md) normalizes existing
responsibilities and separately records approved future, candidate and incomplete
specifications. The [review agenda](../../architecture/recovery/catalog-review.md)
owns the consolidated concrete questions, not an implementation plan. Group B
Authoritative Recovery responsibilities are designer-selected in the Catalog;
all applications, including the tenth Assumption under D30, are resolved;
specific Directory/discharge and workflow evidence refinements remain unresolved. Group C reconciliation/service directions are selected in D27; Group D
Frontend preservation is selected in D28; E-I–E-III are selected in D29. R1 now
selects the linked Backend infrastructure and Journal abstraction; the foundation implements native persistence; D34 adds Execution and POSIX lifecycle
provisioning, with completed business/orchestration scope and retained limits listed below. Selected
YAML/predicate/ID conventions replace the formerly undecided representation;
general tooling and Fault/Evidence models remain open. Preserve the temporary
inventory while its useful evidence is not fully consolidated. NR-Core now has a
completed Record/Directory Backend implementation and obligation audit; broader
workflows and retained verification qualifications remain separately gated. Catalog breadth does not expand its delivery scope.


## Remaining R1 design work

[D31](../../architecture/decisions.md#d31--backend-recovery-r1-and-journal-abstraction)
records approval. The architectural owners are [Backend R1](../../architecture/recovery/backend.md)
and [Journal](../../architecture/recovery/journal.md). The
[standalone implementation design](../../architecture/recovery/journal-implementation.md)
owns the completed native API, format, persistence/evidence, bounded history,
concurrency and explicit reclamation. The
[I/O investigation](../reports/journal-io-investigation.md) records D32 separation
and remaining Entry reconciliation questions. Shared [basic persistence](../../architecture/recovery/persistence.md)
is implemented independently of Journal.
Future work below is not authorized merely by this plan.

| ID | Category / status | Completion condition and gate |
| --- | --- | --- |
| REC-EXEC-01 | Required functionality / foundation implemented | D34 provides required-success/inspectable Journal instructions, Process-local shared runtime Ticket references and separate ordinary/fatal Journal evidence retention. Concrete business composition and workflow-specific local enforcement remain REC-BUSINESS-01. |
| REC-DISPATCH-01 | Complete for current Record/Directory scope | RecoverySystem discovers inactive supported Tickets and self-contained Save/Create envelopes; existing RequestCoordinator executes bounded Composite attempts with exclusive coordination, rotating selection and periodic retry. Broader workflow dispatch remains deferred; no registry or dedicated thread. See [Move](../../architecture/recovery/record-move.md). |
| REC-LIFETIME-01 | Complete for current Record/Directory scope | POSIX ownership and Journal precede Move assessment and ordinary Catalog initialization. Restricted Serve retries unresolved work without advertising unsupported readiness; successful reconciliation restores service. Explicit drain/finalization and root isolation remain. Windows protection remains unavailable; REC-PLATFORM-01 applies. |
| REC-BUSINESS-01 | Complete for current Record/Directory scope; future workflows separate | [Move](../../architecture/recovery/record-move.md) now establishes durable intent, validates/reconstructs continuation, preserves independent evidence and explicitly closes after authoritative/projection completion. Verification remains qualified to exercised assumptions/scenarios. [Save/Create](../../architecture/recovery/record-write.md) now implement protected envelopes and operation-specific continuation; [Directory](../../architecture/recovery/directory.md) now implements its Create boundary and existing Rename replacement semantics; retain normative liveness and broader workflow gates. |
| REC-RESULT-01 | Required functionality / design pending | Existing Backend results audited; retain broader public durable-work reporting and cross-role IPC design questions independently of AuthoritativeChangeStatus, including failure after durable work establishment. No public IPC change is implied by stage closure. |
| REC-IO-01 | Implemented for selected business protocols / broader resolution deferred | Move and protected Entry writes implement justified owned-artifact inspection and continuation in NormalRepository/business Recovery, retaining conflicting or ambiguous information. D34 shared Persistence remains Journal/business independent. A general mutable Entry artifact resolver is not selected; residual intervention and platform gaps remain explicit. |
| REC-STORAGE-01 | Required functionality / implemented; platform verification pending | D33 single-file Ticket storage replaces the provisional directory/Event layout: bounded integrity framing, direct append, validated-prefix reconciliation under documented storage assumptions, shared runtime metadata and whole-file reclamation. See [implementation and limitations](../../architecture/recovery/journal-implementation.md). No replacement engine, index, segmented store or isolated cache optimization is pending. Native Linux verification and Windows durability remain REC-PLATFORM-01; supported Open repair is complete under REC-REPAIR-01. Remaining workload/resource-bound evidence is retained. |
| REC-MAINT-01 | Implemented / platform verification pending | Existing Recovery execution invokes bounded whole-Ticket maintenance (16 examined, four removals), after envelope reconciliation; healthy cadence 30 seconds, restricted retries one second. See [lifecycle policy](../../architecture/recovery/lifecycle-maintenance.md). No scheduler, compaction or persistent retention service. |
| REC-PLATFORM-01 | Required functionality / verification pending | Before platform delivery: native Linux verification; a reviewed Windows directory/ancestor durability protocol before enabling Journal there. Unit/syscall tests alone do not certify power-loss safety. |
| REC-REPAIR-01 | Required functionality / supported Open establishment implemented | Explicit Journal reconcile_open promotes complete valid allocator stages and durably discards recognizable incomplete prepublication prefixes under exclusive-root/intact-prefix assumptions; preserves malformed/unsupported/conflicting information. Move discovery invokes it; generic Entry resolution remains REC-IO-01. |
| REC-PRIVACY-01 | Required functionality / future workflow | Before Vault adoption: protection/key/compatibility policies; before planned Batch continuation: workflow-specific durable information, authorization and scheduling requirements. Neither workflow is implemented. |
| REC-REPOSITORY-01 | Resolved by D35 | Retain NormalRepository as authoritative Normal Storage; dissolve general Access/Mutation dispatch components, explicitly own EditLocks and align CatalogMaintenance with Catalog infrastructure. No universal Repository or Native Operation Layer. |
| REC-MAINT-NAME-01 | Resolved | Journal maintain uses removal_budget for whole-Ticket removals, bounded by the Ticket namespace limit. |
| REC-TERM-01 | Resolved | RequestCoordinator::Completion denotes runtime request-completion/synchronization state, distinct from persistent Journal Tickets; no forwarding alias retained. |

Move native granularity and protected composition are implemented as described in the
[implementation design](domain-foundation-design.md#meaningful-composite-existing-record-move).
[Move Recovery](../../architecture/recovery/record-move.md) now implements the first
REC-BUSINESS-01 workflow with the minimum REC-DISPATCH-01/REC-LIFETIME-01 support.
Its source-grounded audit is complete; retain its verification limits and remaining
platform evidence before broadening business integration. Native capability granularity,
authorization and local protection must agree before business usage. Workflow authorization, evidence sufficiency, Create association,
abandonment/supersession and Directory activation/completion retain their
[Catalog delivery gates](../../architecture/recovery/catalog-review.md).
Frontend architecture and concrete checkpoint settings remain separate NR-Draft work.

## Record Move integration checkpoint

Production Move protection, versioned payload Codec, validated continuation,
operation-associated staging reconciliation, startup assessment, active-work
coordination, periodic bounded retry and conservative restriction/restoration are
implemented. See the [canonical design](../../architecture/recovery/record-move.md)
and [verification status](../status.md#record-move-recovery). No normative Catalog
status is changed by this checkpoint. REC-RESULT-01 still governs broader public
durable-work reporting; no IPC changes are included. REC-IO-01 remains for general
Entry artifacts beyond Move's proved staging association. Automatic bounded maintenance is implemented.
The subsequent [Save/Create integration](../../architecture/recovery/record-write.md) is implemented; Vault and broader business integration remain deferred.

## Record Save and Create integration checkpoint

Implemented strict business context Codec, independently discoverable protected
payload envelopes, guarded Record create/replacement, owned staging reconciliation,
operation-specific continuation and shared automatic dispatch/restriction handling.
REC-REPOSITORY-01 is resolved by D35; NormalRepository remains a meaningful native Storage boundary. Verification remains limited to exercised scenarios.

Remaining: investigate ambiguous incomplete envelope staging without inferring
safe discard from filenames; review memory/storage workload bounds. Production maintenance
invocation and reclamation policy are now implemented by lifecycle consolidation. Redundant envelope retirement precedes durable
Ticket closure, preventing resurrection after whole-Ticket reclamation.
These are retained limitations, not authorization for a universal artifact resolver,
maintenance scheduler, Frontend protection or Vault implementation.

## D35 consolidation and Backend next work

Implemented typed Access/Write/Move/Catalog instruction units, Backend-owned EditLocks,
and Storage-owned native CatalogMaintenance. Composite Commands and existing Recovery
orchestration retain business ordering, evidence, active claims and restrictions.
See [D35 implementation](../../architecture/backend-consolidation.md).

Backend lifecycle/maintenance consolidation and the Backend-specific RC audit are complete.
The current implementation stage is conditionally closed for macOS. Retain ambiguous-artifact and workload-bound investigations and native
Linux/Windows verification limits; REC-TERM-01 and REC-MAINT-NAME-01 are resolved. Frontend RC
boundaries remain defined; Frontend implementation and Vault are outside current scope.

### Backend Directory implementation boundary

[Directory Recovery](../../architecture/recovery/directory.md) implements protected
Create and its automatic continuation under existing orchestration. Exact metadata
is retained independently of Journal size; complete owned-folder publication
avoids adopting bare UUID folders. Rename retains its existing weak replacement
and Revision semantics without importing an additional completion obligation.
REC-BUSINESS-01 now includes this Directory slice; general normative Directory
liveness, ambiguous-work resolution, lifecycle operations and broader workflows
remain qualified/deferred. The normative Catalog/model and D31–D35 are unchanged.
Backend lifecycle/maintenance consolidation is implemented; the Backend-specific RC audit is complete;
remaining evidence and platform verification gates are retained. REC-TERM-01 and REC-MAINT-NAME-01 are resolved by lifecycle consolidation;
no Frontend, Vault or maintenance scheduling work is authorized by this roadmap.

## Lifecycle consolidation and final verification gate

[Lifecycle maintenance](../../architecture/recovery/lifecycle-maintenance.md) implements
bounded automatic reclamation, confirms empty protected-envelope namespace retirement
before discarding Closed associations, separates maintenance diagnostics from business
restrictions, and records independent unresolved attempt observations. Existing rotating
selection, exclusive claims, reserved internal admission, finite attempts and drain/finalize
ordering remain in force across all implemented workflows. No general scheduler or
new persistent Ticket lifecycle state is introduced.

The [obligation assessment](../../architecture/recovery/backend-verification.md) now audits
all 109 Backend contributions (the former 70/39 organizational split), with unchanged
normative applicability. Two progress defects were corrected. Remaining activation,
assumption, interruption, cross-operation and native platform evidence qualifications
are recorded per obligation and in REC-VERIFY-01 below. Existing result/confirmation
cross-role implications, ambiguous artifact intervention and unsupported platform
durability remain explicit limits.
Frontend, Vault and unrelated business/maintenance features remain outside scope.

## Final Backend obligation audit

The [109-row assessment](../../architecture/recovery/backend-verification.md) now replaces
preparatory inventory status. Full Catalog comparison confirms 109 Backend contributions
and 33 Frontend-only exclusions, with explicit Backend-owned versus cross-role scope.
D31–D35, all normative predicates and all assumption applications are unchanged.

RC-AUDIT-01 (Defect / corrected) resolves mutual blocking between multiple valid
published interrupted Moves by native validation of redundant pairs in an isolated
Recovery graph. RC-AUDIT-02 (Defect / corrected) preserves namespace uncertainty while
allowing independently validated existing Tickets to progress. Neither permits ordinary
Catalog duplicate adoption, unsafe association, implicit closure or reclamation through
uncertain evidence. Their regression histories and validation are in
[status](../status.md#final-backend-rc-verification).

REC-VERIFY-01 (Required functionality / evidence incomplete): retain the eleven I
assessments explicitly through acceptance, including maximum-bound fairness, remaining
mixed-protocol interruption/restoration traces and the absence of positively verified
abandonment/supersession behavior. No such resolution API is implied. Source-based bounded
selection/protection reasoning and the exercised finite histories are documented; these
limits must not be relabeled blanket RC satisfaction. REC-PLATFORM-01 remains a native
platform delivery gate; conforming storage and hardware durability remain external
assumptions/evidence limits. Backend implementation consolidation is formally closed conditionally
for the verified macOS slice; unrestricted final RC or multi-platform closure is withheld.

Remaining Backend verification tracks evidence gaps and concrete unresolved conditions;
the implementation stage and its acceptance are closed, without closing those gaps. Frontend,
Vault, unrelated features and public IPC changes remain outside this plan's current scope.

## Formal implementation-stage closure

Accepted **2026-12-04**: D31–D35, Record Move/Save/Create and Directory
Create/Rename Recovery, automatic orchestration, lifecycle and bounded Journal
maintenance, and the obligation-level audit are complete for the conditional macOS
implementation scope. REC-EXEC-01, REC-DISPATCH-01, REC-LIFETIME-01,
REC-STORAGE-01, REC-REPAIR-01, REC-MAINT-01 and the current REC-BUSINESS-01
slice are complete; broader workflows are separate scope, not unfinished delivery
of these implemented protocols. REC-REPOSITORY-01 and both naming cleanups are resolved.

The final baseline is **821 regression tests and 11 serialized resource-limit tests**.
The complete Catalog has **142 obligations**, comprising **109 Backend contributions**
(96 Backend-owned and 13 cross-role) and **33 Frontend-only exclusions**. The detailed
assessment remains **66 S / 19 P / 11 I / 13 X**; definitions and per-obligation
source/evidence references remain in the [inventory](../../architecture/recovery/backend-verification.md).

REC-VERIFY-01 and REC-PLATFORM-01 remain open evidence/delivery gates. All eleven I
rows, external assumptions, cross-role contributions, native Linux and Windows
durability limits, split-mount and hardware power-loss gaps, ambiguous artifact
limits, workload-bound questions and tracked baseline analysis/formatting findings
remain unchanged. REC-RESULT-01 retains broader durable-work result/IPC design
questions; existing public result behavior and Backend contributions were audited,
without claiming cross-role completion. This closure introduces no new Recovery
implementation task and makes no unconditional RC or multi-platform acceptance claim.

The next pending overall roadmap Work Package is **NR-Lifecycle — Normal Lifecycle
Operations**, under its existing design gates; no implementation begins here.
Frontend and Vault remain outside the closed scope, with normative and future
integration requirements preserved. See the [status closure record](../status.md#backend-reliability-and-recovery-stage-closure).
