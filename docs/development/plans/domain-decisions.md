# Domain decisions and future work register

This register owns unresolved design, candidate solutions and deferred features
for the [domain specification](../../domain/records.md). Accepted concepts stay in
their canonical domain documents; [coverage and migration](domain-integration.md)
and [current status](../status.md) remain separate. No item authorizes implementation.
Existing TODO identifiers in contracts and other plans retain their owners.

## Scheduled design gates

The accepted [roadmap gate map](../roadmap.md#design-gate-map) assigns these open
questions to Work Packages without changing their meaning. DF handles the
Ownership/Composition foundation and compatibility; DO handles full ownership
operations; SC handles content grammar/propagation; TS/EH handle temporal and quota
semantics; SE handles interactive editing; VE/VR handle Privacy and cross-domain
recovery. NR-Core/NR-Lifecycle and NA/NR-Draft resolve early safety/lifecycle/editing
questions alongside their concrete scopes. GS owns later sync conflict design.
Questions are resolved before the dependent capability, not all before DF or early
Normal use. Candidate solutions below remain candidates.

## Ownership and Semantic Editing

| Decision | Accepted boundary | Remaining choice / candidate |
| --- | --- | --- |
| Habit Composition | Log is Root-only; Root accepts all five Types; remaining confirmed cells are in the Composition matrix | Habit→Document/TODO/Event/Habit are open; Habit as a leaf is a reasonable candidate, not a decision |
| Transfer | Extract selected subtree to Root; retain UUIDs, internal ownership, physical locations and Privacy | Not unrestricted arbitrary reparenting; large-subtree UX remains undesigned |
| Previous Owner representation | Extraction changes Owner without erasing internal relationships | Converting previous representation to ordinary Ref is a candidate, not mandatory |
| Ownership representation edits | Intelligent IDE-like interaction preferred; semantic effects must be considered | Direct Domain operation versus diagnostic/warning/confirmation; removal meaning and timing of any Mutation remain open |
| Semantic Editing architecture | Extend the shared Command System and reuse async typed IPC where suitable | Analysis responsibility, local vs Backend validation, communication timing, intermediate edit state, preview and confirmation protocol |
| Creation and persistent relation | Owner Authority and explicit Root are confirmed; Joint/Child-only Authority and implicit Root are rejected | DF implements `root_owned = true`, unified `rel=owned` recognition and passive resolution for supported paths; DO/NR-Core/GS own interrupted creation, missing established targets and their conflict/recovery handling, with no automatic recreation |
| Ownership invariants and projection | One authoritative declaration per UUID; direct Owner/Children indexing, traversable ancestry/descendants; invalid authoritative Ownership is not itself Catalog Inconsistent | DF implements whole-tree validation and direct projection indexes for supported maintenance/operation paths; DO/Recovery/GS extend handling for their concrete failure scenarios |
| Shared component and Parser | Composition-based common data/behavior and reusable Folio-specific Semantic Parser are confirmed | DF implements `RecordProperties`, Snapshot/metadata integration, the shared content module, cmark-backed source recognition and minimum ownership grammar; SC/SE extend rather than replace |
| Command System implementation | [D21](../../architecture/decisions.md#d21--ir-based-command-system-and-scoped-process-execution) confirms typed IR, Processes, hybrid planning, scoped Reservations and optional Session context; earlier investigation-only direction superseded | DF implements the [concrete design](domain-foundation-design.md) for IR, composition, continuations, resources, revisions, effects and context; production parallel-writer Inconsistent boundaries and later instruction breadth remain deferred |

“Semantic Editing” is a provisional name. No automatic cascade deletion or mandatory
confirmation policy has been selected. Current editing contracts do not specify
continuous interactive semantic analysis before Apply.

## Application execution design gates

The [Command System](../../architecture/command-system.md) is confirmed, not an
open Interpreter proposal. The [DF plan](domain-foundation.md#review-gates) records
the accepted implementation boundary and scheduling decisions without duplicating
domain semantics. Concrete IR, authored Process representation, continuation and
bounded-wait mechanisms are implemented for DF. Revision validation is implemented;
advanced conflict presentation and dependency rules remain later work. Parallel
writers are permitted architecturally and deferred until Repository/publication/
in-flight Inconsistent assumptions are addressed.

Owner Drafts do not create authoritative Children before Save. Save explicitly
resolves parsed declarations and invokes Commands; persistence hooks do not.
DF must settle minimal grammar and non-executing handling of declarations outside
its supported operations. DO/SC resolve compound Save, instruction boundaries,
write order, consumption/history and operation-specific Recovery. Existence alone
does not prove creation/Ownership success; missing established targets are not
automatically recreated. Unsaved preview and future semantic interaction remain
NA/SE design, not parser side effects.

## Concrete DF implementation decisions

The accepted architecture/scope are not reopened. The
[Implementation Design](domain-foundation-design.md) records the implemented typed
variants and structured Command IR evaluated by a generic coroutine interpreter;
one scheduler with all-or-none resource
grants and a temporary WriterPermit; existing Move for dynamic/repeated
Reservations; exact-byte BLAKE2b revisions; per-effect results; explicit Root
persistence and an ownership URI subset; cmark-backed passive recognition; and
NotApplied/preserved-draft Save rejection for unsupported creation.

The exact syntax/DF Save policy, cmark dependency and exact Snapshot/
indexed-or-excluded guard changes were accepted for implementation. Remaining
decisions concern deferred capabilities and later WPs. DO/NR-Core own interrupted
pending-declaration finalization, compound execution/recovery and future
intended-UUID acquisition workflows.

## Content syntax and propagation

- Structured fenced namespaces: root `folio::`, nested `folio::experiment::result`;
  bare `folio` reserved. Exact value grammar, type system, units, reserved names,
  invalid/misspelled built-in keys, namespace rules, validation and query semantics
  remain open. Decide custom-property applicability, including Log restrictions,
  and the useful Metadata boundary without excessive classification.
- URI principles are UUID/Catalog resolution, auxiliary paths, explicit aliases and
  Markdown section fragments. Exact URI grammar, parameter spelling, alias flag
  serialization/default and anchor conventions are not finalized. Working direction:
  default non-alias behavior with explicit alias designation. Do not invent a
  second Command language or confuse blocks with URIs.
- Historical HTML-comment annotations are illustrative, not a parser contract.
  Determine preservation and interpretation rules, including external edits.
- Successful embedded Commands cease to be pending instructions. Execution triggers,
  failure representation, retries, consumed-command transformation and historical
  storage details remain open. Reading/rendering/rebuild/sync/ref resolution never
  auto-execute, and transport must not replay unconfirmed Mutations.
- Contextual Action History is business facts, not a mandatory centralized audit
  service. Determine which operations warrant facts and how historical versus live
  representations are distinguished. Not every Mutation needs a history entry.
- Propagation direction includes non-aliased titles and relevant business state,
  preserving explicit aliases and historical facts. Exact ownership/ordinary Ref
  rules, privacy checks, timestamps and consistency/recovery boundaries remain open.
  No indiscriminate body/property/timestamp copying. Auxiliary path updates are
  low-priority maintenance; future Recovery/Batch foundations may help.

## Persistence planning

The [pre-v1.0 policy](../../contracts/storage.md#pre-v10-refactor-policy) is confirmed,
not an open versioning decision: schemas remain 1; current DF needs no Dataset
migration implementation. DF still selects concrete serialization and API/format
transitions, including explicit Root ownership and Owner-content declarations.
Future compatibility/migration needs retain ENTRY-COMPAT/ENTRY-MIG owners and safeguards.

## Properties and organization

- Universal Tags across all Types is accepted. Shared value/serialization/query
  mechanisms are reused. Global Tag creation/rename/delete/reference propagation
  needs its own scope; no completed global Tag service exists today.
- Directory remains a single-level UUID-backed Entry. No user Directory for Log;
  Document/TODO support retained. Event/Habit applicability is a reasonable extension,
  not a finalized full matrix.
- Non-root creation should have organized initial placement. Per-Type inbox is the
  working direction; display name `inbox` is a candidate, `_inbox` is rejected.
  Reuse UUID-backed Directory where suitable, not a literal arbitrary folder.
  Identity, creation, protection, rename and placement policy remain open, including
  Types whose Directory support is not yet decided.
- Existing empty Todo titles remain supported. Future UI validation/input guidance
  is separate; no generated title or title migration is required.

## Temporal decisions

- Preserve Timestamp/TimestampContext/DateContext, native precision, required
  nonempty persisted timezone and optional location. No optional-timezone change.
  DueDate maps conceptually to Deadline; Scheduled is additional.
- Exact temporal/rule serialization, timezone identifiers/conversion/invalid-zone
  policy, DST and all-day/date-only/multi-day boundary rules remain to be specified.
  Offset-bearing sketches are not accepted by the current UTC-only text parser.
- One structured recurrence infrastructure serves Event/Habit and applicable TODO
  recurrence. No full RFC 5545 commitment or scripting language is selected.
- Event Start required, End optional; initial anchor begins series; optional `until`
  means indefinite if absent. Count, complex calendar rules, occurrence exceptions,
  individual cancellation/rescheduling and advanced series manipulation are deferred.
- Habit calendar recurrence, interval recurrence with min/max behavior, periodic
  quota, weekly N-times and basic consistency visualization are confirmed MVP.
  Quota period boundaries, timezone changes and counting multiple same-day Check-ins
  need decisions. Statistics remain derived from authoritative Check-in History.
- TODO Org `+`, `++`, `.+` mappings and advanced repeating-task behavior need detailed
  design; no repeating-task state machine is implied.
- Frontend contextual clock formatting remains **TIME-02**, owned by the Application
  plan. Business recurrence/timezone evaluation is a separate shared concern.

## Privacy and encryption

The [Vault plan](vault.md#ownership-and-cross-privacy-design) owns the security
integration questions and candidate Hidden restriction. Normal/Protected/Hidden
are retained. Descendants cannot be more publicly accessible than ancestors, but
that direction is not a complete matrix.

Open topics: exact compatibility matrix; Hidden ownership restrictions;
user-controlled representations; encryption/visibility; ordinary Refs; ownership
representations; historical annotations; title/path/state propagation; extraction;
future Privacy changes; compound Normal/Vault operations. Consider the same exposure
through Command results, contextual history and cancelled representations. UI hiding
cannot protect plaintext in Normal files. Encrypted annotations/new cryptography
are not selected solutions. Resources and future LLM interfaces also need privacy
and authorization boundaries.

## Lifecycle and compound consistency

- Cancel is business cancellation, never Trash/deletion. Decide post-cancellation
  authoritative persistence, addressability, active visibility and historical
  representation. Do not infer physical file removal.
- Delete is removal associated with Trash and removes the original ownership
  representation. Define descendant cascade/retention, ordinary reference treatment,
  Restore, conflicts, partial application and recovery. Extract Subtree is a way to
  preserve selected descendants first, not an existing backend guarantee.
- Trash temporarily retains deleted data with automatic/manual clearing. Retention
  duration, cleanup policy and Restore semantics remain open.
- Archive is separate. Visibility, descendant effects, Ownership, Agenda/Browser and
  Trash interaction are undesigned. Retaining data outside active scope resembles
  Trash conceptually; a common implementation module is not chosen.
- Durable Journals, compound planning, recovery queues/candidates, interruption
  evidence, partial-application resolution, receipts and coordinated Normal/Vault
  operations need design under the existing Recovery/Mutation owners. Sequential
  execution and atomic I/O alone do not provide these guarantees.

## Deferred features

This list preserves scope; confirmed MVP requirements above must not be moved here
merely because their implementation is absent.

| Area | Future topics |
| --- | --- |
| Document/resources | Attachment/resource system; identity/sharing; ownership/lifecycle; Privacy; export/publishing including HTML/PDF |
| Document presentation | Configurable layouts, ordinary reading, outline-focused, technical-document, minimal-writing; cover, summary, automatic TOC; folding/section focus refinements |
| Event/recurrence | Advanced rules/calendar expressions, exceptions, single-occurrence cancellation/rescheduling, recurrence count, series manipulation |
| TODO | Detailed repeaters, advanced recurring-task behavior, any future dependency model |
| Habit | Pause/Resume, advanced statistics, quantitative goals and advanced behavior analysis |
| Folio-wide | Archive, Clocking, advanced Query/Information Views, optional user-initiated structured LLM interface, scripting/plugins and extension architecture |
| Editing | Semantic Editing, interactive Frontend–Backend editing communication; no chosen concrete protocol |
| Security/consistency | Expanded Privacy/Encryption/Ownership design, durable compound operations and Recovery; key/format/security review |
| Frontends | Possible Emacs/Neovim compatibility without dependence on Org syntax; image/TeX rendering and broader frontend support |

[Application](application.md), [Recovery](recovery.md), [Vault](vault.md),
[Git Sync](git-sync.md), [roadmap](../roadmap.md) and the contract follow-up sections
continue to own existing unrelated TODOs. Phase 4.4b is paused, not cancelled.
Editor, Save/Discard, close lifecycle (**ALERT-03**, **ALERT-06**), navigation/keybinding
work, copying verification (**VIEWER-COPY-01**), **TIME-02**, compatibility/Migration,
reconnection and native verification must not disappear during later refactors.
