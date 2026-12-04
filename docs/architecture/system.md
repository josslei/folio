# System architecture

**Purpose:** human-oriented explanation of the implemented structure and its
rationale. For a compact working baseline, read [overview](overview.md); precise
requirements live in the linked [principle owners](principles.md).

```text
                         folio executable
                        (shared dispatcher)
                         /              \
               Frontend process       Backend process
                 app/                   server/
                   |                       |
                   +------ local IPC ------+
                   |                       |
                   +---- shared lib/ ------+

Runtime authority: Backend only
Persistent authority: Entry files, not Catalog or Index
```

Both roles link shared code; neither role links the other's implementation as an
API dependency. Shared deployment does not authorize direct Frontend Storage access.

The [domain specification](../domain/records.md) owns the evolving conceptual model.
The baseline below describes current implementation names and structures; see the
[coverage/migration mapping](../development/plans/domain-integration.md) before extending it.
Business Ownership is distinct from resource ownership in the runtime diagrams.

## Target Application architecture

The accepted [Command System](command-system.md) supersedes the binary top-level
Application Operation taxonomy and permanent single-writer requirement. DF implements
strongly typed structured IR, a generic coroutine interpreter for that IR, hybrid
planning and scoped Reservations over the existing components shown below. One writer
remains a temporary dispatch
restriction for production parallel writers; it is not a second execution framework.
See the [DF plan](../development/plans/domain-foundation.md) for the implemented
boundary and deliberately deferred capabilities.

## Reliability and Recovery System — conceptual design

The [Reliability Contract Model](recovery/reliability-contracts.md) defines responsibilities
and guarantees as part of Folio's API semantics. Its normative unit is an Obligation;
Assumption applicability is independent of RC organization. The
[Recovery System](recovery/README.md) uses the conceptual model
$\mathcal M=(\mathcal C,\mathcal S,\mathcal T,\mathcal E)$: Contracts, State,
Transitions and Evidence. It maintains applicable contracts under abnormal
conditions; structural validity alone does not establish successful recovery.

This system spans Backend, Frontends and interactions as a modeling boundary,
without prescribing one implementation. Backend guarantees do not depend on
optional Frontend recovery features. Runtime representations may disappear while
associated responsibilities remain relevant; current disconnect retention and
draining do not imply durable Command execution across Backend crashes.
NR-Core has a standalone Journal foundation; business Recovery and automatic dispatch remain unimplemented, with final delivery scope unresolved. The
[delivery plan](../development/plans/recovery.md) retains existing guarantees and
future obligations. Approved [Backend R1](recovery/backend.md) selects independent
infrastructure composed by business modules; the [Journal](recovery/journal.md)
uses append-only Ticket History and explicit closure. The
[foundation implementation](recovery/journal-implementation.md) selects native
persistence, POSIX lifecycle provisioning and Command instructions; orchestration/business integration remain open. No transaction framework is implied.

## Domain baseline — Implemented

```text
Entry
├── Record
│   ├── Log
│   ├── Document
│   └── Todo
└── Directory
```

These categories imply no C++ inheritance. All four independent classes are first-class Entries. The three Record classes compose `RecordProperties` for common values and behavior while retaining Type-specific models. Directory's distinct fields and layout justify specialized operations, but never a lower conceptual status. `RecordType` names only Log/Document/Todo; `DirectoryKind` is Document/Todo. Within a Normal Catalog all four share one UUID namespace. Normal/Vault are storage/privacy domains, not new identities; future transfers must preserve identity. Cross-domain enforcement is not implemented.

[Public headers](../../lib/include/folio/core) define:

| Model/value | Existing contract |
| --- | --- |
| Id | UUIDv4 generation with libsodium randomness and stduuid parsing; canonical strings; identity is independent of path |
| Snapshot / restore | Typed complete state; restore preserves UUID and creation data without generating another identity |
| TimestampContext | Absolute system-clock timestamp, original timezone string, optional UTF-8 location |
| DateContext | Calendar date, timezone string, optional location; distinct from an instant |
| Common Record properties | UUID, title, created/modified contexts, Tags, Privacy and explicit Root ownership; composed into each Record through `RecordProperties` |
| Log | Common properties, Markdown content and Log date; defaults Protected |
| Document | Common properties, Markdown content and optional directory_id; defaults Normal |
| Todo | Common properties, notes, status, priority, optional DueDate/directory_id and ordered embedded Checkboxes; defaults Normal |
| Directory | UUID, Document/Todo kind, UTF-8 name; no body, privacy field, timestamps, parent_id, or owned member list |
| DueDate | DateContext or TimestampContext; optional on Todo |
| Checkbox | Todo-owned content and completion flag; not independently persisted or indexed |

Todo status is Pending/Completed and priority None/Low/Medium/High. Privacy is Normal/Protected/Hidden and has no ordinary post-creation setter. These values alone provide no encryption. NormalRepository accepts only Normal privacy; the default Protected Log therefore needs an explicit Normal choice for current plaintext persistence. `root_owned = true` is the explicit local Root declaration. The Semantic Parser extracts ownership declarations without executing creation intent.

Core validation is deliberately limited: restore validates enum values and applicable calendar dates; Directory validates kind, Todo validates due dates/status/priority and Checkbox indices, and Log validates Log dates. Core does not verify filesystem membership, timezone databases, or persistence consistency. Empty Todo title/notes are allowed; localized placeholders belong to Frontends. Catalog reconstruction applies shared Composition and whole-tree Ownership validation to collected declarations. See [domain implementations](../../lib/src/core) and [ownership validation](../../lib/include/folio/core/ownership.hpp).

Logs have no user Directory. Documents/Todos support one level, optional membership on the Record, and no nested Directories. The Catalog derives reverse membership; Directory never duplicates it. Catalog ownership indexes expose direct Owner/Children relations and compute ancestors/descendants by traversal without materializing a separate child authority.

## Current component and build boundary — Implemented

[Root CMake](../../CMakeLists.txt) builds three static libraries: `folio_shared`
(`lib/`), `folio_frontend` (`app/`) and `folio_backend` (`server/`). Both roles
depend on shared code; neither role depends on the other. The single `folio`
executable is their shared dispatcher. Only lib/include propagates shared headers; app/include and server/include remain
role-private, with explicit dispatcher access; only internal tests receive private source paths.
FTXUI belongs to the Frontend and CLI11 to the dispatcher. Dependencies remain
exactly pinned where FetchContent is used; no database or JSON serialization is
introduced. cmark is fetched privately for Markdown recognition behind the shared
Semantic Parser adapter.

Private process code uses `folio::application::internal`. Domain/Storage namespaces are `folio::core`, `folio::core::storage`, `folio::core::storage::codec`, and Storage `internal` atomic helpers. The shared core::Result<T, E> is a variant; subsystem signatures select their own error contracts.

| Component | Responsibility / evidence |
| --- | --- |
| [NormalRepository](../../server/include/storage/normal_repository.hpp) | Authoritative Normal Entry operations; targeted identity verification, explicit UUID discovery, scoped/full scan and direct-entry counts |
| [MetadataCatalog](../../server/include/storage/metadata_catalog.hpp) | Four typed maps, derived UUID membership and Ownership relation sets, non-recursive listing and Record metadata search; no filesystem I/O |
| [CatalogCoordinator](../../server/include/storage/catalog_coordinator.hpp) | Borrows owner-supplied Catalog; startup, full Refresh, Index shutdown persistence, stored synchronization callbacks, immutable views and consistency status |
| [CatalogMaintenance](../../server/include/storage/catalog_maintenance.hpp) | Check/Refresh handling, Index/Marker I/O, candidate reconstruction and ownership validation orchestration; managed publication through Coordinator |
| [IndexCodec](../../server/include/storage/index_codec.hpp) | Pure deterministic MessagePack encode/decode; temporary validated Catalog, no file I/O |
| [I/O](../../lib/include/folio/io/handle.hpp) | Cross-platform handles, bytes, namespace, synchronization and locking capabilities |
| [Shared Persistence](recovery/persistence.md) | Atomic publication/replacement, staging policy, safe persistence barriers and durable lifecycle protocols, independent of Journal |
| [Storage common types](../../server/include/storage/common.hpp) | Storage-specific errors, mixed Repository results, and effective-path validation |

Revision values are computed from exact authoritative bytes by the shared
Revision module; they are Application/Repository evidence rather than Core Snapshot
fields or Catalog metadata. The reusable Semantic Parser in `lib/content/` recognizes
Folio ownership links while remaining independent of Catalog, Repository and runtime
execution. There is no separate BinaryIO, IndexStore or IndexBuilder. Frontend launching
lives under `app/src/`; Backend ownership/lifecycle under
`server/src/runtime/`. The [dispatcher](../../app/src/main.cpp) selects the role;
only the Backend initializes Catalog lifecycle and finalizes its Index/Marker.
The historical `binary_io_test.cpp` filename does not denote a production module.

## Backend responsibility overview

**Implemented.** This tree groups responsibilities, not runtime order,
ownership or strict dependency layers. Parentheses identify classes/structs;
brackets identify logical modules. Checked Command execution invokes typed access/write instruction implementations
and the Backend-owned EditLocks registry.

```text
[Backend]
|
+-- [Lifecycle and exclusive ownership]
|   +-- Backend entry: run_backend() -- free function
|   +-- Lifecycle transition enforcement (BackendStateMachine)
|   +-- [Lifecycle state actions]
|   |     Bootstrap / Serve / Stopping / Report / Finish
|   +-- Resource ownership and lifecycle data (BackendContext)
|   +-- Exclusive Repo and IPC listener ownership (RepositoryOwnership)
|
+-- [IPC]
|   +-- Connections, admission and response delivery (IpcServer)
|   +-- Connection identity and lifetime (ConnectionSession)
|
+-- [Execution]
|   +-- Typed Commands and bounded Process continuations (command/process)
|   +-- Admission, resource grants, fairness and completion (RequestCoordinator)
|   +-- Shared bounded Access workers and one temporary Mutation writer (ExecutionPool)
|
+-- [Operation handling]
|   +-- [Operation handling]
|   |     Decoded requests adapt to typed Commands; no generic registry
|   |     Authored Processes compose business sequencing (record_processes)
|   +-- Typed Access, Write, Move and Catalog instruction implementations
|   |     Native validation, application adaptation and Snapshot construction
|   +-- Editing authorization (EditLocks)
|         Backend-owned weak Session registry and availability notifications
|
+-- [Storage]
    +-- Authoritative Normal Entry persistence (NormalRepository)
    +-- Metadata projection and queries (MetadataCatalog)
    +-- Catalog/session consistency coordination (CatalogCoordinator)
    +-- [Persistence support]
          Entry codecs / Index codec / locators / path validation
```

Typed Access and Mutation instruction implementations use Storage directly.
EditLocks owns editing state separately from scoped Process Reservations. One
Process can combine read-only discovery and authoritative modification.

BackendContext owns the resource instances; BackendStateMachine enforces
lifecycle transitions. BackendContext owns IpcServer and RequestCoordinator as peers. Operation handlers
borrow Catalog, Repository and Coordinator through C++ references. Coordinator
borrows Catalog. Repository retains persistence sequencing and reports results
through matching Coordinator callbacks; Coordinator synchronizes Catalog.
ConnectionSession is Backend-private and is retained by workers/accepted work,
while Edit Locks reference it weakly. No additional controller or lifecycle
framework is implied.

### Backend module responsibilities

Application request categories and execution resources are different dimensions.
Access versus Mutation describes behavior, not a required worker hierarchy.
Edit Lock acquisition/release is Editing Policy control. Worker allocation and
conflict scheduling are execution policy; they do not define new domain operation types.

| Directory under `server/include/` and `server/src/` | Responsibility and placement rule |
| --- | --- |
| `runtime/` | Backend lifecycle, resource assembly and lifetime, Repo ownership and safe finalization; not a container for all threaded code |
| `ipc/` | Connections, protocol handling, admission acknowledgments and response delivery |
| `execution/` | Typed Command IR and Builder, generic Process interpreter, trusted Instruction Contracts, resource requirements, RequestCoordinator, scheduling eligibility, execution capacity and worker/completion coordination |
| `operations/` | Composite Commands, typed trusted access/write/move/maintenance adapters, business Recovery protection and EditLocks authorization |
| `storage/` | Authoritative persistence, Catalog projections, Coordinator consistency and native CatalogMaintenance algorithms |

Put an operation helper under `operations/` when it implements Application
semantics by coordinating lower-level components. Delete or Trash orchestration could fit
there once separately authorized. One operation does not
require one class/file. Worker pools, queue accounting, codecs, filesystem
primitives and Core models have other owners. Repository still owns persistence
sequencing and invokes Coordinator callbacks; operation orchestration must not
duplicate that synchronization path.

```text
runtime/       Assembles components; owns startup, draining and finalization
    |
    +-- ipc/ --> execution/ --> operations/ --> storage/
                 When/where     What rules       Persistence and
                 work runs      work follows     Catalog mechanisms
```

The arrows summarize responsibilities, not mandatory class dependencies. IpcServer
borrows RequestCoordinator; BackendContext owns both runtime services.
The [combined Steps 5–6 plan](../development/plans/catalog-concurrency.md#execution-modules-and-combined-steps-56)
separates short coordination from costly execution. Concurrent worker groups are implemented; business categories and execution
resources remain separate dimensions.

### Directory Recovery under the consolidated Backend

[Directory Create/Rename](recovery/directory.md) extends existing business Recovery
without changing D35 boundaries. Create uses shared exact-byte envelope association
and a Directory-specific Repository continuation that publishes a complete owned
folder. The RecoverySystem dispatches its stable association before normal Catalog
construction and through existing bounded runtime attempts. Rename keeps logical
name-only atomic replacement and strict Revision enforcement; no unselected durable
Rename completion obligation is inferred. Journal/Persistence remain business-opaque.

## Ownership and boundaries

```text
CLI Frontend / TUI Frontend (many)
            ↕ public requests, responses, events over local IPC
Backend (one active owner for this user's configuration)
    ├── MetadataCatalog
    ├── CatalogCoordinator (borrows that Catalog)
    ├── NormalRepository / future VaultRepository
    ├── Process scheduler / scoped Reservations / concurrent Access / one temporary writer
    └── connection-owned Entry Edit Lock registry
```

Backend owns operations, lifecycle, metadata, event publication and applicable
Backend Recovery guarantees, with later Trash/Vault/Git integration. Frontends own
navigation, tabs, focus and editing buffers, and may provide their own recovery
capabilities. The Recovery System's conceptual boundary includes both roles and
interactions; it is not wholly Backend-owned. Frontends do not own the authoritative
Catalog or invoke private Storage APIs.

Formal Application APIs begin here; private Storage classes/errors/callbacks/handles must not simply become public. Public DTOs, request/error semantics, protocol versioning, and compatibility require explicit design. Domain APIs remain independent of presentation. Do not introduce an unnecessary Repository hierarchy or expose private Catalog types.

## Runtime-role module structure — Implemented

```text
app/                         Frontend-only code
  include/frontend/          Reusable Frontend facilities
    connection/              Backend launch/connect, session and typed request APIs
    access/                  Record identity and Load helpers
    time/                    Shared Frontend date/time and timezone functionality
  include/tui/               TUI-specific logic, presentation and interaction
  src/                       Frontend implementations
  src/main.cpp               Shared dispatcher (explicit ownership exception)
server/                      Backend-only code
  include/                   Role-private headers; matching responsibility dirs
  src/                       Backend entry point and implementations
  src/runtime/               Lifecycle, state machine and ownership implementations
  src/ipc/                   Backend connection management
  src/execution/             Request scheduling and execution coordination
  src/operations/            Composite Commands and typed business instruction implementations
  src/storage/               Storage implementations (headers in include/storage)
lib/                         Shared code; no dependency on either runtime role
  include/folio/             Core, Config, Logging, I/O and shared contracts
  src/                       Implementations and private helpers/test seams
```

`folio -> {folio_frontend, folio_backend} -> folio_shared`. There is still one
executable and separate Frontend/Backend processes at runtime. Presentation never
calls Storage directly. Frontend reuse across TUI, CLI or GUI does not make a
component shared between runtime roles: connection/launch code stays in app/.

Each module owns its headers. include/ separates declarations from sources; it does not itself promise an exposed API. The folio/ include prefix is reserved for lib/include/folio; app/include and server/include have no folio/ wrapper. Only lib/include is shared between roles; app/include and server/include are private to their owners, with explicit dispatcher/test access. Shared codec/transport headers under
`lib/include/folio/ipc/` are implementation-facing cross-module
interfaces, not a second business API. I/O filesystem/path interfaces are shared
through `lib/include/folio/io/`. Shared Persistence interfaces live under
`lib/include/folio/persistence/`; atomic-write internals and protocol test hooks are
private to `lib/src/persistence/`. [D34](decisions.md#d34--neutral-persistence-and-backend-recovery-execution) supersedes D32 ownership and
separates logical ownership from placement in the same shared target.
Wire value types no longer require a Backend handler header. Process error values
are shared; Frontend launching and Backend execution have separate headers.
No production target receives another module's private source path. Internal
tests explicitly receive the private paths they exercise. CMake visibility is a
build boundary, not language-level access control.

The earlier Phase 4.1a.5 physical layout is superseded. This role-based refactor
preserves the runtime responsibilities described in the [IPC contract](../contracts/ipc.md).

## Catalog-centric flow

```text
Composite Command → trusted typed Instruction: preconditions + authoritative Snapshot
  → NormalRepository: authoritative persistence
    → matching CatalogCoordinator callback
      → MetadataCatalog: metadata + locator + reverse membership

Typed Access Instructions → captured Catalog view / reserved authoritative reads
Lifecycle owner → CatalogCoordinator → CatalogMaintenance → Index save and eligible Marker cleanup
```

Coordinator sequences publication and readiness; CatalogMaintenance performs codec and filesystem I/O.
The [Storage contract](../contracts/storage.md#catalog-centric-flows--implemented-internal-capabilities)
defines callback ordering, consistency state and persistence guarantees.

## Runtime and future boundaries

See the [lifecycle call flow](../contracts/backend-lifecycle.md#backend-lifecycle-call-flow--implemented)
for thread creation, connection workers, executor draining, reporting and finalization.
The [IPC contract](../contracts/ipc.md#scheduling-and-lifecycle) defines admission and
execution; the [mutation contract](../contracts/mutations.md) defines field ownership,
Edit Locks and evidence. [Current status](../development/status.md) distinguishes
implemented capabilities from the [roadmap](../development/roadmap.md).

## Paired IPC session — implemented

```text
Frontend session                         Backend session
  Request Worker                           Request I/O worker
          |                                       |
          +----------- Request connection --------+
          |                                       +--> RequestCoordinator
          |                                              | Access pool
          |                                              | Sequential Mutation worker
  Push receiver                            Push I/O worker
          +------------- Push / ACK -------------+
          |                                       ^
  Retained invalidations                    Bounded recipient queue
          |                                       ^
  UI event loop / Browser                   Catalog / Edit Lock / lifecycle changes
```

Both connections share one lifetime and editing identity. Push I/O and receipt ACKs
remain independent of Request transfers and UI processing. Request-time events are
retained until result delivery; the UI event loop applies the result before retained
invalidations. Browser query invalidation and read-only Viewer reloads are integrated; Editor reactions
and reconnection remain deferred. Report attempts sanitized fatal availability delivery with a bounded
window; Finish terminates sessions before Catalog finalization. The
[IPC contract](../contracts/ipc.md#push-notifications-and-session-ownership) owns
pairing, payload, bounds, ordering and failure details.

### Runtime ownership and handoff

```text
BackendContext (lifecycle resource owner)
  |-- FatalErrorReporter                 retained causes + lifecycle wake signal
  |-- RequestCoordinator                 coordination thread + execution pools
  |     |-- PrepareOperation callback --> typed instruction implementations / Catalog maintenance
  |     `-- fatal-report callback ------> FatalErrorReporter
  `-- IpcServer                          Request / Push connection workers
        |-- borrowed RequestCoordinator -> admit_operation() / ticket result
        `-- borrowed FatalErrorReporter -> fatal report / wait wakeup
```

Serve constructs RequestCoordinator before IpcServer; the coordinator starts its
own threads. IpcServer has no business Handler or Preparer dependency. It supplies
response encoding while the coordinator owns operation preparation/dispatch.
Stopping/Report close IPC admission, drain the coordinator, then wait for final
response delivery. Report resolves Push delivery before Finish closes IPC workers.
The coordinator is drained even if IPC initialization fails; Storage finalization
follows execution termination. Destruction order keeps borrowed services alive.

## Frontend and TUI organization

**Implemented baseline and approved extension boundaries:** reusable Frontend
facilities are those a completely different GUI would actually reuse, principally
Backend communication, Application exchanges, Push receipt, transport handling,
and shared time/timezone functionality.
Frontend is not only a collection of shared helpers: it owns interface-independent
execution and communication lifecycle. BackendConnectionHandle/ConnectionSession
already centralize asynchronous request execution and completion delivery. A UI
calling that API does not need another job manager or forwarding controller;
result applicability and presentation state remain with the UI owner.
They remain in `app/`, never shared runtime `lib/`. TUI navigation, history,
module selection, cached display state, logical cursor/focus, keyboard commands,
sorting presentation and responsive layout belong under `app/tui/` (in practice,
matching `app/include/tui/` and `app/src/tui/`), even without FTXUI calls.

| Category | Responsibility |
| --- | --- |
| `logic/` | Facilities shared across TUI contexts: Navigation and session-level State Preservation |
| `shell/` | TUI session composition and integration: active page, persistent Bottom Bar, global Quit, construction services and clipboard output; no Record-specific rules |
| `pages/` | Major navigation contexts and their supporting behavior, state and controls, including Browser queries, Explorer models and Record view policy; Settings is a future Browser Section |
| `layouts/` | Independently reusable placement or materialization mechanisms for supplied content; no domain meaning, interaction policy or navigation ownership |
| `components/` | Reusable UI units with presentation/interaction responsibilities and their supporting types; components may use layouts internally |

```text
TuiShell
  Reserved global Navigation row (controls deferred)
  Active Page: BrowserPage
    Browser-specific TopBar
    Active Explorer (ordinary FTXUI content container)
    LoadingStatus (reusable TUI component)
  BottomBar (Page-supplied ColumnLayout columns + global Quit)
  Bottom margin
  Dialog Overlay (future; no placeholder implementation)
```

Shell hosts the shared Status Bar but does not own the state it displays.
`Page` in `tui/pages/page.hpp` is a small presentation contract independent of
Navigation and State Preservation. Every hosted Page implements `status_columns()`;
Shell asks the active Page through that contract after rendering its content,
without selecting status behavior by concrete Page type. Browser supplies its
feedback column; RecordPad supplies informational type/context and notices.
The Status Bar currently has no keyboard focus targets; RecordPad's Info control
lives in its Page header beside VIEW. BottomBar uses ColumnLayout
for width allocation, alignment and clipping, and appends global Quit.
Connection-wide notices are supplied separately by the session composition code
and augment Page columns rather than replacing them. No callback through Shell
is required to obtain Page feedback. RecordPad has no separate footer.
Shell reserves a first navigation row; Page content follows immediately below it.
Future Back/Forward/Contextual Back controls belong there across all Pages; Page
headers retain their domain type/mode information. Column display priority remains
deferred.

Code organization does not define thread organization. TUI logic and Page
controllers run on the TUI Event Loop thread; separating a controller introduces
no worker, event loop, service or queue. Pages use shared TUI facilities and
reusable Frontend APIs for Backend Application requests. Components need not pass
through every layer. Nonvisual behavior and session lifetime do not make
Page-specific code a shared facility.
The communication runtime remains independent of FTXUI and UI state.

`app/include/frontend/` contains capabilities usable by TUI, CLI and a future GUI.
Every header is grouped by responsibility, with matching source directories in
`app/src/frontend/`:

| File | Responsibility | State boundary |
| --- | --- | --- |
| `connection/backend_launcher.hpp` | Start the Backend process | Launch success does not imply connection or readiness |
| `connection/connection_session.hpp` | Establish the session; own Request and Push workers, streams, receipt/ACK and completion handoff | Communication lifecycle and work only; no view policy |
| `connection/backend_connection_handle.hpp` | Typed asynchronous Application requests and result delivery | Owns its session; no selected Page, Record or displayed snapshot |
| `access/record_ref.hpp` | Type-and-ID identity for Record operations | No physical locator, navigation path or UI pointer |
| `access/record_loader.hpp` | Dispatch identity-based Record Loads and return owning snapshots with warnings/errors | No cache, selection, retry queue or invalidation policy |
| `time/date_time.hpp` | Calendar-date text and explicitly OS-local time conversion | Returns conversion failure without choosing UI placeholders; timezone selection remains deferred |

`connection/` groups Backend launch, connection establishment and session/request
execution. Its launcher remains a distinct interface: process creation does not
establish readiness, and connection setup accepts an injected launcher. Reusable
operation helpers belong under `access/`. Shared time/date conversion belongs
under `time/`, along with future timezone functionality. UI callers choose which
values/forms to display and how to present conversion failures. All reusable
Frontend headers use these responsibility groups. OS process mechanisms remain
role-private in `app/include/process.hpp`; shared Application contracts and IPC
primitives remain in `lib/`.

RecordPadPage is one logical unit across View/Edit modes, with one Navigation
registration and one session preservation Slot. It owns source selection, the
last Load result, applicability generations and a latest pending intention. It
calls the existing Frontend Load API; BackendConnectionHandle/ConnectionSession
already own request execution and delivery. There is no separate load controller,
job manager or additional request queue. Page destruction transfers its source
result and reading offsets into its Slot; reconstruction consumes that payload
and revalidates restored content after activation. Weak callbacks do not update a
destroyed Page; request execution itself is not transferred or cancelled.

The Page composes RecordPadView and the shared RecordPadContent, both under
`pages/record_pad/`. RecordPadContent accepts mode-specific content and metadata
bodies and owns the header, Drawer composition, local focus and alerts. It has no
independent Navigation identity or preservation Slot. Future Edit can use the same UI while
providing different bodies; View is not its base class, and no empty Edit layer
is implemented. RecordPadView selects the separate LogContent, DocumentContent and
TodoContent bodies under `pages/record_pad/content/`. These own type-specific layout composition
without additional Navigation identities or Slots. Log emphasizes its calendar
date, Document its document title, and Todo its task fields and completion summary.
RecordMetadata composes type-specific read-only fields, wrapping values/tags and
independent scrolling inside the shared Drawer. The Page supplies its scroll state
and asynchronously resolves Directory names through the Frontend connection.
The Drawer overlays the complete Page, including its header. Only the reserved
first Shell row and the last two Shell rows (Status Bar and future command line,
currently a bottom margin) remain uncovered. The underlying Page layout does not
reflow. Original-context timestamp display awaits shared Frontend timezone support;
see TIME-02 in the Frontend plan.
RecordPadContent supplies common type/mode chrome and the Info control rendered
in its Page header. It owns `VirtualSubtree<RecordPadContent::Position>` for
Record content addresses and the Metadata child; the Page delegates virtual
resolution while retaining the sole factory and preservation identity.
Title/body coordinates belong to a virtual Text child beneath the stable Content
anchor, alongside the Metadata child. They are not independent UI units.
Content Resume supplies that Text child from the selected Record's live or restored
state. Drawer close uses Up + Resume; exact History entry still applies its saved
child address. Shared `RecordText` interaction keeps one local title/body cursor surface
across the three layouts. Ordinary cursor/focus movement does not run Navigation;
explicit entry addresses apply once when matching content is available. The
[RecordPad contract](../contracts/record-pad.md#local-cursor-and-explicit-content-addresses)
defines entry, preservation and exact History behavior.

`BrowserQueryController` owns derived query/cache identity, cached results, relevance
generations and deferred reload intentions. It lives under `tui/pages/browser/`.
Navigation Manager owns the active Section. Shared Navigation and State
Preservation live under `tui/logic/`; Browser and Record-specific behavior,
including future Editor/Draft state, stays with its Page. Each has one owner
rather than copies synchronized with the communication runtime. Push
relevance and reload decisions are TUI behavior, not transport responsibilities.
Finish outstanding requests while controller completion targets remain alive.

Apply the [module-boundary conventions](../engineering/coding.md#responsibility-and-module-boundaries)
when extending these categories. The following examples describe the current
ownership split. LoadingStatus remains a visual timing/presentation component.

`ListView::State` is part of ListView's public API and is declared in its component
header. Consumers own and preserve the payload; it has no separate state module.
ExplorerModel uses that value type without owning or constructing a ListView.
`shell/ui_services.hpp` is the shared construction contract between Shell and UI
factories. It is independent because those parties exchange the contract without
requiring a live Shell object. It introduces no controller or service registry.
`TuiShell::copy_selection()` owns automatic selection-copy output; OSC52 encoding
is private implementation, not a separate clipboard or terminal module.

Browser is one **Page Type** with Logs/Documents/TODOs module contexts. A **Page
Instance** is a concrete page and its state, while a **context** identifies the
module or Record. Record viewing/editing are modes of one RecordPad Page Type.
These distinctions do not impose inheritance or identical layouts on variants.
The Browser header switches modules; the future Record header provides Back,
Title and Metadata Drawer control. They need no universal Top Bar abstraction.

Layouts and components have different responsibilities. Components provide coherent
UI behavior: ListView, TextView, Alert and Drawer. Their supporting state belongs
in their API, and private geometry stays in their implementation. A layout only
arranges or materializes supplied content. `VirtualRows` materializes visible
rows; `ColumnLayout` allocates widths, alignment, spacing and clipping for supplied
FTXUI elements. Neither owns list interaction. ListView supplies text elements
for its headers and visible rows; ColumnLayout has no ListView or Record dependency.

`Drawer` owns panel presentation, local focus, close requests and responsive overlay
geometry. The caller supplies content and sizing, decides visibility and interprets
closure. RecordPadPage supplies metadata and translates close requests into semantic
Structural Up; Drawer has no Navigation identity. Its geometry remains private.
Further layout extraction follows the linked module-boundary conventions.

### Navigation — Phase 1 concrete Browser integration

The Phase 1 foundation has been extended with Explorer virtual positions, generic
ListView, action-declared Exact/Resume and Forward retention, and session-owned
preservation Slots. The [browsing contract](../contracts/browsing.md) owns the
current guarantees and deferred boundaries.

```text
BrowserPage (unique tree root; non-visitable structural Page)
  LogsExplorer / DocumentsExplorer / TodosExplorer (Section Roots on TopBar)
    typed positions, resolved by the same Explorer

RecordPadPage (another unique tree root)
  Record Content
    Metadata Drawer
```

Navigation is a forest of Page-rooted semantic trees. Shell is the stable host
and owns Navigation Manager; it is not their semantic parent. The first Location
segment uniquely identifies a Page root, regardless of UI-instance lifetime.
BrowserPage composes TopBar and an ordinary FTXUI content container beside one
another. TopBar retains lazy Explorer instances without implementing INavigable;
BrowserPage declares, resolves and hosts these direct semantic children. Exact
Explorer Root activation focuses its TopBar section, while descendant activation
focuses its content. TopBar remains a separate state-preservable UI unit using a
stable BrowserPage-supplied identity. BrowserPage mounts the selected Explorer.
Each Explorer composes a non-Navigable ListView and owns domain behavior. No
additional browsing UI layer is introduced. Record viewing/editing remain modes
of one RecordPad Page Type; the [read-only Viewer](../contracts/record-pad.md)
is implemented and editing remains deferred.

Browser-specific declarations and behavior stay under `pages/browser/`.
Each Explorer owns a nonvisual `ExplorerModel` under `pages/browser/explorers/`
for its live browsing payload, position interpretation and reconciliation.
`BrowsePosition` lives under `pages/browser/`, where it is used by TopBar and
Explorers; concrete UI registration adapters remain on Explorer. Shared date/time conversion lives under `frontend/time/`; UI-specific display
choices remain in the consuming Page or Explorer.

Manager owns Current Location, independent Location-valued History entries and
the History cursor. Owner declarations issue Target values; Anchor equality
compares semantic identity, never factory identity or instance addresses. Targets
carry operation/entry/Forward policies. Description supplies static metadata;
Context borrows a path and owner depth for one call. Dynamic declarations and
VirtualSubtree use the same INavigable contract, without a global node registry.

Read-only resolution returns retained existing objects. Static logical-unit
declarations provide construction functions; Manager supplies session services
when invoking them. UI instances do not bind child factories at runtime.
Resume consults the destination's live/restored state before commit. host mounts
prepared instances without initiating navigation; Manager commits before notifying
Browser logic. Weak Page/controller callbacks abandon delivery after destruction.
Transition-local strong references protect objects while hosts change ownership.

Shell-owned StatePreservation supplies stable typed Slots for logical page units. A live unit owns its
payload; destruction preserves by move and reconstruction restores by consumption.
Manager no longer stores general-purpose cursor snapshots or remembered Explorer
Locations. Last Visited Location is an Explorer preference; Current Location
remains authoritative in Manager. See the contract for exact History restoration,
Directory entry versus opened scope, invalid-destination reconciliation and
exception behavior.

**TODO(Navigation), NAV-ANCHOR:** Reconsider/replace Browser/Logs Root as
History Start when Main Page is designed. It is a separate immutable fallback,
not a protected first mutable History entry.

**TODO(Navigation), NAV-PREFIX:** Keep vector-based Locations now; evaluate shared
prefix storage only if path depth/copying becomes a measured cost. History deque
copying is not required and is not performed.

Responsive layout is a presentation concern. The Shell observes available terminal
dimensions and owns the global minimum-size fallback; it does not define Page
columns or their priorities. Each Page specifies its content, mandatory elements,
minimum widths and visibility priorities. A Layout may provide reusable measuring,
allocation, hiding and truncation mechanisms without knowing the Page's domain.
Visual order and retention priority are independent. Implement these mechanisms
incrementally as Pages need them, rather than introducing a breakpoint framework.

The initial Shell minimum is 80 columns by 24 rows. Below that size in either
dimension a temporary message is centered within the Page Host. The Shell and its
Bottom Bar remain visible, including Quit guidance. This is a presentation fallback,
not a navigable Page; the existing Page,
cursor and asynchronous operations remain alive. Resizing does not navigate or
change application data. Individual Pages still need their own responsive policies.

The Shell provides a one-character horizontal inset for Page content and Bottom
Bar text, plus a blank row at the top and bottom. The Bottom Bar highlight spans
the terminal width. Pages may add spacing for their own layouts.

See the [Application plan](../development/plans/application.md#tui-ownership--implemented)
for current files, feedback ownership and remaining increments. “Bottom Bar” is
the region's project term; status feedback is one function, and command input is
only a deferred possibility.

TUI visual elements use `ftxui::ComponentBase` with `OnRender()` and child
Component composition by default, including noninteractive displays. Exceptions
need a concrete reason. Nonvisual request and timing helpers do not require
component inheritance merely because they live under `tui/`.

### Catalog coordination and maintenance boundary

There is one Backend-private `CatalogMaintenance` module. It owns Check/Refresh
handling, scope resolution and reconciliation, full candidate construction, Index
reading/writing and durable Session Marker I/O. Startup preparation inspects the
previous Marker and chooses Index loading or authoritative reconstruction, returning
an isolated candidate and initialization diagnostics. Its per-scope Check history and
Refresh observer belong to that same instance.

`CatalogCoordinator` owns that maintenance instance and coordinates complex
`initialize()` sequences maintenance preparation, session establishment and safe
publication. It also coordinates full Refresh and finalization, synchronizes active publication
and readiness, and supplies Repository mutation-result callbacks. It performs no
filesystem or codec work. Independent/reserved Check and scoped Refresh operations
use the maintenance instance directly, passing Coordinator explicitly when they
need a coherent Catalog view or managed publication. Maintenance retains no
Coordinator reference; the headers use a forward declaration rather than a second
adapter/module or a callback framework.

Coordinator is not a mandatory gateway or forwarding API for every Catalog method.
Direct operations remain available when their caller does not need to enforce a
complex cross-module contract.

### Initial Frontend Runtime

**Responsiveness rule:** pending Backend work must not delay navigation, input, or
rendering. Render the destination page immediately, with empty Entries while its
query is pending. Ordinary rendering work scales with visible content, not total
data. Worker separation alone is insufficient evidence of responsiveness; main-thread
submission and completion work must also remain small. See the authoritative
[Frontend responsiveness rule and outstanding verification](../development/plans/application.md#frontend-responsiveness--approved-rule).

UI-independent session, connection and launch code lives under matching
`app/include/frontend/connection/` and `app/src/frontend/connection/` directories.
Worker code remains inside ConnectionSession; BackendConnectionHandle exposes
asynchronous operations and completion delivery. Record Load dispatch lives under
`frontend/access/`. Generic process helpers remain at the app root; presentation
and UI-consumer state stay under `tui/`.

`app/include/frontend/connection/backend_connection_handle.hpp` defines UI-independent
`BackendConnectionHandle`, which owns one `ConnectionSession` and exposes all typed
asynchronous request APIs. The session owns both connections and workers. There is
no separate request-sender class or duplicate synchronous Application API.

The TUI calls, for example, `backend.query_records(query, completed)`. The handle
copies arguments and submits the actual blocking IPC operation to the Request
Worker. It retains the result until the main thread processes completion and
invokes `completed(result)`. A false return rejects submission without invoking
the callback. Application result and Mutation evidence contracts are unchanged.

```text
BackendConnectionHandle
└── ConnectionSession (exclusive ownership)
    ├── Request Worker
    │   ├── Request Connection
    │   ├── Single request/completion slot
    │   └── Request thread → blocking IPC operation
    ├── Push Notification Worker
    │   ├── Push Notification Connection
    │   ├── Retained notices and wakeup state
    │   └── Push Notification thread → receive, retain, ACK, wake
    └── Shared lifecycle and Request/Push handoff coordination
```

Application contracts remain under `lib/include/folio/application/`.
`ConnectionSession::connect()` and `connect_or_start_backend()` return an owned
session, transferred to `BackendConnectionHandle`. Callbacks borrowing targets must
keep them alive through delivery or explicitly guard their lifetime. Browser Query
completions use weak controller references and skip delivery after destruction.
Worker scheduling and lifecycle live in the session; the
handle owns typed request construction and IPC result interpretation. There is no
Frontend event-dispatch thread.

```text
Main thread / TUI                 Request Worker          Push Notification Worker
submit one request ------------> blocking IPC             receive + validate
consume completion <------------ store + wake             retain + ACK + wake
consume retained notices <------------------------------- bounded retention
update TUI state / render
```

The Request Worker and Push Notification Worker are sibling session-owned execution
resources. Session declarations and implementation live in
`app/include/frontend/connection/connection_session.hpp` and its matching source.

A dedicated FTXUI communication Wakeup event consumes explicit completion, Push
Notification and session-change flags. Keyboard, mouse, loading timers and rendering
do not drain communication work. Several flags may be set together. Push work observed
during an outstanding Request remains deferred until the completion event permits
result-before-invalidation processing.

The request slot stays occupied until the main thread consumes its completion.
Completion callbacks run on that thread before retained Push Notifications are
drained. Wakeup only posts an FTXUI event; it carries no Application payload.
The handle owns communication state, while `BrowserQueryController` owns module selection,
result relevance and the latest deferred query intention. All Browser queries use
the handle; BrowserQueryController has no worker or alternative execution path. Integration
tests exercise navigation generations and retained invalidations.
Navigation generations discard obsolete query results.
Invalidations consumed after completion mark the displayed result stale and request
a new query. Record metadata and Catalog notices invalidate the Browser; availability
notices reach shared TUI feedback. Edit Lock notices currently have no Browser action.

Shutdown finishes local request work while completion targets remain alive, then
closes the session. Already Accepted Backend work is never cancelled or replayed.
**Not Guaranteed:** bounded shutdown under hung IPC/OS operations. **Deferred
Implementation:** reconnection, Backend cancellation, editor/background-save UI,
and finer view-specific invalidation. Typed requests include Mutations; their completions must be retained and consumed
even after navigation. No request FIFO or general event bus exists.

The Push Notification Worker stores received notices in preallocated bounded slots.
Consumption swaps in replacement storage under a short mutex; allocation and batch
conversion run on the consuming thread outside that mutex. Wakeup callbacks are
snapshotted with shared ownership and invoked outside session mutexes. The callback
contract permits only a short event-loop signal; no UI processing or backlog traversal.
These are algorithmic bounds, not hard real-time guarantees for the OS scheduler,
allocator, protocol decoding or event-loop implementation.

A submitted Request callback exception closes the session and is rethrown by
`process_completion()` on the main thread. The TUI catches it and reports the ended
connection. No fabricated Mutation outcome or retry results. Completion callback
exceptions likewise close the session and propagate to the caller. Public shutdown
can surface an unconsumed failure; destructors close/join safely without throwing.

## Single authority

Where practical, a business fact has one authoritative source. Purposeful redundancy
may serve readability, performance, query efficiency, derived projections or
consistency evidence; redundant representations do not independently acquire
business authority. [Owner Authority](../domain/ownership.md#ownership-authority)
applies this principle to Ownership. Reducing competing authorities simplifies
interrupted-operation and sync interpretation, but does not eliminate compound
failure modes or ownership conflicts.
