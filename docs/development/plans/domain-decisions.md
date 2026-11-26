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
| Semantic Editing architecture | Extend existing Access/Mutation/async typed IPC where suitable; no replacement assumed | Analysis responsibility, local vs Backend validation, communication timing, intermediate edit state, preview and confirmation protocol |
| Creation and persistent relation | Creation establishes Owner; no separate creation-context authority | Exact durable representation/validation and compound consistency require design, not a parallel creation system |

“Semantic Editing” is a provisional name. No automatic cascade deletion or mandatory
confirmation policy has been selected. Current editing contracts do not specify
continuous interactive semantic analysis before Apply.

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
