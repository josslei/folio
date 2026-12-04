# Development roadmap

This is the canonical high-level development sequence. It establishes planning
responsibilities and gates, not implementation authorization. The accepted
[domain specifications](../domain/records.md) own semantics; [status](status.md)
owns implemented capabilities; [coverage/migration](plans/domain-integration.md)
and the [domain decision register](plans/domain-decisions.md) retain their distinct
responsibilities. Subsystem plans own detailed contracts and existing TODOs.

## Strategy and starting point

Use foundation-first development, an early usable Normal application and incremental
capability expansion. Preserve the current UUID, authoritative files, Normal
Storage, Repository/Coordinator, immutable Catalog, concurrent Access, sequential
Mutations as a temporary restriction, typed IPC, lifecycle, locks, evidence,
Check/Refresh, Push and DF's typed Command/Process foundation.
Reuse Browser/Explorers, semantic Navigation/History, Exact/Resume, State Preservation,
RecordPad Viewer/Drawer and shared UI. These are implemented starting points, not
new Work Packages to rebuild.

The starting point is completed Phase 4.4a, partial Phase 4.4b and DF corrective
implementation formally accepted on 2026-11-27.
Phase 4.4b remains paused as a standalone implementation sequence; its unfinished
work is redistributed below, not cancelled. Historical Phase identifiers remain;
current capabilities live in [status](status.md), and accepted DF evidence in its
[completion record](reports/df-completion.md).
The completed post-DF follow-up is
[CAT-FACTORY-01 Catalog candidate-construction review](plans/catalog-concurrency.md#cat-factory-01--catalog-candidate-construction).
The current Backend **NR-Core implementation stage is formally closed, conditionally
for macOS, on 2026-12-04**. D31–D35, Record Move/Save/Create and Directory
Create/Rename Recovery, automatic orchestration, bounded Journal maintenance and
the obligation-level audit are complete. The [closure record](status.md#backend-reliability-and-recovery-stage-closure)
retains the 821 regression / 11 serialized resource-test baseline and all evidence,
platform and cross-role qualifications. The Repository review is resolved by D35.
This is neither unconditional RC satisfaction nor multi-platform acceptance.
Later implementation remains separately gated and is not authorized by this roadmap.

The first usable application supports daily Log, Document and TODO use. Event,
Habit, the full Temporal System, recurrence, Agenda, embedded Commands, advanced
Semantic Editing, Vault and Git Sync do not block it. It is a durable application
foundation, not a disposable prototype; compatibility, editing and recovery must
remain useful as capabilities expand. Deferring encryption/sync implementation
never removes security constraints or authorizes claims of encrypted Normal data.

## Planning vocabulary and detail

- **Milestone:** a meaningful product capability or user-facing outcome.
- **Work Package (WP):** a coherent engineering responsibility with scope and dependencies.
- **Task:** a concrete design, implementation, documentation or verification activity within a WP.

Use the short WP identifiers below for future planning. Milestones and WPs are
not one-to-one; historical phases are not renumbered. No dates or estimates are
implied. Use rolling-wave planning: before an immediate WP begins, develop its
objectives, scope, dependencies, gates, subtasks, deliverables, acceptance criteria
and verification requirements. Later packages retain responsibility/outcome-level
plans until their concrete use cases justify detail. Resolve only the questions
needed by the capability being developed, not every future question in advance.

## Work Package map

Dependencies refer to the relevant capabilities, not necessarily completion of an
entire WP. Co-design and integration are distinct from hard prerequisite edges.
Milestone letters refer to the provisional definitions below; they are not promises
that every optional improvement in a package is required for that milestone.

| WP | Responsibility and intended outcome | Principal dependencies | Milestone contribution |
| --- | --- | --- | --- |
| **DF — Domain Foundation Refactor** | Corrective implementation of Memo→Document and Subtask→Checkbox migration; composed common Record data/behavior and Tags for Log/Document/TODO; Owner Authority/explicit Root, static Composition Schema and reusable Semantic Parser; structured Command IR, generic interpreter, Instruction Contracts, scoped Reservations and Revision validation; adapted serialization/Storage/Repository/Catalog/Application/IPC and Frontend consumers. Coherent tested Log/Document/TODO workflows remain the foundation for later packages. | Accepted DF baseline; confirmed audit defects closed | A foundation; foundation for B–D |
| **NR-Core — Normal Recovery Foundation** | Initial Normal Repository stage of the broader contract-driven Recovery System; required authoritative-mutation guarantees, partial-application reconciliation, evidence, candidates and fault verification. Compound coordination and durable information mechanisms follow applicable RCs; current Backend implementation stage closed conditionally on macOS: D31–D35, Record and Directory Recovery, orchestration, maintenance and obligation audit complete; retained verification gaps and future operation extensions remain separately gated. | DF baseline for adapted operations; concrete operation failure analysis | A safety; extended for DO and later work |
| **NR-Lifecycle — Normal Lifecycle Operations** | Safe Delete/Trash/Restore, temporary retention, manual/automatic cleanup policy, identity/placement conflicts, necessary Directory lifecycle, Catalog/Browser integration and applicable recovery. | DF; required NR-Core guarantees | A; expanded with DO |
| **NA — Basic Normal Application** | Practical Log/Document/TODO creation, updates, moves, Directory/Tags, search/filter/sort, source editing, buffers, Save/Discard, close lifecycle, locks, uncertain-save presentation, maintenance, reconnection and Browser/Navigation follow-ups. | DF; scoped NR-Core guarantees; NR-Lifecycle for Delete/Restore exposure; co-design with NR-Draft | A |
| **NR-Draft — Draft and Editing Recovery** | Durable unsubmitted edits, pending-operation reconciliation, save uncertainty, connection loss, isolated draft restoration and user-facing recovery controls without unsafe replay. | Relevant NA Editor design/buffer capabilities; required NR-Core outcome/reconciliation support | A editing safety; extended by VR |
| **DO — Domain Operations** | Ownership-aware creation/maintenance, Composition validation, Extract Subtree, ownership lifecycle/cascade, Cancel, cross-Record operations and applicable historical facts/propagation with compound safety. | DF; operation-specific NR-Core extensions; NR-Lifecycle where deletion/restoration participates | B |
| **SC — Semantic Content** | Extend DF's shared Semantic Parser for URI Refs/ownership representations/Links, structured blocks, embedded Commands, executed Actions/contextual history, aliases, relevant title/state propagation, section anchors, extraction and Catalog/Query integration. | Corresponding DO capabilities; existing persistence/query foundations | B |
| **TS — Temporal System** | Shared Occurrence/Scheduled/Deadline, preserved technical types, structured rules, calendar arithmetic, timezone/DST, calendar recurrence, completion-relative intervals, Periodic Quota and evaluation. | DF; concrete TODO/Event/Habit requirements; independent of SC where appropriate | B |
| **EH — Event and Habit** | New independent Record Types, shared persistence/Catalog/operations and management UI. Event: Start, optional End/Until, recurrence and temporal projections. Habit: calendar/interval/min–max cadence, authoritative Check-ins, quota/weekly N-times and derived progress/consistency. | DF; corresponding TS increments and operation/recovery capabilities; Event and Habit can ship separately | B |
| **FV — Functional Views** | Agenda, Calendar/Timeline, Habit Tracking/Check-in/quota/basic consistency visualization, ownership inspection, expanded search/filter and basic structured Query. Deliver independent View slices. | Only the domain/Backend capabilities consumed by each View; e.g. Event for Calendar, Habit for tracking, SC extraction for structured Query | B; slices can arrive earlier |
| **SE — Semantic Editing** | Reuse the shared Semantic Parser and extend the usable Editor with completion, diagnostics, reference/ownership/Composition/Privacy validation, warnings, content-to-Mutation mapping and interactive Frontend–Backend analysis. | NA Editor; relevant DO/SC and Backend validation | B minimum remains open; later extensions possible |
| **VE — Vault and Encryption** | Three Privacy levels, compatibility/inheritance, authenticated persistence, key lifecycle, public/private projections, lock visibility, cross-Privacy representations, encrypted-draft capability and compatibility/migration. | Established Normal foundations and relevant domain operations; full Vault/Ownership security review | C |
| **VR — Vault-aware Recovery** | Encrypted recovery/drafts, lock/key constraints, Vault and cross-Normal/Vault compound preparation and interruption reconciliation. | VE capabilities; necessary NR-Core/NR-Draft foundations | C |
| **VA — Vault Application Integration** | Lock/unlock, Protected/Hidden visibility, Privacy-aware operations/representations, editing and recovery UI using Backend enforcement. | Relevant VE/VR capabilities; established NA application | C |
| **GS — Git Sync** | Normal/Vault branches/worktrees, sync/status, exclusions, semantic conflicts, identity/ownership consistency, Recovery coordination, Vault Index coherence and approved history maintenance/compaction. | Necessary application, persistence, Privacy and Recovery capabilities, including VA/VR for Vault workflows | D |
| **RL — Release Preparation** | Native platform verification, packaging/install, security/performance/resource/crash/fault review, migration coverage, user/developer docs, release policy and reproducible builds. | Capabilities included in the release; GS for cross-device v1.0; continuous checks throughout all WPs | D; gates also apply to earlier use |

### DF — Domain Foundation Refactor

The foundation accommodates five target Types without implementing Event/Habit or
adding nonfunctional placeholder Types. It reuses the current identity, execution,
persistence, Catalog and navigation architecture, and keeps working Frontend flows
through the refactor. Directory remains an independent, single-level physical
organization Entry, not business Ownership.

Ownership Foundation is required in DF: authoritative Owner representation,
conceptual Folio Root, rooted acyclic structure, Composition Schema, structural
invariants and permissible-relationship validation, with necessary serialization,
Storage and Catalog support. Follow [Owner Authority](../domain/ownership.md#ownership-authority):
Owner-content declarations for non-root relationships, explicit Root declarations,
no implicit Root promotion or authoritative Child-side duplication. Direct relations
are indexed; validation is not a placeholder Owner field. No existing Dataset needs
preservation or migration implementation in this breaking DF; all schema versions
remain 1 under the [pre-release policy](../contracts/storage.md#pre-v10-refactor-policy).
Preserve unresolved Composition cells until their Types
or supported relationships need decisions; never invent permissions.

DF does not require ownership-aware compound creation, extraction, cascade,
embedded ownership Commands, propagation or cross-Privacy compounds. Those move
to DO and relevant later packages. Full Event/Habit, recurrence, complete semantic-content grammar,
interactive Semantic Editing, Vault and sync are also outside DF. DF does establish
the reusable [Folio-specific Semantic Parser](../domain/content.md#folio-specific-semantic-parser)
foundation needed by Ownership, with source/context information and diagnostics.
SC and SE extend it. DF also establishes the accepted
[Command System](../architecture/command-system.md) foundation: immutable structured
Command IR, runtime Process interpretation, hybrid planning, scoped resource Reservations and safe
editing/revision separation, reusing existing execution mechanisms. Complete
embedded Command functionality, all content grammar and compound Recovery remain
outside DF; production parallel writers are deferred, not architecturally forbidden.
DF acceptance requires coherent tested existing-Type workflows and foundations
extensible to new Types, not completion of every domain capability. The concrete
representation, compatibility strategy, task breakdown and verification are recorded
in the [DF implementation plan](plans/domain-foundation.md), design and [status](status.md).

[CAT-FACTORY-01 — Catalog candidate construction](plans/catalog-concurrency.md#cat-factory-01--catalog-candidate-construction)
is closed after accepted DF, before the next implementation Work Package. It is a
focused follow-up, not an additional Work Package or part of DF's completion scope;
the reviewed responsibility split is recorded in its tracked entry.

## First usable application critical path

```text
DF: accepted structured-IR domain and Command foundation
                 |
       +---------+--------------------+
       |                              |
NR-Core: required guarantees     NA: basic Editor design
       |                              |
NR-Lifecycle: Delete/Restore     NA: Editor implementation
       |                              |
       +--------------+---------------+
                      |
            NR-Draft + NA integration
                      |
              A: Usable Normal Folio
```

This is a capability path, not a ban on interleaving: draft design starts alongside
Editor design, and Recovery evolves with operation requirements. NR-Draft need not
wait for all NA implementation. A completes only when both editing/draft safety
and authoritative-data safety are appropriate for exposed operations.

Early creation may be Root-owned only, on DF's validated Ownership Foundation.
Full interactive ownership operations do not block A and must not be exposed before
their invariants and recovery are supported. Likewise, generalized Recovery for
all future compounds is not required before A. Every exposed create/update/move,
Delete/Restore or Directory operation must meet its actual failure/recovery needs;
sequential execution alone is insufficient. Unsupported operations stay unavailable.

Basic source editing reuses the existing RecordPad and one editing session with
buffers, Save/Discard and close lifecycle. It need not wait for Command completion,
continuous semantic analysis, advanced rendering, section navigation, configurable
Viewer layouts or IDE-like Semantic Editing. Future extensions must preserve its
data and editing foundations.

## Dependency and incremental delivery rules

- DF precedes dependent domain implementations. Design preparation can overlap
  where it does not preselect unresolved DF decisions.
- DO extends NR-Core for the operations it exposes; SC reuses those operations,
  never a parser-owned execution engine. Business operations do not depend on Markdown.
- TS can proceed after DF independently of SC. A possible progression is basic
  semantics → calendar recurrence → Event integration → interval/quota → Habit →
  TODO repeaters. This is illustrative, not a fixed internal sequence; TS/EH
  co-development is incremental rather than a circular whole-package prerequisite.
- FV is not indivisible: Calendar follows Event, Habit Tracking follows Habit,
  structured Query follows extraction and ownership inspection follows Owner/Catalog
  support. Browser remains metadata-only physical browsing, not an ownership tree.
- EH and relevant FV slices jointly deliver weekly N-times and basic consistency
  visualization for Normal MVP. Neither requirement is postponed as an advanced feature.
- SE follows the corresponding Editor, operation/content and validation capabilities;
  it does not gate A. VE/VR/VA preserve security requirements while deferring implementation.
- GS follows the foundations required by synchronized workflows. RL integrates release
  gates without becoming the first place safety, compatibility or performance is checked.

No dependency on all SC is imposed on TS/EH, no complete FV dependency is imposed
on independent Views, and no completion of all future Recovery is imposed on NA.
The displayed WP order is recommended progression, not a total execution order.

## Provisional product milestones

These are planning baselines, not final release/acceptance contracts. Refine names,
minimum scopes and verification criteria when planning the relevant delivery.

| Milestone | User-facing outcome | Included capability baseline |
| --- | --- | --- |
| **A — Usable Folio** | Practical Normal application for initial real-world use | Log/Document/TODO, stable compatible foundation, Record/Directory management, basic Tags and search/filter/sort, Markdown source Editor, Save/Discard, safe contexts, Delete/Trash/Restore and appropriate authoritative/draft Recovery. No encryption/sync requirement. |
| **B — Normal MVP** | Main target Normal domain capabilities usable | A plus Ownership Operations, Semantic Content, unified time, Event/Habit, Agenda, Habit Tracking, weekly N-times, basic consistency visualization and relevant SE capabilities; minimum SE scope remains to be finalized. |
| **C — Private MVP** | Secure private-data workflows | B plus VE/VR/VA: encryption, Protected/Hidden, secure operations, recovery and application integration. |
| **D — v1.0** | Release-ready cross-device application | Necessary prior product foundations, Git Sync and semantic conflict handling, release hardening, packaging/docs and required native platform verification. |

Do not assign every advanced/deferred feature to v1.0. Additional Viewer layouts,
advanced recurrence/exceptions, advanced statistics, Archive, Clocking, resources,
LLM and scripting retain their [existing future-design status](plans/domain-decisions.md#deferred-features).

## Design gate map

The [domain decision register](plans/domain-decisions.md) remains the canonical
source of unresolved domain definitions. This table schedules review, not answers
or duplicate specifications. DF and its targeted corrections are accepted;
every later implementation increment
needs explicit scope, acceptance criteria and verification, with further
authorization before code.

| WP | Gate before dependent implementation / exposure |
| --- | --- |
| DF | Accepted baseline: common Record behavior, Owner Authority/explicit Root, Composition/Parser foundation, structured Command IR/Instruction Contracts/Reservation runtime, Revision safety, effects/fatal boundaries, structured diagnostics and pre-v1.0 persistence policy. DF is closed. CAT-FACTORY-01 is closed; later work requires separate authorization. |
| NR-Core | Current Backend implementation stage closed conditionally for macOS; Record/Directory protocols, orchestration, maintenance and audit complete. Retain REC-VERIFY-01, platform delivery gates, external assumptions and cross-role limits; later operation extensions require their own review. |
| NR-Lifecycle | Delete/Trash/Restore, retention/cleanup, identity/placement conflicts, Directory behavior and recovery. Full ownership cascade waits for DO before exposing non-root lifecycle workflows. |
| NA | Editor model/contexts, buffer isolation, tabs/external-editor scope, Save/Discard, close vs departure, lock/outcome presentation, reconnect and supported source workflows; existing alert/navigation gates retained. |
| NR-Draft | Durable unsubmitted edits, pending evidence, restoration vs authoritative Apply, uncertain saves, reconnect reconciliation and safe retry; co-design with Editor, no automatic replay guarantee. |
| DO | Detailed ownership creation/transfer/extraction, previous representation, removal/cascade/Cancel, historical consequences, validation, compound visibility and Recovery. |
| SC | URI/block/annotation grammar, aliases/anchors, execution triggers and failures, historical/live representations, extraction/query scope and propagation. Reading/render/rebuild/sync never re-executes Commands. |
| TS | Rule representation/evaluation, existing precision/context preservation, timezone/DST, all-day/range boundaries and Type interpretations; advanced rules/scripting remain deferred. |
| EH | Event/Habit integration and lifecycle; quota boundaries/same-day counting with TS; support shared recurrence, weekly quota and basic consistency requirements. |
| FV | Per-View input capabilities, projection/query cost, interaction and meaningful acceptance; no fabricated Records for generated occurrences/opportunities. |
| SE | Analysis responsibility, local/Backend validation, communication/intermediate state, diagnostics, preview/confirmation, representation removal and Mutation generation. No concrete analysis architecture selected here. |
| VE | Existing Vault/security plan plus Ownership/Ref/history/propagation/lifecycle; Privacy matrix and candidate Hidden restriction, encryption/key/draft/visibility/migration design. |
| VR | Lock/key constraints, encrypted drafts/evidence, cross-domain durable preparation, reconciliation, fault and leakage verification. |
| VA | Secure application/representation behavior, lock/unlock and recovery UX, enforced by Backend capabilities. |
| GS | Existing Git plan plus ownership/multi-Record conflicts, synchronization/recovery coordination, Vault data/Index coherence, history/security and compatibility. |
| RL | Supported platforms/releases, packaging, reproducibility and actual native/security/fault/migration/performance evidence; unresolved gates must be resolved or affected support omitted. |

## Existing obligation redistribution

This is a scheduling index. Linked documents retain substantive TODO definitions,
status, evidence and identifiers. Implemented mechanisms and completed decisions
are preserved, not rescheduled. Limits marked Not Guaranteed are not promises to
implement the missing guarantee.

| Existing owner / obligation | Assigned WP or continuing obligation |
| --- | --- |
| [Application/Phase 4.4b](plans/application.md): Editor, buffers, locks, Push reactions, reconnection, outcome presentation | NA with NR-Draft; later semantic interaction SE, private interaction VA |
| [ALERT-03/06](plans/application.md#classified-implementation-todos): close/departure and Editor outcome lifecycle | NA design gate with NR-Draft; retain implemented ALERT-01/02/05 |
| ALERT-04 maintenance controls; [automatic navigation Checks and Refresh](plans/catalog-refresh.md#consistency-check-and-navigation) | NA; existing Backend APIs reused, no scans added to listing |
| ALERT-07 Inspect Stored Record | NA/NR-Draft recovery review; optional workflow, not automatically an A blocker |
| History controls, Back binding, configurable keys, Browser/RecordPad and Directory follow-ups | Relevant NA slices; preserve existing Navigation/Exact/Resume/state architecture |
| [TIME-01/02](plans/application.md#shared-frontend-time--current-boundary-and-deferred-policy) | NA contextual-display needs, coordinated with TS where shared semantics matter; full TS does not block NA and no TUI-only time infrastructure |
| VIEWER-COPY-01; UI-RESPONSIVENESS-01 | NA relevant terminal/performance verification; RL broader platform/release evidence |
| [CONS-02/03/04](plans/catalog-refresh.md#traceable-follow-ups) | NR-Core/NA maintenance scheduling review, extended with DO compound work. Keep Refresh-highest-priority direction; fairness/starvation/scoped readiness unresolved, no priority guarantee inferred from current selection. CONS-02 revisited only for demonstrated need. |
| CONS-05; CONS-06 | VE/VA checking design; existing count/Refresh limits remain continuous. CONS-07 observer-initialization follow-up (formerly duplicate CONS-06) remains reviewed in NR-Core as relevant. |
| [MUT-01/02/09](../contracts/mutations.md#traceable-follow-up-work) | NR-Core/NR-Lifecycle evidence, durability and partial Move/Trash handling; extend with DO/VR; native verification RL |
| MUT-03/04/11 | NR-Core/NR-Draft reconciliation design, later DO/VR as needed; receipts/idempotency only with justified design, no exactly-once or safe automatic replay promise |
| MUT-05 | Revisit RequestId only with concrete request concurrency/protocol need; affected WP review, not a new prerequisite for A |
| MUT-06/07/10 | DF implemented exact-content Revision rejection on affected existing writes before relaxing blanket lock checks; NA + NR-Draft own stale-buffer/draft/reconnect UX and advanced dependency checks. Exclusive editing remains default policy |
| MUT-08 | VE/VR encrypted drafts/evidence; VA integration |
| MUT-12/13 | Implemented dispatch retained through corrective DF; schema versions remain 1 under the accepted DF pre-release policy. Release compatibility promises remain RL work |
| [IPC-03/04/06](../contracts/ipc.md#deferred-decisions), [PUSH-03/05](plans/application.md#cross-connection-ordering-and-remaining-decisions) | Remaining NA/NR-Draft UI and reconnect/lock-status needs; transport, Browser/Viewer handoff already implemented |
| IPC-05 | Required durable Batch preparation in NR-Core/DO/VR before dependent authoritative changes, inside execution rather than as a condition of Accepted |
| IPC-07 | Operation-specific cancellation only when affected WP requires it; separate review, no disconnect-implies-cancel semantics |
| IPC-01/08, PUSH-REPORT-01, [PUSH-VERIFY-01](plans/application.md#push-verify-01--shutdown-timing-investigation) | Preserve implemented lifecycle/report boundaries; investigate recurring orderly-exit failures before claiming shutdown timing reliability; native verification continuously and RL support gate |
| PUSH-01/02/04 | Keep implemented pairing/limits; subscriptions/coalescing only on measured need in NA/FV/VA; delivery/replay limitations retained |
| [APP-QUERY-SEPARATION](plans/application.md#query-responsibility-follow-up), [CAT-LOAD-FORWARDING](plans/catalog-concurrency.md#implementation-review-gates-and-deferred-work) | SC/FV concrete query/content needs or measured duplicate loads; optional boundary/performance review, not automatic framework/cache extraction in DF |
| [ENTRY-COMPAT-01/02/03/04, ENTRY-MIG-01/02](../contracts/storage.md#compatibility-follow-up-work) | Continuous for every schema change; no Dataset conversion was required for DF. NA owns relevant read-only UI, NR-Core failure recovery, VE/VR private migration and RL coverage |
| [Recovery](plans/recovery.md) | NR-Core authoritative safety; NR-Lifecycle retention; NR-Draft editing; DO compounds; VR encryption/cross-domain extensions |
| [Vault](plans/vault.md), [Git Sync](plans/git-sync.md) | VE/VR/VA and GS respectively; retained security boundaries apply earlier |
| [Harness cleanup](documentation-harness-plan.md), BACKEND-01/02 and platform policy in [status](status.md) | Continuous documentation/discovery/verification and failure-safety obligations; RL support gates. Completed reviews and agreed hang limits are not reopened without concrete requirements. |

CONS-03 remains a later maintenance-scheduling design review when that work is
planned. DF implements the accepted pending-Refresh progress rule and deterministic
conflict fairness; general priority and remaining starvation questions stay open.
Precise placement follows operation dependencies.
Unassigned optional traffic/performance/cancellation improvements remain conditional
reviews rather than silently becoming milestone requirements.

## Continuous engineering obligations

- **Compatibility/migration:** preserve Entry compatibility/read-only safeguards,
  unknown-field write protection, ENTRY-COMPAT and ENTRY-MIG-01/02, independent
  Entry/Index/IPC version domains and conversion-failure recovery. All schema versions
  remain 1 before v1.0; current DF needs no existing-Dataset migration implementation.
  Real use makes data
  preservation ongoing. Choose migration support for each change rather than
  assuming every schema change needs the same conversion mechanism.
- **Data safety:** analyze every exposed operation; preserve atomic persistence vs
  publication/durability, outcomes/evidence vs unconfirmed results, session scheduling
  vs durable Recovery and safe reconciliation vs replay. Expand guarantees with scope.
- **Verification:** preserve tests and exact user-approval requirements for
  Snapshot coverage/indexed-excluded guards. Each WP supplies task-relevant tests,
  faults and documented limits; never weaken guards to complete a refactor.
- **Documentation/harness:** keep conceptual specs, status, plans, instructions and
  historical evidence distinct and accurate. Retain TODO IDs and approval boundaries.
- **Performance/resources:** maintain metadata-only Browser cost, immutable-view
  retention bounds, resource limits, concurrency safety and bounded Backend contention.
- **Privacy/security:** preserve Backend enforcement and existing Vault/non-disclosure
  requirements before encryption exists; never describe early Normal storage as secure
  encrypted storage or use UI hiding as plaintext protection.
- **Platforms/release:** retain [native support policy and hang limits](status.md).
  Cross-compilation is not native runtime evidence; unsupported/unverified Windows
  can be omitted from the first release under existing policy. RL does not defer
  earlier operational safety or imply completion/shutdown time bounds.

DF and its corrections are implemented. The completed focused follow-up is the
[CAT-FACTORY-01 review](plans/catalog-concurrency.md#cat-factory-01--catalog-candidate-construction).
Work Package order and provisional milestones are unchanged. This roadmap
authorizes no later implementation.

## Backend stage closure and next pending work

The [accepted closure record](status.md#backend-reliability-and-recovery-stage-closure)
closes D31–D35 and the current Record/Directory Backend Reliability and Recovery
implementation stage. REC-STORAGE-01, REC-EXEC-01, REC-DISPATCH-01,
REC-LIFETIME-01, the implemented REC-BUSINESS-01 slice and REC-MAINT-01 are
complete within that scope; REC-REPOSITORY-01, REC-TERM-01 and
REC-MAINT-NAME-01 are resolved. No completed Backend implementation task is
awaiting another general implementation or audit phase.

The audit accounts for **142 obligations: 109 Backend contributions and 33
Frontend-only exclusions**. Assessments remain **66 source/evidence supported,
19 platform/assumption dependent, 11 evidence incomplete and 13 cross-role**.
The macOS baseline is **821 regression and 11 serialized resource-limit tests**.
REC-VERIFY-01, REC-PLATFORM-01 and all tracked artifact, public-outcome,
static-analysis and formatting qualifications remain in the
[Recovery plan](plans/recovery.md#final-backend-obligation-audit) and detailed inventory.
Implementation closure is not unconditional RC satisfaction or multi-platform acceptance.

The **next pending Work Package in the existing overall sequence is NR-Lifecycle —
Normal Lifecycle Operations**: Delete/Trash/Restore, retention/cleanup and associated
identity, placement and Recovery semantics, under its existing gates. NA Editor
design remains the parallel branch of the critical path. Neither workstream is
started or authorized by this closure. Frontend implementation and Vault remain
outside the completed Backend scope; their normative obligations are preserved.
