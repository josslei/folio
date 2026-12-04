# Domain documentation integration and refactor boundary

This plan owns implementation coverage, existing-to-target mapping and migration
requirements for the [domain design](../../domain/records.md). It records the
corrective DF boundary without authorizing later Work Packages. The
[decision register](domain-decisions.md) owns unresolved choices and deferred topics;
[current status](../status.md) owns runtime capabilities and verification limits.

## Documentation ownership

| Canonical owner | Responsibility |
| --- | --- |
| [Records](../../domain/records.md) | Entry/Record categories, shared properties/Tags, five Type specifications, organization/View distinctions |
| [Ownership](../../domain/ownership.md) | Rooted tree, Composition matrix, extraction and ownership Privacy direction |
| [Content](../../domain/content.md) | Relations, Commands, Actions/history, structured namespaces, URI/annotation principles and Semantic Editing concept |
| [Temporal](../../domain/temporal.md) | Shared business time and recurrence, Type interpretations and Agenda inputs |
| [Lifecycle](../../domain/lifecycle.md) | Cancel/Delete/Trash/Archive distinctions and removal/compound boundary |
| [Command System](../../architecture/command-system.md) and existing contracts/architecture | Accepted target execution; separately labeled current interfaces/runtime, formats, navigation and UI |
| [Vault plan](vault.md) | Encryption/security direction and future Privacy/Ownership integration |
| This plan, decision register, status and roadmap | Coverage, compatibility/migration, open decisions, future work and sequence |

Conceptual prose and implementation marks live in different places. A domain
capability is not evidence that an interface or codec exists. Existing contracts
remain authoritative for runtime requirements; headers define actual signatures,
implementation/tests evidence behavior. Do not silently replace an approved
requirement with observed code. Completion records preserve scoped evidence;
intermediate reports follow the [retention policy](../../engineering/coding.md#development-report-retention).

## Existing-to-target mapping and coverage

Classifications describe evolution, not implementation authorization.

| Target concept | Existing equivalent/evidence | Classification | Coverage / required evolution |
| --- | --- | --- | --- |
| Entry/Record identity | `core::Id`, typed models; `architecture/system.md` domain baseline | Preserve | UUIDv4 and independent files exist; no universal base required |
| Log | `Log`, `tests/core/log_test.cpp` | Preserve / Extend | Multiple editable same-date Logs and common properties are implemented; structured content is later work |
| Document | `Document`, Markdown codec and Viewer; former `Memo` implementation | Corrective foundation present / Refine | DF performs the pre-v1.0 rename across model, API/wire, paths and presentation; content, Tags, Directory and time contexts remain. Future structured content belongs to SC/SE |
| TODO | `Todo`, `TodoStatus`, `TodoPriority` | Extend | DF retained empty titles, notes, priority and Pending/Completed; shared Tags and common properties are implemented. Scheduled and further lifecycle need work |
| Checkbox | `core::Checkbox`; former embedded `Subtask` | Corrective foundation present / Refine | DF performs the terminology/code migration; Checkboxes remain content/completed values with no UUID/file/index/lifecycle |
| Event | No existing model/API/codec | Extend | Reuse identity, persistence and operations; new Type and temporal semantics |
| Habit | No existing model/API/codec | Extend | New Type, embedded Check-ins and cadence; weekly quota/basic visualization are MVP, not optional advanced work |
| Tags | `Tag`, ordered Record vectors and queries | Preserve / Extend | Shared value and Log/Document/TODO support are implemented; Event/Habit support arrives with EH; no global registry/rename/delete service |
| Metadata | Locator-free `core::*Metadata`, private `Located<>` | Preserve / Extend | Lightweight projection exists; do not classify all structured information as Core Metadata |
| Structured information | Opaque Markdown body; TOML codec only | Extend / Deferred | DF establishes reusable Parser foundation; SC extends namespace extraction/value/schema/query semantics |
| Technical time | Timestamp/contexts, UTC text and seconds+nanos Index | Preserve | Nonempty persisted zone required; no precision reduction or optional-zone change |
| Deadline/Scheduled/Occurrence | Todo `DueDate`, Log Date | Refine / Extend | DueDate maps to Deadline conceptually; Scheduled/Occurrence not implemented; no code/data rename here |
| Recurrence/quota | No rule/evaluation engine | Extend / Deferred | Shared infrastructure required; full formats, boundaries and TODO repeaters unresolved |
| Ownership/Composition | Directory membership and runtime ownership are different concepts | Implemented foundation / Extend | DF implements Owner-content declarations, explicit Root, static shared Composition validation and direct Owner/Children projection; Habit row and complete ownership operations remain open |
| Common Record component / Semantic Parser | Composed `RecordProperties`; `folio::content::parse` with cmark adapter | Implemented foundation / Extend | DF implements reusable data/behavior and source/context-aware ownership recognition; SC/SE extend the Parser rather than replace it |
| Relations/URI resolution | UUID Catalog lookup; no domain URI parser | Extend | Existing targeted loads useful; auxiliary paths never authoritative; parser/anchors/aliases need specification |
| Commands/Domain Actions | Typed requests, lane planning and handler visitors | Extend / Reorganize | D21 Command IR/Processes/Reservations replace binary top-level taxonomy; retain narrower names, execution safety and shared semantics. Embedded execution/consumption remains later work |
| Action History/propagation | No domain-history or propagation system | Extend / Deferred | Contextual facts differ from live representations; no replay or indiscriminate propagation |
| Directory | `Directory`, UUID folder metadata, Document/TODO kinds | Preserve / Extend | Single-level physical model retained, no Log Directory; Event/Habit applicability open |
| Initial placement/inbox | Existing UUID-backed Directory mechanism | Extend / Deferred | Per-Type inbox working direction; no special inbox identity/policy exists; `_inbox` rejected |
| Files/Repository | `NormalRepository`, codecs, shared I/O | Preserve / Extend | Normal implemented; new formats/compatibility and compound behaviors require design |
| Catalog | Immer maps/sets/boxes, views, Coordinator | Preserve / Extend | Metadata queries/publication plus direct Ownership relations and traversal queries are implemented; structured extraction, recurrence/Check-in queries and a general Relation Graph are absent |
| Browser | Three Explorers, metadata Browse, ListView | Preserve / Extend | No body loads for listings; Type dispatch extends, ownership does not replace physical scope |
| Agenda/Query/LLM | Metadata query API only; no Agenda or LLM interface | Extend / Deferred | Independent projections; structured efficient optional access, no generated Records |
| Privacy inheritance | Normal/Protected/Hidden enum; Normal-only persistence | Extend / Deferred | Vault absent; compatibility/visibility/representation matrix not final |
| Cancel | No business cancellation API | Extend | Distinct from deletion/Trash; persistence/addressability open |
| Delete/Trash/Restore | Planned in Recovery | Extend / Deferred | No implementation; target representation removal and temporary retention need compound rules |
| Archive | No implementation or finalized contract | Deferred | Separate lifecycle; similarity to Trash does not select shared module |
| Extract Subtree/cascade | No ownership or compound backend support | Extend / Deferred | Accepted extraction invariants; no arbitrary transfer authority; previous representation and removal details open |
| Recovery/Batch | Basic persistence, Evidence, Marker, scheduling, Refresh | Preserve / Extend / Deferred | Shared Recovery persistence and standalone Journal foundations exist; business integration, recovery service, compound planning and Trash absent |
| Navigation/Viewer | Semantic forest, History, Exact/Resume, preservation, RecordPad | Preserve / Extend | Read-only Viewer/Drawer implemented; Editor, Save/Discard and close lifecycle unfinished |
| Semantic Editing | Future edit workflow and async typed IPC foundations | Extend / Deferred | Concept only; analysis/interaction protocol not selected |

The review's substantive conflicts are resolved or explicitly bounded: multiple
Logs/date and empty Todo titles are preserved; three Privacy levels and precise
time contexts replace the inaccurate handoff baseline; DueDate maps to Deadline;
Cancel does not mean Trash; Directory is not Ownership. The corrective DF
implementation performs the pre-release Memo→Document and Subtask→Checkbox migration. Navigation Action, Domain
Action, Mutation Evidence and history mechanisms keep their separate meanings.

## Source-backed baseline

- `lib/include/folio/core/{types,log,document,todo,directory,metadata,record_properties,composition,ownership}.hpp`
  define current models and shared validation. Log/Document/TODO compose
  `RecordProperties`; Event/Habit/structured block models do not exist. The storage
  codec treats Markdown bodies as text and the Semantic Parser recognizes the
  supported Ownership link subset without making the body structured Metadata.
  `tests/core/log_test.cpp` supports shared dates; `tests/core/todo_test.cpp`
  accepts empty title/notes.
- `server/src/storage/metadata_catalog.cpp` stores typed Immer maps/sets, boxed
  metadata, a locator registry, Ownership relations and private candidate
  publication. `MetadataCatalogView` is immutable; `CatalogCoordinator::read_state()`
  captures synchronized readiness and root state. Indexed metadata excludes bodies,
  notes and Checkbox content.
- Repository writes invoke matching Coordinator callbacks; Access/Mutation
  orchestrators remain peers. RequestCoordinator supplies bounded concurrent Access
  and sequential Mutation execution, not a durable multi-Record transaction engine.
- `server/src/storage/codec.cpp` requires timezone strings and preserves supported
  subsecond precision; current UTC parser rejects numeric-offset representations.
- Shared `folio::io::read_file` and atomic create/replace are byte-oriented;
  `<application.state>/index/normal.msgpack` is local-only State, not Cache.
- [RecordPad](../../contracts/record-pad.md) owns the implemented Viewer/Drawer,
  Exact/Resume behavior and Frontend time placeholders; original-context conversion
  remains TIME-02. Reading Markdown is not semantic interpretation or execution.

## Safety and compatibility gates

Preserve Frontend → typed IPC → Backend operations → private Storage and the shared
library boundary. Evolve existing execution under the [Command contract](../../architecture/command-system.md),
not a parallel framework. Preserve identity/persistence/Catalog/navigation. Separate
Edit Lock policy from revision validation and Reservations without a protection gap. Preserve
accepted-work lifetime, Mutation outcome/evidence/confirmation distinctions, Push
invalidation, immutable views, explicit Refresh and safe finalization.

Unknown fields remain readable only where compatible and write-protected because
Snapshot rewriting cannot preserve them. Domain integration does not weaken this
safeguard, compatibility assessment, publication guarantees or version independence.

`tests/storage/metadata_catalog_test.cpp` requires explicit permission for each exact
Snapshot coverage-guard/indexed-or-excluded classification change. DF received that
approval for common Record properties, TODO Tags and projected Root ownership;
later classification changes require the same review discipline.
New Catalog capabilities need later review of minimum metadata versus extracted
structured information, query cost, privacy and rebuildability, not speculative
index fields in this plan.

The corrective DF implementation performs its authorized Memo→Document and
Subtask→Checkbox terminology,
ownership representation and Tags transitions. Future API/wire/codec/layout/Index
changes and new Types require their own compatibility planning.
The [pre-v1.0 policy](../../contracts/storage.md#pre-v10-refactor-policy) supersedes
an existing-Dataset preservation requirement for this breaking DF: no Dataset
migration implementation is required and all schema versions remain 1. This does
not authorize arbitrary identity changes during normal operations or weaken future
real-data compatibility/migration obligations. No conversion algorithm, automatic
title generation or existing-Dataset conversion is implemented for DF. New Normal
Document and Directory paths use `documents/`, while schema versions remain 1.

## Sequencing boundary and retained UI work

Phase 4.4b TUI implementation remains paused as a standalone phase. The accepted
[Work Package roadmap](../roadmap.md) now owns sequencing and redistributed work.
This is not cancellation. Retain the Browser/Explorers, ListView,
ColumnLayout, Exact/Resume, session preservation, Push invalidation, read-only
RecordPad/Drawer and their design decisions and historical verification.

The [Application plan](application.md), [Mutation follow-ups](../../contracts/mutations.md#traceable-follow-up-work),
[IPC follow-ups](../../contracts/ipc.md#deferred-decisions), status and roadmap retain
all existing TODO identifiers, Editor/draft/Save/Discard, close lifecycle, History
controls, reconnection, time and compatibility gates. An expanded Record model does
not authorize redesigning navigation or resuming those tasks.

Documentation integration is accepted as the working design baseline. DF is the
completed first major implementation WP; the [DF plan](domain-foundation.md) records
its accepted scope/sequence and its [concrete Implementation Design](domain-foundation-design.md)
records the implemented choices and deferred boundaries.
Its Ownership Foundation uses Owner-content authority for non-root relationships
and explicit Root declarations, with acyclic tree/Composition validation and
persistence/Catalog support. Shared common Record data and behavior use composition;
Composition Schema is static shared Core infrastructure. DF establishes the reusable
Folio-specific Semantic Parser foundation for ownership declarations, preserving
source/context/diagnostics without executing Commands. No placeholder
Event/Habit Types or placeholder-only Owner field fulfill that gate.

The [roadmap](../roadmap.md#work-package-map) schedules deeper ownership operations
in DO and expanded semantic content in SC, reusing DF's Parser; NR-Core/NR-Lifecycle/NA/NR-Draft deliver scoped
Normal safety and early use. Existing-Type Tags are implemented DF work; universal
support extends as EH introduces new Types. Coverage entries above distinguish
corrective DF foundations from remaining gaps. Concrete representations, schema/API
changes, compatibility safeguards and verification are recorded in the DF design and
status. The implemented Command foundation includes structured immutable IR,
runtime Process interpretation,
hybrid Reservations, optional context and replacement lost-update validation; parallel
writers and expanded Ownership compounds remain deferred; [Record Save/Create Recovery](../../architecture/recovery/record-write.md) is implemented separately. This document
authorizes no later implementation.
