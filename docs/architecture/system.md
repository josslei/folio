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

## Domain baseline — Implemented

```text
Entry
├── Record
│   ├── Log
│   ├── Memo
│   └── Todo
└── Directory
```

These categories imply no C++ inheritance. All four independent classes are first-class Entries. Directory's distinct fields and layout justify specialized operations, but never a lower conceptual status. `RecordType` names only Log/Memo/Todo; `DirectoryKind` is Memo/Todo. Within a Normal Catalog all four share one UUID namespace. Normal/Vault are storage/privacy domains, not new identities; future transfers must preserve identity. Cross-domain enforcement is not implemented.

[Public headers](../../lib/include/folio/core) define:

| Model/value | Existing contract |
| --- | --- |
| Id | UUIDv4 generation with libsodium randomness and stduuid parsing; canonical strings; identity is independent of path |
| Snapshot / restore | Typed complete state; restore preserves UUID and creation data without generating another identity |
| TimestampContext | Absolute system-clock timestamp, original timezone string, optional UTF-8 location |
| DateContext | Calendar date, timezone string, optional location; distinct from an instant |
| Log | UUID, created/modified contexts, title, Markdown content, Log date, ordered tags, privacy; defaults Protected |
| Memo | UUID, created/modified contexts, title, Markdown content, tags, optional directory_id, privacy; defaults Normal |
| Todo | UUID, created/modified contexts, title, notes, status, priority, optional DueDate/directory_id, privacy, ordered embedded subtasks; defaults Normal |
| Directory | UUID, Memo/Todo kind, UTF-8 name; no body, privacy field, timestamps, parent_id, or owned member list |
| DueDate | DateContext or TimestampContext; optional on Todo |
| Subtask | Todo-owned content and completion flag; not independently persisted or indexed |

Todo status is Pending/Completed and priority None/Low/Medium/High. Privacy is Normal/Protected/Hidden and has no ordinary post-creation setter. These values alone provide no encryption. NormalRepository accepts only Normal privacy; the default Protected Log therefore needs an explicit Normal choice for current plaintext persistence.

Core validation is deliberately limited: restore validates enum values and applicable calendar dates; Directory validates kind, Todo validates due dates/status/priority and subtask indices, and Log validates Log dates. Core does not verify filesystem membership, timezone databases, or persistence consistency. Empty Todo title/notes are allowed; localized placeholders belong to Frontends. Do not infer uniform validation on all constructors/setters from restore validation. See [domain implementations](../../lib/src/core).

Logs have no user Directory. Memos/Todos support one level, optional membership on the Record, and no nested Directories. The Catalog derives reverse membership; Directory never duplicates it.

## Current component and build boundary — Implemented

[Root CMake](../../CMakeLists.txt) builds three static libraries: `folio_shared`
(`lib/`), `folio_frontend` (`app/`) and `folio_backend` (`server/`). Both roles
depend on shared code; neither role depends on the other. The single `folio`
executable is their shared dispatcher. Only lib/include propagates shared headers; app/include and server/include remain
role-private, with explicit dispatcher access; only internal tests receive private source paths.
FTXUI belongs to the Frontend and CLI11 to the dispatcher. Dependencies remain
pinned submodules; no database or JSON serialization is introduced.

Private process code uses `folio::application::internal`. Domain/Storage namespaces are `folio::core`, `folio::core::storage`, `folio::core::storage::codec`, and Storage `internal` atomic helpers. The shared core::Result<T, E> is a variant; subsystem signatures select their own error contracts.

| Component | Responsibility / evidence |
| --- | --- |
| [NormalRepository](../../server/include/storage/normal_repository.hpp) | Authoritative Normal Entry operations; targeted identity verification, explicit UUID discovery, scoped/full scan and direct-entry counts |
| [MetadataCatalog](../../server/include/storage/metadata_catalog.hpp) | Four typed maps, derived UUID membership sets, non-recursive listing and Record metadata search; no filesystem I/O |
| [CatalogCoordinator](../../server/include/storage/catalog_coordinator.hpp) | Borrows owner-supplied Catalog; startup, full Refresh, Index shutdown persistence, stored synchronization callbacks and consistency status |
| [CatalogMaintenance](../../server/include/operations/catalog_maintenance.hpp) | Check/Refresh handling, Index/Marker I/O and candidate reconstruction; managed publication through Coordinator |
| [IndexCodec](../../server/include/storage/index_codec.hpp) | Pure deterministic MessagePack encode/decode; temporary validated Catalog, no file I/O |
| [I/O](../../lib/include/folio/io/filesystem.hpp) | Generic byte reads, atomic create/replace, and durability operations |
| [Storage common types](../../server/include/storage/common.hpp) | Storage-specific errors, mixed Repository results, and effective-path validation |

There is no separate BinaryIO, IndexStore or IndexBuilder. Frontend launching
lives under `app/src/`; Backend ownership/lifecycle under
`server/src/runtime/`. The [dispatcher](../../app/src/main.cpp) selects the role;
only the Backend initializes Catalog lifecycle and finalizes its Index/Marker.
The historical `binary_io_test.cpp` filename does not denote a production module.

## Backend responsibility overview

**Implemented.** This tree groups responsibilities, not runtime order,
ownership or strict dependency layers. Parentheses identify classes/structs;
brackets identify logical modules. Prepared operation dispatch routes Access requests
to AccessOrchestrator::handle() and mutation/editing requests to MutationOrchestrator.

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
|   +-- Shared bounded admission, scheduling and completion (RequestCoordinator)
|   +-- Shared bounded Access workers and one Mutation worker (ExecutionPool)
|
+-- [Operation handling]
|   +-- [Operation dispatch]
|   |     Routes to the appropriate peer below; no dispatcher class required
|   +-- Access orchestration (AccessOrchestrator)
|   |     Browse / Metadata Query / Directory Listing / Record Loading
|   +-- Mutation orchestration and editing (MutationOrchestrator)
|         Create / Update / Move / Directory Rename / Todo status changes
|         Edit Lock acquisition, release and ownership checks
|         Owns Edit Lock map; selects Repository calls/Coordinator callbacks
|
+-- [Storage]
    +-- Authoritative Normal Entry persistence (NormalRepository)
    +-- Metadata projection and queries (MetadataCatalog)
    +-- Catalog/session consistency coordination (CatalogCoordinator)
    +-- [Persistence support]
          Entry codecs / Index codec / locators / path validation
```

Access and Mutation handling are peers and both use Storage. AccessOrchestrator borrows its Storage dependencies and owns no mutable editing
state; MutationOrchestrator owns editing state.
Edit Lock requests are editing-control operations supporting mutation workflows,
rather than authoritative data mutations or ordinary read-only Access.

BackendContext owns the resource instances; BackendStateMachine enforces
lifecycle transitions. BackendContext owns IpcServer and RequestCoordinator as peers. Operation handlers
borrow Catalog, Repository and Coordinator through C++ references. Coordinator
borrows Catalog. Repository retains persistence sequencing and reports results
through matching Coordinator callbacks; Coordinator synchronizes Catalog.
ConnectionSession is Backend-private and is retained by workers/accepted work,
while Edit Locks reference it weakly. No additional controller or lifecycle
framework is implied.

### Backend module responsibilities

Application operation categories and execution resources are different dimensions.
Access versus Mutation describes business effects, not a required worker hierarchy.
Edit Lock acquisition/release is editing control. Worker allocation and conflict
scheduling are execution policy; they do not define new domain operation types.

| Directory under `server/include/` and `server/src/` | Responsibility and placement rule |
| --- | --- |
| `runtime/` | Backend lifecycle, resource assembly and lifetime, Repo ownership and safe finalization; not a container for all threaded code |
| `ipc/` | Connections, protocol handling, admission acknowledgments and response delivery |
| `execution/` | RequestCoordinator, scheduling eligibility, execution capacity and worker/completion coordination; one shared queue, short coordination and bounded execution workers |
| `operations/` | Application business rules and orchestration through AccessOrchestrator, MutationOrchestrator and CatalogMaintenance: prerequisites, lower-level call sequencing and public result interpretation |
| `storage/` | Authoritative persistence, Catalog projections and Coordinator consistency mechanisms |

Put a future operation helper under `operations/` when it implements Application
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

## Ownership and boundaries

```text
CLI Frontend / TUI Frontend (many)
            ↕ public requests, responses, events over local IPC
Backend (one active owner for this user's configuration)
    ├── MetadataCatalog
    ├── CatalogCoordinator (borrows that Catalog)
    ├── NormalRepository / future VaultRepository
    ├── shared request queue / concurrent Access / sequential Mutations
    └── connection-owned Entry Edit Lock registry
```

Backend owns operations, lifecycle, metadata, event publication, and later Recovery/Trash/Vault/Git integration. Frontends own navigation, tabs, focus, and editing buffers. They do not own the authoritative Catalog or invoke private Storage APIs.

Formal Application APIs begin here; private Storage classes/errors/callbacks/handles must not simply become public. Public DTOs, request/error semantics, protocol versioning, and compatibility require explicit design. Domain APIs remain independent of presentation. Do not introduce an unnecessary Repository hierarchy or expose private Catalog types.

## Runtime-role module structure — Implemented

```text
app/                         Frontend-only code
  include/frontend/          Backend launcher
    runtime/                 BackendConnectionHandle, ConnectionSession
  include/tui/               TUI presentation and interaction
  src/                       Frontend implementations
  src/main.cpp               Shared dispatcher (explicit ownership exception)
server/                      Backend-only code
  include/                   Role-private headers; matching responsibility dirs
  src/                       Backend entry point and implementations
  src/runtime/               Lifecycle, state machine and ownership implementations
  src/ipc/                   Backend connection management
  src/execution/             Request scheduling and execution coordination
  src/operations/            Access and Mutation business orchestration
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
through `lib/include/folio/io/`; atomic-write internals and test hooks stay private.
Wire value types no longer require a Backend handler header. Process error values
are shared; Frontend launching and Backend execution have separate headers.
No production target receives another module's private source path. Internal
tests explicitly receive the private paths they exercise. CMake visibility is a
build boundary, not language-level access control.

The earlier Phase 4.1a.5 physical layout is superseded. This role-based refactor
preserves the runtime responsibilities described in the [IPC contract](../contracts/ipc.md).

## Catalog-centric flow

```text
MutationOrchestrator: preconditions + current authoritative Snapshot
  → NormalRepository: authoritative persistence
    → matching CatalogCoordinator callback
      → MetadataCatalog: metadata + locator + reverse membership

AccessOrchestrator → Catalog metadata / targeted authoritative content reads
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
invalidations. Browser query invalidation is integrated; Record Viewer/Editor reactions
and reconnection remain deferred. Report attempts sanitized fatal availability delivery with a bounded
window; Finish terminates sessions before Catalog finalization. The
[IPC contract](../contracts/ipc.md#push-notifications-and-session-ownership) owns
pairing, payload, bounds, ordering and failure details.

### Runtime ownership and handoff

```text
BackendContext (lifecycle resource owner)
  |-- FatalErrorReporter                 retained causes + lifecycle wake signal
  |-- RequestCoordinator                 coordination thread + execution pools
  |     |-- PrepareOperation callback --> operation orchestrators / maintenance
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
Backend communication, Application exchanges, Push receipt and transport handling.
They remain in `app/`, never shared runtime `lib/`. TUI navigation, history,
module selection, cached display state, logical cursor/focus, keyboard commands,
sorting presentation and responsive layout belong under `app/tui/` (in practice,
matching `app/include/tui/` and `app/src/tui/`), even without FTXUI calls.

| Category | Responsibility |
| --- | --- |
| `logic/` | Substantial TUI-specific state and behavior, independent of rendering: Browser query selection, relevance, invalidation and deferred reload |
| `shell/` | Application-wide composition: active page, persistent Bottom Bar, global Quit handling and future overlays; no Record-specific rules |
| `pages/` | Major navigation contexts and their local state/controls: Browser and Record; Settings is a future Browser Section |
| `layouts/` | Reusable composition/arrangement rules extracted when independently useful; no navigation ownership implied |
| `components/` | Reusable localized UI elements; elements used only by one page stay beside that page |
| `formatting/` | Shared presentation text conversion, such as local date/time display; no Page or navigation ownership |

```text
TuiShell
  Active Page: BrowserPage
    Browser-specific TopBar
    Active Explorer (ordinary FTXUI content container)
    LoadingStatus (reusable TUI component)
  BottomBar
  Dialog Overlay (future; no placeholder implementation)
```

Code organization does not define thread organization. `logic/` runs on the TUI
Event Loop thread; moving a controller introduces no worker, event loop, service
or queue. Presentation depends on TUI logic, which uses the shared Frontend runtime
for Backend Application requests. Components need not pass through every layer.
The communication runtime remains independent of FTXUI and UI state.

`BrowserQueryController` owns derived query/cache identity, cached results, relevance
generations and deferred reload intentions. Navigation Manager owns the active Section. It lives under `tui/logic/browser/`.
Navigation, Browser and future Editor/Draft state belong to the TUI, with one
owner rather than copies synchronized with the communication runtime. Push
relevance and reload decisions are TUI behavior, not transport responsibilities.
Finish outstanding requests while controller completion targets remain alive.

Organize by responsibility, not inheritance alone: substantial nonvisual TUI
behavior belongs in `logic/`; small tightly coupled state stays with its visual
owner. Page composition, Shell, layouts and presentation components retain their
existing responsibilities. LoadingStatus remains a visual timing/presentation
component. This separation serves current maintainability, not a speculative GUI
framework; it adds no MVC/MVVM infrastructure, event bus or dependencies.

Browser is one **Page Type** with Logs/Memos/Todos module contexts. A **Page
Instance** is a concrete page and its state, while a **context** identifies the
module or Record. Record viewing/editing are modes of one Record Page Type.
These distinctions do not impose inheritance or identical layouts on variants.
The Browser header switches modules; the future Record header provides Back,
Title and Metadata Drawer control. They need no universal Top Bar abstraction.

Layouts are introduced selectively: an `hbox` or `vbox` does not justify another
class/file. The source tree follows responsibility and locality, not a one-to-one
mapping to the FTXUI component tree. There are currently no extracted reusable
Layouts, so `layouts/` has no empty directory. Existing target boundaries remain
unchanged; no shared UI framework or new build target is introduced.

### Navigation — Phase 1 concrete Browser integration

The Phase 1 foundation has been extended with Explorer virtual positions, generic
ListView, action-declared Exact/Resume and Forward retention, and session-owned
preservation Slots. The [browsing contract](../contracts/browsing.md) owns the
current guarantees and deferred boundaries.

```text
Shell (stable host; owns Navigation Manager)
  BrowserPage (non-visitable structural Page)
    TopBar
      LogsExplorer / MemosExplorer / TodosExplorer
        typed positions, resolved by the same Explorer
```

This is the semantic hierarchy, not the FTXUI object tree. BrowserPage composes
TopBar and an ordinary FTXUI content container beside one another. TopBar retains
its lazy logical Explorer children; BrowserPage mounts the selected Explorer.
Each Explorer composes a non-Navigable ListView and owns domain behavior. No
additional browsing UI layer is introduced. Record viewing/editing remain modes
of one future Record Page Type.

Page-local UI declarations stay under `pages/browser/`. Each Explorer owns a
nonvisual `ExplorerModel` under `logic/browser/` for its live browsing payload,
position interpretation and reconciliation. Browsing position values live there
as well; concrete UI registration adapters remain on Explorer. Shared display
date/time formatting lives under `tui/formatting/`.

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

**TODO(Navigation), NAV-ANCHOR:** Reconsider/replace Browser/TopBar/Logs Root as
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
`app/include/frontend/` and `app/src/frontend/` directories. Their `runtime/`
subdirectories contain BackendConnectionHandle and ConnectionSession; worker code
remains inside the session implementation. Backend launching stays directly under
`frontend/`. Generic process helpers remain at the app root; presentation stays
under `tui/`.

`app/include/frontend/runtime/backend_connection_handle.hpp` defines UI-independent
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
`app/include/frontend/runtime/connection_session.hpp` and its matching source.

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
