# Domain documentation integration and refactor boundary

This plan owns implementation coverage, existing-to-target mapping and migration
requirements for the [domain design](../../domain/records.md). It does not authorize
code, tests, dataset migrations or resumed UI implementation. The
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
| Existing contracts and architecture | Current runtime, interfaces, formats, execution, coordination, navigation and UI contracts |
| [Vault plan](vault.md) | Encryption/security direction and future Privacy/Ownership integration |
| This plan, decision register, status and roadmap | Coverage, compatibility/migration, open decisions, future work and sequence |

Conceptual prose and implementation marks live in different places. A domain
capability is not evidence that an interface or codec exists. Existing contracts
remain authoritative for runtime requirements; headers define actual signatures,
implementation/tests evidence behavior. Do not silently replace an approved
requirement with observed code. Historical reports retain their original context.

## Existing-to-target mapping and coverage

Classifications describe evolution, not implementation authorization.

| Target concept | Existing equivalent/evidence | Classification | Coverage / required evolution |
| --- | --- | --- | --- |
| Entry/Record identity | `core::Id`, typed models; `architecture/system.md` domain baseline | Preserve | UUIDv4 and independent files exist; no universal base required |
| Log | `Log`, `tests/core/log_test.cpp` | Preserve / Extend | Multiple editable same-date Logs preserved; Owner/structured content added later |
| Document | `Memo`, Markdown codec and Viewer | Migrate / Refine | Existing content, Tags, Directory and time contexts retained; names, schemas, wire/API/paths require compatibility planning |
| TODO | `Todo`, `TodoStatus`, `TodoPriority` | Extend | Empty titles, notes, priority and existing Pending/Completed retained; Tags, Owner, Scheduled and further lifecycle need work |
| Checkbox | Embedded `Subtask` | Refine | Already content/completed, no UUID/file/index/lifecycle; presentation/terminology migration separate |
| Event | No existing model/API/codec | Extend | Reuse identity, persistence and operations; new Type and temporal semantics |
| Habit | No existing model/API/codec | Extend | New Type, embedded Check-ins and cadence; weekly quota/basic visualization are MVP, not optional advanced work |
| Tags | `Tag`, Log/Memo ordered vectors and queries | Preserve / Extend | Shared value implemented; Todo/Event/Habit support missing, no global registry/rename/delete service |
| Metadata | Locator-free `core::*Metadata`, private `Located<>` | Preserve / Extend | Lightweight projection exists; do not classify all structured information as Core Metadata |
| Structured information | Opaque Markdown body; TOML codec only | Extend / Deferred | Namespace extraction, value/schema/query semantics and semantic parser missing |
| Technical time | Timestamp/contexts, UTC text and seconds+nanos Index | Preserve | Nonempty persisted zone required; no precision reduction or optional-zone change |
| Deadline/Scheduled/Occurrence | Todo `DueDate`, Log Date | Refine / Extend | DueDate maps to Deadline conceptually; Scheduled/Occurrence not implemented; no code/data rename here |
| Recurrence/quota | No rule/evaluation engine | Extend / Deferred | Shared infrastructure required; full formats, boundaries and TODO repeaters unresolved |
| Ownership/Composition | Directory membership and runtime ownership are different concepts | Extend | No persistent Owner/tree enforcement; matrix in domain owner; Habit row open |
| Relations/URI resolution | UUID Catalog lookup; no domain URI parser | Extend | Existing targeted loads useful; auxiliary paths never authoritative; parser/anchors/aliases need specification |
| Commands/Domain Actions | System-level Mutation requests | Extend / Refine | Reuse orchestration, not Navigation/ErrorAction names; embedded execution/consumption missing |
| Action History/propagation | No domain-history or propagation system | Extend / Deferred | Contextual facts differ from live representations; no replay or indiscriminate propagation |
| Directory | `Directory`, UUID folder metadata, Memo/Todo kinds | Preserve / Extend | Single-level physical model retained, no Log Directory; Event/Habit applicability open |
| Initial placement/inbox | Existing UUID-backed Directory mechanism | Extend / Deferred | Per-Type inbox working direction; no special inbox identity/policy exists; `_inbox` rejected |
| Files/Repository | `NormalRepository`, codecs, shared I/O | Preserve / Extend | Normal implemented; new formats/compatibility and compound behaviors require design |
| Catalog | Immer maps/sets/boxes, views, Coordinator | Preserve / Extend | Metadata queries/publication implemented; Owner, structured extraction, recurrence/Check-in queries absent |
| Browser | Three Explorers, metadata Browse, ListView | Preserve / Extend | No body loads for listings; Type dispatch extends, ownership does not replace physical scope |
| Agenda/Query/LLM | Metadata query API only; no Agenda or LLM interface | Extend / Deferred | Independent projections; structured efficient optional access, no generated Records |
| Privacy inheritance | Normal/Protected/Hidden enum; Normal-only persistence | Extend / Deferred | Vault absent; compatibility/visibility/representation matrix not final |
| Cancel | No business cancellation API | Extend | Distinct from deletion/Trash; persistence/addressability open |
| Delete/Trash/Restore | Planned in Recovery | Extend / Deferred | No implementation; target representation removal and temporary retention need compound rules |
| Archive | No implementation or finalized contract | Deferred | Separate lifecycle; similarity to Trash does not select shared module |
| Extract Subtree/cascade | No ownership or compound backend support | Extend / Deferred | Accepted extraction invariants; no arbitrary transfer authority; previous representation and removal details open |
| Recovery/Batch | Atomic I/O, Evidence, Marker, scheduling, Refresh | Preserve / Extend / Deferred | Foundations exist; durable Journal, recovery service, compound planning and Trash absent |
| Navigation/Viewer | Semantic forest, History, Exact/Resume, preservation, RecordPad | Preserve / Extend | Read-only Viewer/Drawer implemented; Editor, Save/Discard and close lifecycle unfinished |
| Semantic Editing | Future edit workflow and async typed IPC foundations | Extend / Deferred | Concept only; analysis/interaction protocol not selected |

The review's substantive conflicts are resolved or explicitly bounded: multiple
Logs/date and empty Todo titles are preserved; three Privacy levels and precise
time contexts replace the inaccurate handoff baseline; DueDate maps to Deadline;
Cancel does not mean Trash; Directory is not Ownership. Memo→Document is conceptual
migration, not a mechanical rename. Navigation Action, Domain Action, Mutation
Evidence and history mechanisms keep their separate meanings.

## Source-backed baseline

- `lib/include/folio/core/{types,log,memo,todo,directory,metadata}.hpp` define current
  models; no Owner/Event/Habit/structured block fields exist. The storage codec
  treats Markdown bodies as opaque. `tests/core/log_test.cpp` explicitly supports
  shared dates; `tests/core/todo_test.cpp` accepts empty title/notes.
- `server/src/storage/metadata_catalog.cpp` stores typed Immer maps/sets, boxed
  metadata, a locator registry and private candidate publication. `MetadataCatalogView`
  is immutable; `CatalogCoordinator::read_state()` captures synchronized readiness
  and root state. Indexed metadata excludes bodies, notes and subtasks.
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
library boundary. Extend existing execution/identity/persistence/Catalog/navigation
mechanisms rather than introducing parallel frameworks. Preserve Edit Locks,
accepted-work lifetime, Mutation outcome/evidence/confirmation distinctions, Push
invalidation, immutable views, explicit Refresh and safe finalization.

Unknown fields remain readable only where compatible and write-protected because
Snapshot rewriting cannot preserve them. Domain integration does not weaken this
safeguard, compatibility assessment, publication guarantees or version independence.

`tests/storage/metadata_catalog_test.cpp` requires explicit permission for each exact
Snapshot coverage-guard/indexed-or-excluded classification change. Model/schema
refactor authorization alone does not grant it. No tests or guards change here.
New Catalog capabilities need later review of minimum metadata versus extracted
structured information, query cost, privacy and rebuildability, not speculative
index fields in this plan.

Memo→Document, Todo→TODO/Checkbox terminology, Owner fields, universal Tags and new
Types require later API/wire/codec/layout/Index/legacy compatibility planning.
UUIDs and existing user data must survive. No schema numbers, conversion rules,
automatic migration, title generation or path reorganization are selected here.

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
first major implementation WP, with a separate design review/plan still required.
Its Ownership Foundation includes authoritative Owner/Root representation, acyclic
tree/Composition invariants and validation, persistence/Catalog support and existing
Record compatibility, including Root ownership where appropriate. No placeholder
Event/Habit Types or placeholder-only Owner field fulfill that gate.

The [roadmap](../roadmap.md#work-package-map) schedules deeper ownership operations
in DO and semantic content in SC; NR-Core/NR-Lifecycle/NA/NR-Draft deliver scoped
Normal safety and early use. Existing-Type Tags are DF work; universal support
extends as EH introduces new Types. Coverage entries above remain descriptions of
current gaps, not tasks all required in DF. Concrete representations, schema/API
changes, migration procedures, subtasks and verification belong to the later DF
plan. This document authorizes no implementation.
