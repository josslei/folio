# Design decision register

Status distinguishes implemented contracts from agreed future direction. This register records rationale, not new APIs. See [architecture](system.md), [roadmap](../development/roadmap.md), [Application](../contracts/backend-lifecycle.md), [Recovery](../development/plans/recovery.md), [Vault](../development/plans/vault.md), and [Git](../development/plans/git-sync.md).

## D01 — Entry terminology

- **Status:** Implemented conceptual alignment.
- **Decision:** Entry includes Record (Log/Document/TODO) and Directory; independent classes, shared UUID identity, with composition-based common Record properties and behavior.
- **Motivation:** Avoid conceptual hierarchy while retaining genuine field/layout differences.
- **Alternatives considered:** Common base classes and treating Directory as a Storage helper.
- **Consequences:** Keep RecordType narrow; no schema change for naming.
- **Open/Deferred:** Cross-Normal/Vault identity enforcement and Vault Directory representation.

## D02 — Catalog-centric architecture

- **Status:** Implemented internal foundation.
- **Decision:** Files are authoritative; Catalog projects metadata, reverse membership and queries. Coordinator borrows owner-supplied Catalog.
- **Motivation:** Fast queries without making a cache authoritative.
- **Alternatives considered:** Repository-owned Catalog, duplicate active Catalogs, CRUD wrapper/service hierarchy.
- **Consequences:** BackendContext owns instances; peer orchestrators borrow them and matching Repository/Coordinator hooks synchronize saved metadata.
- **Open/Deferred:** Vault and later operation/error extensions; Normal public contracts are implemented.

## D03 — Single-user configuration

- **Status:** Implemented baseline; future extensions remain open.
- **Decision:** One configuration per OS user with configurable Normal/Vault roots; no Multi-Workspace Manager.
- **Motivation:** Personal application; OS accounts separate users.
- **Alternatives considered:** Named Workspace registry, selector, management UUIDs.
- **Consequences:** One Backend ownership scope for that configuration.
- **Open/Deferred:** Interactive configuration editing and migration; factory-template format and restart-based startup snapshots are implemented.

## D04 — One Backend and multiple Frontends

- **Status:** Implemented baseline; future extensions remain open.
- **Decision:** On-demand separate Backend owns shared state; multiple Frontends connect through IPC.
- **Motivation:** One coordinated authority avoids divergent state.
- **Alternatives considered:** One Backend per Frontend or global daemon spanning OS users.
- **Consequences:** OS ownership and per-user IPC are implemented; native Linux/Windows runtime verification remains pending.
- **Open/Deferred:** Native platform access-control and launch/shutdown verification; see IPC-08.

## D05 — Single executable

- **Status:** Implemented baseline; future extensions remain open.
- **Decision:** Prefer folio CLI/TUI entry point plus internal Backend mode; default launches TUI.
- **Motivation:** Share deployment and public operations.
- **Alternatives considered:** Independent business logic per interface; running forked initialized Frontend as Backend.
- **Consequences:** Use executable process launch; no private Storage calls from UI.
- **Open/Deferred:** Fuller CLI grammar, Record editing and close lifecycle, maintenance controls, and bounded reconnection; public query access and Browser navigation are implemented.

## D06 — Backend lifetime

- **Status:** Implemented baseline; future extensions remain open.
- **Decision:** Stop admission after the last Frontend disconnects, drain accepted work, then finalize and release resources.
- **Motivation:** On-demand personal application without permanent background service.
- **Alternatives considered:** Permanent daemon or idle grace period.
- **Consequences:** CLI-only invocation may start and stop Backend immediately.
- **Open/Deferred:** Request cancellation and arbitrary operation-completion bounds; no cancellation guarantee exists.

## D07 — Serialized mutations

- **Status:** Implemented restriction; permanent global serialization superseded by D21.
- **Decision:** Current Backend queue serializes shared mutations including creation check through Catalog update. Target writes may proceed concurrently only after complete resource/conflict and publication assumptions are addressed.
- **Motivation:** Preserve Repo/Catalog consistency without global class thread safety.
- **Alternatives considered:** Independent simultaneous mutation of Storage objects.
- **Consequences:** CreationCheck is availability only, not reservation.
- **Implemented:** [Concurrent Access/Catalog views](../development/plans/catalog-concurrency.md) shared query/Load workers from short coordination while preserving one sequential Mutation worker. Parallel writers are permitted by D21 but deferred in DF; cancellation remains open.

## D08 — Exclusive interactive Entry editing

- **Status:** Implemented baseline; future extensions remain open.
- **Decision:** Frontend requests Backend-owned per-Entry edit permission; readers continue.
- **Motivation:** Prevent competing interactive edits.
- **Alternatives considered:** Frontend-only lock state or making every mutation require edit locks.
- **Consequences:** Accepted actions retain connection ownership after disconnect. Editor Saves require an owned lock; non-editor full replacements require Revision validation, while immediate Move/Rename/status use scoped Reservations and optionally accept a base Revision. See the [lock contract](../contracts/mutations.md#edit-lock-ownership--implemented).
- **Implemented:** [Ownership-only acquisition and separate Load](../contracts/mutations.md#edit-lock-ownership--implemented) replace combined lock/Snapshot acquisition. RequestCoordinator now separates
  short coordination, concurrent query/Load execution and one temporary Mutation writer.
- **Implemented revision:** D21 retains exclusive editing policy while separating it from resource Reservations and exact-content Revision validation. Non-editor Commands are not universally blocked by Edit Locks. DF carries stale-base rejection through existing responses; advanced merge and conflict UX remain open.

## D09 — Push events

- **Status:** Transport and Browser query invalidation implemented; remaining UI reactions deferred.
- **Decision:** One session pairs independent Request and Push/ACK connections. Backend broadcasts small safe invalidations; Frontend ACKs complete receipt independently of UI handling.
- **Motivation:** React without filesystem polling.
- **Alternatives considered:** Cross-process callback pointers or Frontend filesystem watchers.
- **Consequences:** Receiver ACKs independently; the event loop consumes notifications and invalidates Browser queries.
- **Open/Deferred:** Editor reactions (read-only Viewer reloads are implemented), optional subscriptions/coalescing and reconnection. No replay. See the [Push contract](../contracts/ipc.md#push-notifications-and-session-ownership).

## D10 — Platform-standard paths

- **Status:** Implemented effective paths and platform defaults.
- **Decision:** Separate config/data/state/cache/logs/runtime using platform semantics.
- **Motivation:** Respect OS lifecycle and cleanup rules.
- **Alternatives considered:** Uniform forced folder hierarchy or configurable internal paths everywhere.
- **Consequences:** Implemented StoragePaths separates configurable authoritative roots from explicitly supplied ApplicationPaths; tests inject temporary paths.
- **Open/Deferred:** Native platform verification; exact paths and resolver APIs are documented in [Configuration](../contracts/configuration.md).

## D11 — Normal Index in persistent State

- **Status:** Implemented, including platform defaults.
- **Decision:** Keep rebuildable Normal Index in persistent State; keep local-only, outside Git roots.
- **Motivation:** Index loss is recoverable; durable recovery data is not.
- **Alternatives considered:** Disposable Cache storage, which may be cleared independently and force expensive rebuilding.
- **Consequences:** Current location is `<application.state>/index/normal.msgpack`. Former Cache indexes are not read, migrated, or deleted. Missing/unusable Index triggers authoritative rebuilding, with persistence deferred until orderly shutdown.
- **Open/Deferred:** Native platform verification; current State location, defaults and injected effective paths are implemented.

## D12 — Durable Session Marker

- **Status:** Implemented Storage support and Backend/OS ownership integration.
- **Decision:** Mark every Backend session durably before Ready; previous Marker forces rebuild.
- **Motivation:** Crash safety independent of enumerating every Catalog mutation path.
- **Alternatives considered:** Lazy first-mutation invalidation marker or trusting decoded Index after unclean exit.
- **Consequences:** Read-only crash may cause rebuild; failed save/inconsistency keeps Marker; lock distinct. Marker is application.state/session.marker; finish_session orders Index saving/sync before durable cleanup. shutdown_save alone retains the Marker. Failed cleanup can be retried; successful finalization stops the session.
- **Open/Deferred:** Platform power-loss validation; see [durability limits](../contracts/storage.md#durability-scope).

## D13 — Frontend recovery persistence

- **Status:** Decided/Planned.
- **Decision:** Preserve unsubmitted drafts and unknown-outcome submitted work in durable Recovery area.
- **Motivation:** Acknowledgment loss does not prove persistence failure.
- **Alternatives considered:** Cache drafts, blind retry, or treating disconnect as failed write.
- **Consequences:** Public API must support safe authoritative reconciliation.
- **Open/Deferred:** Draft Recovery correlation using `MutationId`, revisions, acknowledgment algorithm and retention. Mutation identity naming is decided; persistent receipts and cross-restart lookup remain open. See [mutation follow-up work](../contracts/mutations.md#traceable-follow-up-work).

## D14 — Vault Frontend encrypt-only recovery

- **Status:** Decided/Planned security requirement.
- **Decision:** Frontend can encrypt durable Vault drafts without owning decryption keys.
- **Motivation:** Preserve drafts during Backend loss without expanding decryption authority.
- **Alternatives considered:** Plaintext durable drafts or sharing Vault decryption keys with UI.
- **Consequences:** Displayed plaintext may exist in Frontend memory; encrypt before persistence.
- **Open/Deferred:** Reviewed asymmetric mechanism, distribution and recovery protocol.

## D15 — Recovery before Minimal TUI

- **Status:** Accepted scheduling refinement; original Phase-based sequence retained by this historical heading.
- **Decision:** Every exposed workflow requires appropriate authoritative/draft recovery. NR-Core/NR-Lifecycle deliver required Normal safety; NA and NR-Draft co-design the Editor and draft recovery. Complete generalized Recovery need not precede Editor design/implementation. VR extends the foundation for Vault.
- **Motivation:** Avoid shipping editing workflows without pending/partial failure safety; support early usable Normal Folio without designing every future compound operation first.
- **Alternatives considered:** Original strict Recovery-before-Minimal-TUI sequencing; postponing fundamental recovery until final hardening.
- **Consequences:** The [Work Package roadmap](../development/roadmap.md#first-usable-application-critical-path) supersedes the former total ordering, not its safety rationale. Milestone A requires appropriate editing and authoritative-data recovery before real use.
- **Open/Deferred:** Concrete per-operation guarantees, Journal, Directory Trash and draft reconciliation design remain their WP gates.

## D16 — Explicit internal Index shutdown saving

- **Status:** Implemented primitive and explicit Backend finalization wiring.
- **Decision:** shutdown_save is explicitly called normally once at orderly shutdown, with error handling/retry.
- **Motivation:** Saving needs observable errors; encoding alone is not persistence.
- **Alternatives considered:** Throwing destructor/RAII save or runtime once-only shutdown guard.
- **Consequences:** Successful atomic persistence acknowledges unpersisted; Inconsistent blocks save.
- **Open/Deferred:** Stronger platform durability verification; no periodic or per-Entry Index writes are introduced.

## D17 — Vault Index and Git domains

- **Status:** Decided/Planned.
- **Decision:** One Git repository, separate Normal/Vault branches/worktrees; Vault indexes synchronize, Normal Index does not.
- **Motivation:** Private Index avoids decoding all Entries after sync; Public Index permits locked visibility.
- **Alternatives considered:** Treating all indexes identically or paths as identities.
- **Consequences:** Indexes remain rebuildable; Vault Directory data needs independent authority.
- **Open/Deferred:** Semantic conflicts, encrypted index coherence and history compaction.

## D18 — Immutable Catalog views and concurrent Access

- **Status:** Concurrent baseline, Push handoff and Browser consumption implemented; remaining UI integration and optimizations deferred.
- **Decision:** Use structurally shared immutable Catalog states, stable query views
  and complete-state publication; borrow stable-reader architecture from search
  engines without adopting their engines or building custom MVCC.
- **Motivation:** Long metadata queries should coexist with Catalog updates without
  full-Catalog copying, iterator repair or query-long writer blocking.
- **Alternatives considered:** Whole-state deep copies, per-Entry/batched
  reader–writer traversal, custom pipeline forwarding and replacing Catalog with
  Tantivy/Xapian. The implemented representation uses Immer persistent containers.
- **Consequences:** Supersedes proposed per-Entry query locking, not filesystem
  conflict coordination; current runtime dispatches concurrent Access and one temporary writer. The
  [Storage](../contracts/storage.md) and [IPC](../contracts/ipc.md) contracts own current guarantees; the
  [design plan](../development/plans/catalog-concurrency.md) retains rationale
  and open decisions. See [current status](../development/status.md) for
  implemented capabilities and remaining integration work.
- **Implementation review:** Container/metadata evaluation, runtime integration,
  status/notification ordering, resource bounds and measured/platform verification.
- **Responsibility clarification (CAT-FACTORY-01):** Maintenance orchestrates
  reconstruction and prepares isolated candidates; MetadataCatalog retains intrinsic
  in-memory construction/validation (`replace_metadata`). Coordinator owns synchronized
  publication and session/readiness coordination; Repository owns authoritative I/O.
  No separate CatalogFactory is needed. See the
  [completed follow-up](../development/plans/catalog-concurrency.md#cat-factory-01--catalog-candidate-construction).
- **Open/Deferred:** Load forwarding/cache optimizations and future parallel
  Mutations; ordinary conflicting Loads wait under the agreed scheduling rules.

## D19 — Shared domain authority and composition

- **Status:** Implemented foundation; coverage and deferred extensions are maintained in the [integration plan](../development/plans/domain-integration.md).
- **Decision:** Apply [single authority](system.md#single-authority), [Owner Authority with explicit Root](../domain/ownership.md#ownership-authority), composition-based [common Record behavior](../domain/records.md#properties-metadata-and-tags), shared Core Composition Schema and a reusable [Semantic Parser](../domain/content.md#folio-specific-semantic-parser).
- **Motivation:** Align creation and ownership semantics without competing authoritative facts or disposable parsing infrastructure.
- **Alternatives rejected:** Joint Authority, Child-only Authority, implicit Root fallback, a separate authoritative Children List and a polymorphic Record base solely for reuse.
- **Consequences:** Direct relation projections remain derived; parsing never executes Commands; supported compound failures still need concrete Recovery design. Preserve existing runtime roles and Catalog publication.
- **Implemented in DF:** Explicit `root_owned = true`, uniform owning declarations,
  shared protected resolution and a passive cmark adapter; see the
  [implementation design](../development/plans/domain-foundation-design.md).
- **Open/Deferred:** Complete ownership operations, compound Recovery, Semantic
  Editing and open Composition/Privacy cells remain with the domain decision
  register and their Work Package gates.

## D20 — Pre-release schema policy and DF compatibility boundary

- **Status:** Implemented development policy retained in the accepted DF baseline.
- **Decision:** [All schema versions remain 1 before v1.0](../contracts/storage.md#pre-v10-refactor-policy). No existing Dataset needs preservation through the current breaking DF refactor; no migration implementation is required for it.
- **Motivation:** Permit the authorized pre-release terminology and foundation evolution without unnecessary conversion machinery.
- **Consequences:** Entry/Index/IPC version domains remain distinct; existing unknown-field, write-protection and coverage guards and all ENTRY-COMPAT/ENTRY-MIG follow-ups remain. Future real-data preservation still requires change-specific planning.
- **Implemented:** DF uses schema version 1 for Log/Document Markdown with TOML front matter and TODO TOML with Notes/Checkboxes. Log/Document retain Markdown/TOML-front-matter direction; TODO retains TOML Notes/Checkboxes.

## D21 — IR-based Command System and scoped Process execution

- **Status:** Accepted target architecture. Its DF foundation is implemented under
  the revised [Implementation Design](../development/plans/domain-foundation-design.md)
  and was formally accepted with DF on 2026-11-27.
- **Decision:** [Command System](command-system.md) owns typed IR, explicit-origin
  Processes/Composite Commands, hybrid planning and all-or-none scoped Reservations.
  Access/Mutation describe behavior, not mutually exclusive top-level Commands.
- **Motivation:** Share semantics across origins and support multi-step/dynamic
  execution while preserving bounded scheduling, fairness and data safety.
- **Supersedes:** Permanent serialization in D07 and universal mutation-permission
  use of Edit Locks in D08. Existing runtime guarantees remain during transition.
  The previous investigation-only Operation Model direction is now decided at this
  conceptual level; no final instruction set or class/API layout follows.
- **Consequences:** Preserve immutable Catalog publication, Maintenance isolation,
  lifecycle/accepted work and error/evidence meaning. Separate editing policy,
  revisions and execution protection; allow sessionless explicit business work.
  No additional Planner/Coordinator, general VM or parallel framework is required.
- **Implemented in DF:** Typed Command variant, immutable structured Command IR,
  generic coroutine interpreter, trusted Instruction Contracts, all-or-none
  multi-resource Reservations, content-fingerprint Revisions, ordered authoritative
  effects and the temporary WriterPermit/single-writer restriction. The generic
  coroutine interpreter reuses existing suspension/scheduling machinery; business
  composition lives only in IR. Trusted capturing C++ computations are permitted
  with explicit typed values and no authoritative service access supplied by the
  Builder. Checked persistence validates actual protected state without reusable
  authorization tokens; no native-code sandbox or general capability framework
  is required.
- **Open/Deferred:** Production parallel writers, complete Owned Creation,
  generalized compound Recovery, advanced conflict resolution and broader future
  instruction inventory. In-flight Catalog failure boundaries for parallel writers
  remain a later design gate.

## D22 — Contract-driven Recovery and Reliability Contract Model

- **Status:** Agreed conceptual/formal foundation, 2026-11-28. NR-Core is in
  conceptual design; implementation has not started and final scope is open.
- **Decision:** Treat the [Recovery System](recovery/README.md) as a major Folio-wide
  system, modeled as $\mathcal M=(\mathcal C,\mathcal S,\mathcal T,\mathcal E)$,
  with Contracts first. Recovery maintains applicable responsibilities under
  abnormal conditions; structural validity alone is insufficient, and neither
  rollback nor forward completion is universal.
- **Formal foundation:** The [Reliability Contract Model](recovery/reliability-contracts.md)
  owns $O=(P,C_{\mathrm{act}},G)$, prefix-based activation, history Guarantees,
  independently reusable Assumptions and their Extensions, conjunctive many-to-many
  Assignment, applicability and satisfaction. RC organization does not impose
  common Assumptions. RCs are API semantics, not Recovery-only properties.
  D24 extends the initial parameterless foundation: Assignment/applicability now
  refer to individually identifiable instantiated specifications. The original
  formulas remain valid for instantiated or singleton-domain specifications,
  not as the exclusive form of every declaration.
- **Motivation:** Derive necessary mechanisms from responsibilities and evidence,
  rather than predetermine a failure taxonomy, journal or storage-state partition.
- **Consequences:** Backend guarantees cannot depend on optional Frontend recovery;
  participant information can differ and obligations can overlap. Command,
  acceptance commitment and runtime Process remain distinct. Existing disconnect,
  draining, persistence, evidence, privacy and draft requirements retain their scope.
  Verification evidence is not universal proof of implementation satisfaction.
- **Reconciliation of prior proposals:** Universal complete planning, separate
  Normal/Vault journals and shared transaction IDs are subject to reconsideration.
  Retain two-sided durable preparation for cross-Normal/Vault work provisionally,
  including its interruption/reconciliation rationale. It is not a finalized RC;
  necessity, applicability and precise semantics require subsequent review. See
  [Persistence](../contracts/storage.md#planned-transactions). Existing encrypted
  recovery and non-Cache durability constraints remain.
- **Not required:** A runtime RC interpreter, Contract Graph, general participant
  observation model, general transaction framework or speculative Vault abstractions.
- **Open/Deferred:** [Concrete RCs and remaining design questions](recovery/README.md#unresolved-design-questions),
  including durable Acceptance across Backend crashes, Composition, non-conjunctive
  Assumptions, history/liveness, Correctness/Fault/Evidence, recoverability, policy,
  architecture/persistence, further tooling and final NR-Core scope. D23 selects
  the initial structured specification representation.
  Examples do not establish normative guarantees. D13/D14 retain their planned
  official-Frontend draft/security scope; they are not requirements for every client.

## D23 — Concrete Reliability Contract specification representation

- **Status:** Selected specification conventions and Recovery principles; concrete
  drafts require designer review. No NR-Core implementation authorization.
- **Decision:** [YAML Catalog](recovery/catalog/README.md) owns concrete RC and
  Assumption predicates, with semantic hierarchical symbolic IDs, recursive
  natural-language predicate objects and independent conjunctive Assumption lists.
  This initial bare-ID representation is parameterless; D24 supersedes any
  implication that bare IDs exhaust Assignment syntax. Parameterized YAML syntax
  remains pending, with no automatic reinterpretation of existing entries.
  Markdown owns conceptual rationale and unresolved questions. No duplicate
  authoritative concrete representation or separate relationship index.
- **Model retained:** Obligation 3-tuple, prefix activation, history Guarantees,
  external Assumption Assignment and universal satisfaction remain unchanged.
  Participant roles/status/evidence are specification metadata, not new modules
  or mathematical objects.
- **Recovery direction:** Preserve information and operation intent according to
  their concrete responsibilities; completion is owed after operation-specific
  durable activation, not universally at Accepted. Weak Replacement preservation
  permits an admissible old OR replacement state, without general previous-version
  retention, and cannot discharge stronger completion. Recovery interruption and
  overlapping participant duties remain within history semantics.
- **Implementation freedom:** No universal journal, plan, receipt, replay,
  transaction engine, RC interpreter, native sandbox or Editor checkpoint mechanism.
- **Open:** [Concrete decisions](recovery/catalog-review.md), especially fault and
  progress boundaries, Move/Save activation/discharge, Create/Directory recovery,
  draft establishment/discharge, lifecycle and real-data compatibility. New YAML
  drafts do not weaken current contracts or finalize these missing semantics.

## D24 — Parameterized Reliability Contract specifications

- **Status:** Designer-selected model revision, 2026-11-29; documentation only.
- **Problem:** One whole-History Assumption could exempt unrelated responsibility
  instances when its condition failed for only one Record or operation.
- **Decision:** The [model](recovery/reliability-contracts.md) defines independent
  admissible Parameter Spaces, Obligation families $O(x)$ and Assumption families
  $a(x)$. Universal satisfaction quantifies over instances outside each instance's
  applicability implication. Assignment maps identifiable declared instances to
  instantiated History Predicates; ordinary function application supplies bindings.
- **Preserved:** Instantiated 3-tuple, prefix-only Activation, State positions,
  complete-History Guarantees/Assumptions, Extensions as subsets of History Space,
  conjunctive Assignment, RC organization, refinement and universal satisfaction.
  Parameterless specifications use a singleton domain, recovering the old model.
- **Clarification:** Equal responsibility tuples do not merge distinct declared
  specifications or their Assignments. Parameters are semantic, not runtime IDs;
  there is no universal parameter domain, extraction mapping or new tuple field.
- **Supersedes:** Parameterless-only reading of D22's original declarations and
  D23's bare-ID Assignment representation. Their other decisions remain valid.
- **Deferred:** Concrete domains/predicates/applications, YAML parameter syntax,
  remaining [Catalog questions](recovery/catalog-review.md), Fault/Evidence and
  history/liveness details. No Catalog migration, new tooling, Recovery architecture
  or NR-Core implementation is authorized by this revision.

## D25 — Parameterized Assumptions and initial Fault Coverage

- **Status:** Designer-selected specification consolidation, 2026-11-30; no
  Recovery architecture or implementation authorization.
- **Decision:** The [nine Assumption declarations](recovery/catalog/assumptions.yaml)
  use `parameter_space.name` and normative `parameter_space.domain`, separately
  from the predicate-valued `definition`. Their definitions and responsibility
  boundaries are established; application-specific scopes and assignments remain
  subject to concrete design. Existing IDs are retained; Eventual External Resource
  Availability is added. No global parameter registry is required.
- **Model authority:** D24's parameterized model is the sole normative model;
  original definitions remain instantiated/singleton special cases or history.
  This supersedes D24's deferral of Assumption declaration syntax and definitions,
  while Obligation parameter/application syntax remains open.
- **Coverage:** The [initial target policy](recovery/README.md#initial-fault-coverage)
  covers applicable preservation through process/OS failure, power loss subject
  to storage semantics, disconnect, response loss, resource unavailability and
  repeated interruption. No general physical-disaster redundancy or unconditional
  liveness under indefinite external interruption is required. This is target
  responsibility, not a claim of current implementation satisfaction.
- **Assignment:** External liveness conditions must not remove independent safety
  or preservation. Split Obligations where applicability actually differs, without
  a mandatory decomposition. Folio defects, scheduling failures and business
  conflicts are not external-resource exclusions.
- **Transition:** Former bare-ID references to parameterized declarations are
  explicitly retained as pending declaration references, not valid instantiated
  assignments. Existing Guarantees and incorporated supported-use limits retain
  their strength; no default parameter or all-instance application is implied.
- **Open:** [Concrete RC decisions](recovery/catalog-review.md), particularly
  Move/Save/Create activation, completion/discharge, changed prerequisites,
  reconciliation/service readiness and Frontend protection; concrete application
  validation, storage failure domains/intervals and liveness strength. No new
  formal Fault Model, Recovery mechanism or permanent tooling is selected.

## D26 — Authoritative Recovery responsibilities

- **Status:** Designer-reviewed Group B consolidation, 2026-11-30. Future
  requirements; no Recovery architecture or implementation authorization.
- **Decision:** [Concrete YAML](recovery/catalog/review.yaml) owns operation-scoped
  Move preparation/preservation/completion, Save preparation/replacement retention/
  completion, Create preparation/preservation/completion/identity integrity,
  Directory creation context preservation/logical-completion integrity, and shared
  discharge and authoritative authorization/conflict integrity. Existing
  weak Replacement Preservation supplies Save safety without duplication.
- **Selected boundaries:** Move context is protected from durable establishment,
  before placement changes; completion resolves Source as well as Destination.
  Save protects actual replacement information; payload persistence can establish
  responsibility without a preceding plan. Create binds fulfillment to its
  determined identity without unintended additional Records. Separate submissions
  acquire no general deduplication or exactly-once guarantee.
- **Discharge:** Valid operation-specific abandonment, explicitly authorized
  supersession or another established contractual condition is required. External
  liveness failure, missing evidence and interruption do not themselves discharge.
  Applicability failure is not a discharge fact. Independent preservation,
  authoritative integrity and truthful outcomes remain constrained.
- **External boundary:** No automatic-completion requirement despite relevant
  uncoordinated external prerequisite invalidation; no destructive conflict
  permission or false success follows. Existing coordinated-access semantics
  are not extended across downtime. An operation-specific Assumption remains
  candidate pending application review, alongside the nine established declarations.
- **Representation:** RC-level operation domains are shorthand for the illustrated
  Obligation domains, not mandatory common RC parameterization. Application
  directions are recorded, while nonempty bindings stay explicitly pending.
  Existing API success semantics remain; authoritative completion, derived-state
  consistency and confirmation are distinct.
- **Consolidates:** Earlier Move/Save incomplete directions are now approved future
  specifications with concrete binding work remaining. Generic incomplete context
  drafts do not duplicate their normative ownership. Existing symbolic IDs are
  preserved where responsibilities are refined.
- **Open:** [Specific residual questions](recovery/catalog-review.md): application
  syntax/scopes, external-invalidation candidate, permitted abandonment/supersession
  workflows and exact Directory activation/completion. Group C reconciliation and
  service semantics, Group D Frontend preservation, NR-Lifecycle and Recovery
  implementation remain subsequent work.

## D27 — Reconciliation and Service responsibilities

- **Status:** Designer-approved Group C specification consolidation, 2026-11-30;
  future Recovery requirements, not implementation acceptance.
- **C-I:** Permit scoped restrictions with established correctness and isolation,
  including indirect dependencies. Initial implementation may conservatively
  restrict globally. Existing global Catalog Inconsistent restrictions remain.
- **C-II:** Evidence-based outcome classification and uncertainty interpretation;
  no universal historical outcome lookup. Backend and Requesting Frontend each
  owe their own duties. MutationId, missing confirmation and current equivalence
  do not prove historical execution or authorize replay.
- **C-III:** Conditional eventual removal of a Recovery-induced restriction when
  its justification is resolved and removal prerequisites remain satisfied, under
  applicable external conditions. Activation remains prefix-only; persistence
  of prerequisites belongs to the Guarantee. Other justified restrictions remain.
- **Consolidation:** [YAML](recovery/catalog/review.yaml) adds recognition of actual
  durable responsibilities, evidence integrity, non-abandonment, blocked handling,
  derived readiness/resolution independence, admission, restoration, outcome and
  intervention duties. Existing Catalog projection/publication, Frontend retry,
  outcome and Group B continuation/discharge guarantees are reused without duplication
  or weakening. Conservative containment does not depend on retrieving evidence.
- **Boundaries:** Integrity, resolution, projection consistency and outcome knowledge
  differ. Structural validity cannot authorize destructive resolution; successful
  Refresh cannot alone resolve outstanding responsibilities. Service admission is
  distinct from runtime IPC Acceptance. No scheduler, global Recovery phases,
  readiness enumeration, receipt service or intervention interface is selected.
- **Pending:** Individual nonempty Assumption applications, final binding syntax,
  workflow-specific stronger historical evidence and additional authorization,
  Group D Frontend preservation, Directory/lifecycle/compatibility specifics and
  history/liveness verification. The model, nine Assumptions, Fault Coverage and
  Group B candidate remain unchanged. Architecture and implementation remain separate.

## D28 — Frontend Preservation responsibilities

- **Status:** Designer-approved Group D specification consolidation, 2026-11-30;
  approved future requirements, not implementation satisfaction.
- **D-I:** Ordinary editing may have an unprotected window. Meaningful checkpoint
  progress must not indefinitely neglect pending or quiescent information under
  applicable conditions. No numerical loss bound, timing or edit-count setting.
- **D-II:** Official draft-preserving Save, content Create and recovered-content
  Apply must protect the exact submission and necessary reconciliation context
  before any transmission to Backend. Failure withholds transmission; optional
  labeling cannot bypass the gate. Ordinary protocol clients do not inherit these
  additional preservation duties. Backend contracts remain independent.
- **D-III:** Sufficient evidence of required authoritative protection may discharge
  the corresponding information responsibility without proving historical execution.
  Content equality alone is insufficient. Create requires appropriate identity /
  creation-instance association. Later edits and independent responsibilities remain.
- **D-IV:** Actual outstanding durable drafts must eventually become accessible for
  authorized retrieval/restoration under applicable external conditions, including
  undiscovered drafts. Restore does not authorize Apply. Legitimate protected
  supersession is allowed; age alone never abandons unresolved protected information.
- **Consolidation:** [Catalog](recovery/catalog/README.md#group-d-consolidation)
  refines existing draft, submission and discharge IDs and separates establishment,
  retention, status, release and restoration applicability. No universal transfer,
  historical lookup, permanent Undo History or duplicate physical-copy requirement.
  Current Viewer/navigation/session preservation does not implement durable drafts.
- **Reference:** [Vim behavior](../development/plans/application.md#draft-preservation-behavior-reference)
  is non-normative future Editor/NR-Draft inspiration, not a compatibility target.
- **Pending:** Concrete evidence, workflow authorization/context and parameter
  applications; final binding representation and Catalog semantic consolidation
  follow. A–D responsibility directions are complete; Directory, lifecycle,
  compatibility/migration and history/liveness refinements remain. No Editor,
  persistence format, Recovery architecture or implementation is selected.

## D29 — Catalog parameter and application representation

- **Status:** Designer-approved E-I, E-II and E-III, consolidated 2026-12-01;
  specification engineering, not implementation acceptance.
- **E-I:** Individual parameterized declarations use `name`, locally bound `symbol`
  and normative `domain`. Parameterless declarations omit `parameter_space` and
  retain singleton-domain semantics. No runtime type registry or parameter IDs.
- **E-II:** Uniform Assumption Application objects contain `assumption` and a
  semantic `argument` for parameterized declarations; parameterless applications
  omit the argument. Empty Assignment remains explicit. Distinct arguments can
  apply the same declaration more than once, conjunctively.
- **E-III:** Parameter Spaces belong only to individual Assumptions/Obligations.
  Group B RC shorthand is expanded; no inheritance, shared RC parameters or
  common Applicability Domain follows from organization.
- **Migration:** [Catalog conventions](recovery/catalog/README.md) distinguish
  resolved applications from explicitly pending proposals. Six ordinary/post-
  interruption liveness pairs bind each actual interruption independently, avoiding
  undefined resumption arguments and any restart requirement for normal execution.
  The ordinary case retains its original outcome as an alternative to actual
  interruption activating the paired duty; interruption never discharges the underlying
  responsibility. This covers forced and orderly interruption without requiring
  Runtime Survival. Existing IDs, statuses, implementation evidence and responsibility
  strength are retained; new counterpart IDs express required interruption coverage.
- **Residual blocker:** The [external-invalidation candidate](#d30--external-invalidation-and-catalog-closure)
  remains unassigned and unapproved. Six Move/Save/Create completion declarations
  retain explicit pending proposals; their approved policy is not silently replaced
  by an unconditional completion claim or an adopted exclusion. This prevents full
  closure of those Assignments and the complete normative NR-Core foundation.
- **Limits:** Groups A–D responsibility decisions and the mathematical model remain
  in force. Workflow evidence/context, Directory boundaries and deferred lifecycle,
  compatibility and verification topics retain their gates. No Recovery architecture,
  persistence mechanism, scheduling or implementation is selected.

## D30 — External invalidation and Catalog closure

- **Status:** Designer-approved final general Catalog closure, 2026-12-01;
  specification acceptance, not implementation satisfaction.
- **Decision:** Establish `assumption.external-interaction.operation.completion-prerequisites`
  as **No External Invalidation of Completion Prerequisites**, with local x over
  OperationCompletionContext. All ten Assumptions are now established. Bind this
  declaration to ordinary and `.after-interruption` Move/Save/Create completion only;
  remove their six pending records. D29's residual blocker is resolved.
- **Policy A:** No externally caused invalidation of necessary authorization or
  authoritative prerequisites while the operation's durable completion responsibility
  is outstanding. Later restoration does not make the complete-history Assumption
  true again. The stronger Eventual Prerequisite Stability completion policy is not
  selected. Assumption failure never discharges or erases actual responsibilities;
  independently applicable non-abandonment requires available authorized progress.
- **Distinct boundaries:** Coordinated Authoritative Storage Access continues to
  exclude external writers bypassing the applicable coordination boundary as misuse.
  Otherwise permitted out-of-session changes need not be misuse but can invalidate
  operation-specific prerequisites. No all-downtime coordination interval or universal
  external-editing prohibition is added. Folio-managed API operations, internal
  admission/concurrency defects, unrelated changes and interruption alone are not
  external prerequisite invalidation; the interval ends at responsibility resolution.
- **Continuity:** Focused review of the six ordinary/post-interruption liveness pairs
  found no substantive contradiction. Normal histories require no restart; each
  actual relevant interruption has an explicit parameter and repeated interruption
  retains continuation under the unchanged stable-resumption condition. Preservation
  and safety assignments are unchanged; Runtime Survival remains limited to ordinary
  unprotected checkpoint establishment and excludes no Folio-owned defects.
- **Readiness and gates:** The Catalog is sufficiently established as the normative
  specification foundation for Recovery System Architecture. Operation authorization/
  continuation evidence and Directory boundaries remain relevant NR-Core delivery
  gates; Frontend protection evidence, Create association and abandonment/supersession
  remain workflow-specific gates. Deferred lifecycle, compatibility, Vault/Git and
  detailed verification scope is unchanged. No architecture or implementation work
  begins with this closure.


## D31 — Backend Recovery R1 and Journal abstraction

- **Status:** Designer-approved architectural direction, 2026-12-01; documentation
  consolidation, not implementation or RC satisfaction evidence.
- **Owners:** [Backend R1](recovery/backend.md), [Journal](recovery/journal.md), and
  [remaining design work](../development/plans/recovery.md#remaining-r1-design-work).
  The RC Catalog remains normative; its declarations and mathematical model are unchanged.
- **Model A:** Independent infrastructure enforces its own contracts; business
  modules compose capabilities and own business validation, authorization, payload
  codecs, continuation and discharge. Reusable capabilities remain distinct from
  orchestration. No universal tokens, Recovery Unit, PreparedOperation, persistent
  execution plan, centralized business state machine or separate Validation System.
- **Compatibility:** Durable responsibility is independent of authoritative change
  status, failure cause, evidence and Process result. Preserve fatal handling and
  known effects. RAII manages runtime resources; durable resolution is explicit
  and reportable. Public result/protocol implications remain later design work.
- **Journal:** Handle-based persistent information infrastructure, with independent
  Ticket identity, dispatch_key, Journal format version and opaque business payload.
  Append-only ordered Ticket History and Open → Closed lifecycle are approved;
  business-authorized durable closure establishes reclamation eligibility. Runtime
  interruption or handle destruction does not close a Ticket. No Event Sourcing,
  full data copies, universal progress format or concrete schema/API is mandated.
- **Boundaries:** Discovery/dispatch orchestration is outside Journal; no named
  coordinator or scheduling placement is selected. Reclamation/compaction is planned
  maintenance, not an implicitly expensive ordinary operation. Diagnostic logs
  remain separate and non-authoritative, without payload copying or a logging
  prerequisite for reclamation. Future planned continuation is supported as an
  extensibility direction, without Batch workflow or Vault representation design.
- **Deferred:** Interface and Persistence Protocol, storage/evidence/integrity and
  completeness, maintenance, orchestration and Execution/lifecycle integration.
  Frontend architecture remains separate. Earlier concrete interfaces and journal/
  complete-plan proposals are historical inputs, not promoted by this decision.

### D31 follow-up — standalone Journal foundation

The reviewed consolidation identifies the Backend Recovery System itself as
infrastructure, with Journal as one constituent capability and Ticket management
inside Journal. Logical discovery/dispatch/continuation/service-safety responsibilities
remain unplaced. Model A and business ownership are unchanged.
Future Execution integration should reuse typed Results, required-success handling,
block propagation, scoped resources and fatal boundaries, avoiding repetitive manual
business IR propagation while retaining inspectable outcomes. Normal/Recovery paths
reuse business capabilities; no IR integration or universal execution abstraction
is implemented. Execution is not the sole consumer of Recovery capabilities.

The authorized standalone implementation selects the native Handle API, immutable
per-Ticket Event files, explicit whole-Ticket retirement/reclamation, bounded access
and an exclusive root lease. [Implementation design](recovery/journal-implementation.md)
owns concrete details and platform limits;
[I/O investigation](../development/reports/journal-io-investigation.md) retains open
coordination questions. These selections do not modify RCs, establish business
Recovery satisfaction, or implement automatic dispatch/lifecycle integration.


## D32 — I/O capabilities and Recovery-owned persistence

- **Status:** Designer-approved boundary, implemented 2026-12-02.
- **Owners:** [I/O](../contracts/io.md), [shared persistence](recovery/persistence.md),
  [Backend Recovery](recovery/backend.md) and the [Recovery plan](../development/plans/recovery.md).
- **Decision:** Shared I/O abstracts OS/filesystem capabilities and runtime native
  resources. Basic atomic/staging/durability protocols and their evidence belong
  to Recovery, independently of Journal. Actual cross-role reuse places them under
  `lib/recovery`; Journal remains Backend-private. Raw handle synchronization and
  namespace operations stay I/O. Safe path-based persistence barriers compose them.
- **Dependencies:** Consumers may use I/O directly; shared Recovery → I/O;
  Backend Journal → shared Recovery/I/O. Neither foundational path requires Tickets.
  No separate Persistence System, RecoveryInfrastructureSystem or universal manager.
- **Preservation:** Existing protocols, temporary refusal/cleanup policy, evidence,
  role boundaries, file formats, D31 and the normative RC Catalog/model remain in
  force. No general Entry repair, business Journal/IR/lifecycle integration or new
  platform durability claim is introduced.
- **Follow-up:** Journal Storage Redesign evaluates whole storage organization,
  metadata overhead, persistence/integrity/reconciliation, bounds and maintenance.
  Repeated full-history validation/sync is one symptom, not an isolated optimization
  target. No replacement storage representation is selected. RequestCoordinator::Ticket
  terminology remains a separate TODO.


## D33 — Single-file Journal storage

**Status:** approved direction; implemented by REC-STORAGE-01.

Replace provisional directory-per-Ticket/file-per-Event storage with one UUID-named
append-only Ticket file: versioned Ticket header, sequential integrity-checked
self-delimiting Frames, direct lookup, whole-file reclamation, no persistent global
index or compaction engine. D31 logical semantics and D32 dependency boundaries
remain unchanged. [Implementation design](recovery/journal-implementation.md) owns
concrete encoding, bounds, storage assumptions, evidence and platform limitations.

Open reuses Recovery atomic no-overwrite publication under the existing root lease.
Append/Close directly append one Frame then synchronize; complete visible bytes
alone are not confirmed durable. Shared runtime metadata avoids repeated history
processing and is invalidated by uncertain/fatal persistence and reclamation.
Initial/invalidated access validates the bounded prefix and confirms durability.
Only a recognizable short final Frame may be truncated under the documented stable
durable-prefix assumptions; corruption and ambiguous information remain protected.
Incomplete Events have no logical effect. Unlink plus namespace synchronization
reclaims a durably Closed whole file without a retirement namespace.

The unintegrated pre-release old format is recognized and rejected without
conversion/deletion. No business Recovery, execution/lifecycle integration,
scheduling, storage engine or business RC satisfaction is established.

## D34 — Neutral Persistence and Backend Recovery execution

**Status:** approved direction; implemented capability boundaries. Supersedes only
D32's assignment of generic persistence protocols to Recovery. D31 logical Journal
semantics, D33 storage, D32 I/O/protocol separation and the normative RC Catalog/model
remain unchanged. This does not establish business-specific RC satisfaction.

Generic atomic publication/replacement, staging, conservative pending-artifact
refusal, durability sequencing and protocol errors/evidence belong to neutral shared
`folio::persistence`, in `lib/include/folio/persistence/` and `lib/src/persistence/`.
Consumers migrate directly; no forwarding Recovery APIs remain. Persistence depends
on shared I/O/Core, never Journal, Command IR or a Backend instance. There is no
Persistence runtime or general Native Operation Layer. Journal remains Backend-private
Recovery infrastructure and owns its Ticket semantics.

One explicitly lifecycle-owned `recovery::RecoverySystem` provides Journal access.
Backend Bootstrap provisions it after RepositoryOwnership and before admission;
Finish drains execution, releases Process handles and finalizes Recovery before
releasing Backend ownership. No lazy construction or durable destructor actions.
Windows activation is blocked by missing Journal directory durability; existing
Windows service paths continue, while Journal instructions report unavailability.
[Backend architecture](recovery/backend.md#runtime-instance-and-provisioning) owns
roots, acquisition failure and handle/finalization details.

The existing Command interpreter executes trusted Journal instructions; native
Journal stays IR-independent. Process-local copyable references share a move-only
Ticket. Required-success convenience reuses typed Results/block propagation;
explicit outcomes remain inspectable. Journal observations are separately retained
through ordinary/fatal completion, never business authoritative effects or IPC.
No business workflow, automatic dispatch, registry or scheduler is introduced.

Future business recovery should expose justified granular native capabilities and
compose ordering/protection in Composite Commands. Capability owners retain their
invariants; neither mechanical decomposition nor universal preparation/execution
phases are selected. The Recovery plan includes a Repository architecture review
gate after relevant business integration, without authorizing restructuring now.

## D35 — Backend architecture consolidation

**Status:** approved; implemented after the Repository/Orchestrator review.
Supersedes earlier assignments of general dispatch and Edit Lock ownership to
AccessOrchestrator/MutationOrchestrator. Preserves D31–D34 and normative RCs/model.

Retain NormalRepository as the native authoritative Normal-storage boundary,
including layout/locator, identity/compatibility, encoding/Revision, persistence,
scan and publication/continuation invariants. No universal Vault Repository is chosen.
Dissolve general Access/Mutation Orchestrators: Composite Commands own business
ordering; typed trusted instruction implementations own application enforcement,
Snapshot construction and result adaptation. Operation-specific Recovery protection
remains outside Repository. No replacement general Native Operation Layer.

BackendContext explicitly owns EditLocks, separating weak Session editing
authorization from Process Reservations. Retain CatalogCoordinator's synchronized
publication, readiness, callbacks and finalization. Retain CatalogMaintenance with
native implementation alongside Catalog infrastructure; application maintenance
adaptation stays with typed Instructions. Preserve the single managed publication
path and existing normal/Recovery evidence and protection semantics.

REC-REPOSITORY-01 is resolved by this retention and boundary consolidation.
[Implementation and lifecycle](backend-consolidation.md) record concrete APIs and
migration. Remaining development is Backend Directory Recovery, Recovery/maintenance
consolidation and Backend-specific RC verification; Frontend implementation is outside
current scope. Existing naming cleanups and platform verification limits remain.
