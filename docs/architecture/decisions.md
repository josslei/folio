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
