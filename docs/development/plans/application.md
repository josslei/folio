# Remaining Application design

**Status:** Push transport, Frontend workers and Browser consumption are implemented;
remaining UI work is approved direction, not implementation authorization.
Normal Access, Mutations and Edit Locks already exist. Their current contracts are
[Access](../../contracts/access.md), [Mutations](../../contracts/mutations.md),
[IPC](../../contracts/ipc.md) and [lifecycle](../../contracts/backend-lifecycle.md).

Phase 4.4b remains paused as an independent implementation sequence. The accepted
[roadmap](../roadmap.md) assigns Basic Normal Application to NA, co-designed with
NR-Draft, and advanced semantic interaction to SE after relevant DO/SC capabilities.
This plan remains the owner of UI/editor decisions and TODOs below. Existing
Viewer/Drawer/Navigation work is reused; no completed feature is rescheduled.

Basic source Editor design need not wait for full Semantic Editing or generalized
Recovery. Required authoritative-data safety is scoped through NR-Core and
NR-Lifecycle; draft safety is designed alongside buffers/Save/Discard in NR-Draft.
Root-owned workflows may suffice for early use on DF's full Ownership Foundation.
No unsupported ownership mutation is exposed. Detailed Editor model, contexts,
close/reconnect behavior and supported workflows remain NA design gates; this
planning update does not resume implementation.

## Reliability and participant responsibilities

The [Recovery System](../../architecture/recovery/README.md) covers the whole Folio System;
the [Reliability Contract Model](../../architecture/recovery/reliability-contracts.md) owns
formal API responsibility semantics. Backend guarantees are independent of optional
Frontend recovery. NA/NR-Draft plan official Frontend drafts/reconnection without
making those internals mandatory for every third-party Frontend.

Admission, transmission of Acceptance and receipt are distinct; participants may
have overlapping obligations and asymmetric information. Existing buffer,
confirmation, Revision, disconnect and no-blind-replay requirements remain. A
Command's acceptance commitment is distinct from its Process. Durable execution
across Backend crashes is unresolved, not implied by current orderly draining.
Concrete RC entries and the detailed Evidence Model remain design work.

## Command and Editor integration

The [Command System](../../architecture/command-system.md) is the accepted
execution contract. [DF](domain-foundation.md) has implemented the shared execution
and revision foundation; NA/NR-Draft still own basic Editor workflow and draft safety.
Exclusive editing policy, revision/dependency validation and execution Reservations
are distinct. Non-editor changes are not universally forbidden by an Edit Lock;
the implemented exact-content Revision check rejects stale saves before authority work.

[Draft and Save semantics](../../domain/content.md#drafts-save-and-declaration-resolution)
keep Owned creation intent in the unsaved Owner Draft. Preview never creates an
authoritative Child. Save may explicitly invoke a Composite Process once DO/SC
capabilities and Recovery are ready; persistence itself does not execute content.
Basic source editing and Root-only workflows need not wait for full Semantic Editing.

## Semantic Editing design boundary

[Semantic Editing](../../domain/content.md#semantic-editing) introduces future
ownership-aware diagnostics, completion and interactive validation before Apply.
The existing edit workflow does not yet specify continuous/intermediate semantic
analysis. Extend the shared Command System and reuse asynchronous communication
and typed IPC where appropriate; Access/Mutation are execution behavior, not
exclusive top-level Commands.
No concrete protocol, additional worker framework or analysis service is selected.
Analysis responsibility, communication timing, local/Backend validation,
intermediate state, representation-removal semantics and warning/confirmation
behavior are tracked in the [design register](domain-decisions.md#ownership-and-semantic-editing).
Editor drafts and Save/Discard remain one editing session; Semantic Editing does
not introduce an independent metadata or domain-edit session.

## Frontend integration and events

Public calls submit asynchronously. The Frontend session has continuous Push reception; its Request Worker owns blocking Request I/O
and returns completions to the main event loop. Preserve buffers on disconnection; suspend
Backend-dependent actions, use bounded reconnection and initialize current state
on the new connection. Do not replay unconfirmed Mutations or require a separate
manual Refresh solely because reconnection occurred. Full CLI grammar and editor
presentation remain deferred.

Push invalidation transport, publication hooks and bounded receipt delivery are
implemented. The [IPC contract](../../contracts/ipc.md#push-notifications-and-session-ownership)
is authoritative for pairing, payloads, ACK, handoff, limits and Report behavior.
The [Catalog/concurrent Access plan](catalog-concurrency.md#query-results-and-push-handoff)
explains the result/event requirement. Request-specific errors stay with their
originating Frontend; shared availability uses sanitized notifications.

### Paired Push and request connections — implemented

One logical session owns identity, lifecycle and Edit Locks. Independent Request
and Push I/O prevents either stream's transfers from occupying the other worker.
The Frontend's Request Worker performs blocking Request I/O; its Push Notification Worker ACKs
Push even when no Application request or UI consumer is active. The Backend has
two dedicated workers per paired session. See the
[thread diagram and limits](../../contracts/ipc.md#push-notifications-and-session-ownership).

### Receipt ACK and session failure — implemented

ACK confirms complete valid message reception, before UI work. No retransmission;
timeout, invalid receipt or overflow fails the logical session. Accepted actions
retain identity and execute under existing draining rules. No replay or guarantee
of UI processing, future delivery or Mutation success is implied.

### Cross-connection ordering and remaining decisions

Session-wide coverage starts before read capture. Request-time invalidations are
ACKed immediately and retained. The future UI must apply the returned result before
consuming retained invalidations; streams themselves have no shared arrival order.
The Frontend provides event-driven wait/drain APIs without implementing view refresh.

| ID | Status | Remaining work / revisit condition |
| --- | --- | --- |
| PUSH-01 | Implemented baseline | One-use secure pairing, bounded initialization, sequence receipts, timeout, independent I/O and resource limits are implemented. Revisit concrete defaults if operational measurements justify changing them. |
| PUSH-02 | Open Design Decision / Deferred Implementation | Recipient filtering/subscriptions and coalescing remain absent; reconsider when real UI traffic demonstrates need. Initially broadcast safe invalidations including to the initiator. No generic event bus. |
| PUSH-03 | Deferred Implementation | Complete serialized UI result/event handling, refresh decisions, Draft preservation, bounded reconnection and current-view initialization in NA/NR-Draft (remaining historical 4.4b work). The transport coverage/retention boundary is implemented; it must not be defeated by unordered UI callbacks. |
| PUSH-04 | Not Guaranteed | Report delivery has one bounded best-effort window. No persistent delivery, cross-restart replay, UI processing acknowledgment or exactly-once guarantee; revisit only with a separately justified persistence design. |
| PUSH-05 | Open Design Decision | Edit Lock invalidations expose an Entry ID without owner identity. Decide any additional read-only lock-status presentation/API when NA requires it; acquiring still requires an explicit operation. |

### PUSH-VERIFY-01 — Shutdown timing investigation

**Category:** Future improvement / verification. **Status:** Deferred investigation;
no runtime defect confirmed. Revisit if orderly-exit failures recur and before
claiming shutdown timing reliability; this is not authorization for a new timeout.

A native macOS Debug parallel run intermittently missed child orderly-exit deadlines
in `LargeContentAndMetadataMessagesAllowTwoPeersAndSubsequentPing`,
`MissingWrongTypeAndStaleErrorsLeaveConnectionUsableWithoutDiscovery` and
`PrematureDisconnectAndInvalidMessagesDoNotAffectOtherConnections`. The subsequent
458-test run, 30 repetitions per affected test (90 executions), and ten repetitions
of the full suite (4,580 executions) passed. This did not establish a root cause.

The fixture's `until()` budget was 8 seconds while an unused Backend candidate could
wait 10 seconds for its first client; multiple candidates could be launched and
awaited. This mismatch is only a possible contributor for unused candidates and
cannot explain a stall after a Backend has served clients. Do not relax deadlines
from this observation. On recurrence, capture candidate identity and lifecycle
progress before fixture termination, distinguish startup wait from active shutdown,
and change timing only if the actual lifecycle contract justifies it. Passing DF
regressions do not close this conditional investigation.

## Navigation and verification

Catalog queries remain memory-only. The implemented Backend
[4.3b navigation and Consistency Check contract](catalog-refresh.md#consistency-check-and-navigation)
separates Browse/display from a navigation-triggered Check and user-authorized
Refresh. Its generic Backend Check initially counts all direct entries without
classifying files. That plan owns scope, count overhead and mismatch behavior;
do not add automatic scans to Browse or repeat the contract here.

## Query responsibility follow-up

**TODO APP-QUERY-SEPARATION — Open Design Decision / Deferred Implementation:**
Revisit separating metadata filtering, sorting and query execution from
MetadataCatalog after the [Catalog concurrency design](catalog-concurrency.md) is
elaborated.
Catalog would retain metadata, membership/index invariants and state publication;
a query component could consume a stable view. The boundary, types and any
reuse with future content search remain undecided, so do not extract a generic
query framework now. Revisit when Catalog view APIs are settled or content-search
design establishes concrete shared requirements. Full-text search remains outside
the current refactor; do not duplicate Catalog data or assume both search kinds
need the same evaluation engine.

## Design gates

Before implementing the corresponding feature, settle its open contracts: event
recipient filtering, reconnection, advanced conflict/dependency handling and Recovery
reconciliation, plus the remaining [maintenance follow-up decisions](catalog-refresh.md#traceable-follow-ups).
DF's exact-content Revision foundation is implemented; it does not settle Editor
conflict UX or draft reconciliation. Existing ownership, protocol-v1 and lock
contracts are not reopened merely by moving this
plan. Native platform behavior still needs platform-specific verification.

See [roadmap](../roadmap.md), [IPC follow-ups](../../contracts/ipc.md#deferred-decisions)
and [Mutation follow-ups](../../contracts/mutations.md#traceable-follow-up-work).

## Minimum TUI — first vertical slice

The initial usable slice queries Records by selected Logs/Documents/TODOs section
and displays titles, empty results, warnings and failures. The current browsing
contract extends this historical first slice with Directory-aware Browse. One off-UI request
worker executes synchronous calls; navigation generations discard obsolete
results. Pending section selections replace pending queries, without cancelling
accepted Backend work. Browser query execution and presentation state live under
`app/{include,src}/tui/pages/browser/`. Backend communication remains reusable
outside the TUI; absence of FTXUI calls alone does not make UI state reusable.

Directory browsing, selection/scroll interaction, date columns and Push-driven
reloads are now implemented. Query controls, editing and bounded reconnection
remain subsequent vertical slices. CLI
Application operations are outside this phase. Closing the TUI joins an active
query; it does not cancel accepted work or guarantee bounded exit for a hung
Backend. Push receipt/ACK remains handled independently by the existing transport.

TUI shortcut labels use compact Emacs notation: `C-` Control, `M-` Alt/Meta,
`S-` Shift and `s-` Super (Command on macOS, when forwarded by the terminal).
Quit is `C-q`, displayed persistently in the Bottom Bar; plain `q` does not
quit. The bundled FTXUI disables POSIX XON/XOFF flow control during its loop.
The Bottom Bar is also the intended place for a future Help shortcut; no Help
binding is implemented or displayed yet.

TUI presentation follows the Shell/Page/Layout/Component boundaries described in
[System architecture](../../architecture/system.md#frontend-and-tui-organization).
Headers mirror source directories under `app/include/`. Browser-specific state
and controls stay together rather than forming a shared Frontend UI framework.
Pending destinations show an empty Entries Display; Push-driven invalidation
reloads the active browsing scope. Preserved UI state is independent of results.

The first query slice has no manual requery shortcut. The Top Bar remains stable while queries execute.

## Frontend UI terminology — approved

These names describe presentation regions, not Backend modules or new Core types.
A **section** is a product area such as Logs, Documents, TODOs or Settings.

| Term | Meaning |
| --- | --- |
| Top Bar | Switches between product sections; absent on focused RecordPad Pages |
| Browser Page | Browsing Page Type with Logs/Documents/TODOs contexts, initially using Full View |
| Location Bar | Back, Forward and the current logical path; Back does not necessarily mean Parent |
| Query Controls | Filtering and sorting of the Entries Display without navigating to an unrelated page |
| Entries Display | The resulting Entries; not restricted to a list or one shared layout across sections |
| Bottom Bar | Persistent bottom region for shortcut reminders, feedback and potentially future command input |
| RecordPad | Focused Record viewing/editing page; Back and title share a row |

**Navigation** means changing the current section, logical location or page.
Filtering, sorting and scrolling are not navigation. Explorer highlight movement
changes semantic Location; TopBar cursor movement remains focus-only. In particular,
an ordinary requery or sort does not imply the navigation-triggered Consistency
Check. Existing Check semantics remain defined by the
[maintenance plan](catalog-refresh.md#consistency-check-and-navigation).

```text
Top Bar
------------------------------------------------------------
Browser Page
  Location Bar       (planned)
  Query Controls     (planned)
  Entries Display
------------------------------------------------------------
Bottom Bar                                              C-q Quit
```

Loading feedback appears in the fixed Bottom Bar; it never replaces the page or
changes Top Bar or Entries Display geometry. During idle normal use the Bottom
Bar shows only `C-q Quit`; request errors and warnings may also appear there.

**Deferred Implementation — UI-COMMAND-01:** Vim-style command input is a possible
future Bottom Bar mode, not an approved command grammar or implementation task.
Revisit its interaction and focus design when command support is authorized.
"Bottom Bar" names the region without restricting it to status messages.
These terminology decisions do not rename existing C++ interfaces by themselves.

**Deferred Implementation — UI-NAV-01:** Implement Shell-level History Back (◀),
History Forward (▶), and Contextual Back (↑, equivalent to existing Escape)
controls in the reserved first row, available across Pages. Page-specific headers
follow immediately below it, without an additional blank row. This Viewer layout work
reserves the region only; it does not add controls or select new shortcuts.
The final Shell row is reserved for a future command line and currently remains
a bottom margin. The Metadata Drawer leaves that row, the Status Bar and the
first Shell row uncovered; it overlays the entire Page region between them.

### Delayed loading — implemented query slice

`LoadingStatus` owns its timing, display text and FTXUI rendering. Pages provide
status columns through the Navigation-independent `Page::status_columns()`
contract; Shell forwards the active Page's columns to BottomBar, which arranges
them using ColumnLayout beside the Quit hint. Global connection notices augment
Page content rather than replacing it. Browser currently supplies a feedback element as its flexible column.
RecordPad supplies informational type/context and notices instead of a separate
footer. Info lives in the Page header beside VIEW; the Status Bar currently has no
keyboard focus targets.

TUI LoadingStatus constructor settings control the initial delay (100 ms) and completed
`Loaded` feedback duration (1 second); these are not configuration-file settings yet.
One condition-variable timer thread sleeps until the next show/hide deadline
or state change; it does not poll the UI. The Loaded duration starts when presentation
applies the completed result, not when Loading first appeared. Results are applied
immediately. On completion, visible `Loading...` changes to `Loaded` for at least
one second; completed results are never labeled as still loading. Navigation resets the old indicator
and its deadline. Fast requests never display Loading.

The Bottom Bar keeps its fixed geometry and `C-q Quit` hint throughout. Errors
and warnings take precedence over Loading. No spinner or reserved loading row
is added to the Entries Display. Timer destruction wakes and joins independently of
the request worker; existing accepted-request shutdown limitations remain.

### Frontend responsiveness — approved rule

Backend response time must not delay module activation, input handling, or rendering
of the destination page. Switch the page context immediately; while its query is
pending, render the stable page layout with an empty Entries Display. Populate it
when the relevant result arrives. Cached entries must not stand in for the pending
destination result. Loading feedback is independent of data arrival and must never
delay displaying a completed result.

Blocking IPC, waiting for results, and whole-dataset query/sort work must not execute
on the TUI Event Loop thread. Asynchronous submission alone does not establish
responsiveness: submission, completion callbacks, synchronization, and rendering
must also avoid work or waits proportional to the full dataset during ordinary
interaction. Rendering work should scale with visible screen content, not the total
number of available entries. Retaining off-screen data/state is permitted; formatting
and constructing all off-screen rows on each redraw is not.

**Implemented:** Pending queries render the destination headers and an empty Entries
Display, including when provisional cached results exist. A gated-request integration
test verifies rendering and repeated module activation before request completion.

**Deferred Implementation — UI-RESPONSIVENESS-01:** Investigate the remaining user-observed TODOS interaction lag after visible-row
rendering was introduced. Request Worker timing does not disprove UI lag. Verify
input-to-render latency while a deliberately delayed request remains outstanding,
including repeated module changes, stale completions, and large result sets. Keep
Backend result latency distinct from main-thread responsiveness in reports.

### Browser field display — implemented query slice

The Entries Display renders the metadata returned by Query without loading Record
bodies. Logs show their logical `log_date`, creation time, and
title; adjacent equal dates omit the repeated date label. Documents show title, tags,
and modified date/time. Todos show completion, title, priority, and optional
due date/time. Date-only values retain their logical calendar date; timestamp
values use the system’s current local timezone by default, with the offset and
daylight-saving rules applicable to each timestamp, rather than the stored original
timezone.

**Deferred Implementation — BROWSER-FIELDS-01:** Todo Query metadata does not expose
Checkbox progress; the column displays `—` rather than fabricating zero or loading
all Todo bodies. Directory navigation/display is implemented by Explorers. Configurable timezone
rendering remains deferred. Column headers and rows share their widths and one-cell scroll-indicator gutter.
Text, dates, and times are left-aligned; Todo checkboxes are centered in their
fixed-width column, and numeric Checkbox progress is right-aligned. Headers follow
their column alignment, with two-cell inter-column gaps.

### Logical Cursor — approved design

Each active Page or Dialog maintains one valid Logical Cursor targeting a keyboard-interactable element. Arrow keys and Tab move it; Enter activates the target. Cursor, FTXUI focus, selection and activation are distinct: moving over a Browser Top Bar item must not change the active module. Mouse activation of commands must not move or reset the Logical Cursor. Direct text positioning updates its local reading/editing caret. Page transitions and removal of targets must leave a valid target. Text editing uses a separate insertion caret, with arrow keys directed to that caret while editing.

Navigation relationships belong to each context under `app/tui/`; no global coordinate-based cursor is required. Integrate with FTXUI focus instead of creating competing focus systems. **Implemented:** the Browser Top Bar separates keyboard cursor movement from module activation; mouse activation preserves the keyboard cursor. The active module uses the configured theme's active-tab colors, while brackets mark the keyboard cursor. **Implemented:** Browser Pages compose the Top Bar and Entries Display through an FTXUI vertical focus container. Tab/Shift-Tab move between these regions; Left/Right move the tab cursor, and Up/Down move the entry cursor without wrapping. Up on the first entry returns to the Top Bar; Down from the Top Bar returns to the remembered entry. Down on the last entry stays there. The focused entry uses the configured theme's cursor-row colors and FTXUI scrolling to stay visible. Each module list retains its Record UUID and falls back to the nearest remaining position if that Record disappears. Empty, failed, or pending query results are not cursor targets. Enter opens Records through Exact Cross Push; mouse interaction does not move the Logical Cursor.

The component tree serves as registration for component-level cursor targets, rather than a separate anchor registry or focus system. Repeated row targets stay local to each list; no Component per Record is required. Extract shared cursor helpers only when actual repeated behavior warrants it.

**Implemented:** Record activation and reusable Viewer alerts. RecordPad now uses one local
title/body cursor surface shared across the three type-specific layouts. Explicit
content addresses resolve through RecordPadContent's VirtualSubtree using the Page's
factory; local cursor movement does not update Navigation or History. Address
delivery waits for matching loaded content and is consumed once. See the
[RecordPad cursor contract](../../contracts/record-pad.md#local-cursor-and-explicit-content-addresses).
Text editors remain deferred. The reported TODOS cursor lag exposed full-list DOM construction on every redraw. Lists now materialize only clipped visible rows through `VirtualRows`, preserving the complete metadata result and FTXUI frame/scrollbar behavior. `VirtualRows` is a DOM layout primitive derived from FTXUI Node; the owning list remains a ComponentBase and owns input/cursor state. Formatting and row construction on ordinary redraws scale with viewport height rather than total results. Query decoding and result replacement still process the complete result; this does not implement Backend pagination.

## TUI ownership — implemented

`TuiShell` owns the active page composition, persistent `BottomBar` and global
Quit handling. It renders the Page first, then obtains its columns through the
Navigation-independent `Page::status_columns()` contract and renders the Bottom Bar.

`BrowserPage` owns its Browser-specific `TopBar`, active Explorer content container
and `LoadingStatus`. TopBar retains the lazy Explorer instances without a semantic Location; BrowserPage declares them as direct navigable children. `BrowserQueryController` coordinates asynchronous Browser queries, module
selection, per-module result retention and relevance generations. It lives under
`tui/pages/browser/` as supporting Page behavior, separate from rendering and
shared Frontend communication. `tui.cpp` wires
Backend communication, query lifetime, screen and Shell.

```text
app/{include,src}/tui/
  tui.*
  shell/
    tui_shell.*
    bottom_bar.*
  logic/
    navigation/
    state/
  pages/browser/
    browser_page.*
    top_bar.*
    browser_query_controller.*
    browse_position.hpp
    explorers/
      explorer.*
      explorer_model.*
      logs_explorer.*
      documents_explorer.*
      todos_explorer.*
  pages/record_pad/
    record_pad_page.*
    record_pad_view.*
    record_pad_content.*
    content/
      log_content.*
      document_content.*
      todo_content.*
  components/
    loading_status.*
```

`layouts/` contains independently reusable arrangement/materialization primitives:
`VirtualRows` for visible-row materialization and `ColumnLayout` for element-based
column allocation, alignment and clipping. ListView owns list behavior and supplies
its header/row elements. Drawer is a reusable interaction component with private
geometry; RecordPadPage owns its metadata and navigation policy. The read-only Record
Page and general alerts are implemented; Settings and Editor remain deferred.

Reusable Frontend facilities are grouped under `app/{include,src}/frontend/` by
connection (including Backend startup), access and time responsibilities. OS process helpers remain
role-private in app/. Page-specific TUI view policy stays with its Page under
`tui/pages/`; `tui/logic/` holds facilities shared across TUI contexts. These source
boundaries do not create another worker or request queue.

### Initial runtime integration

Implemented: UI-independent `BackendConnectionHandle` exclusively owns a `ConnectionSession`; the session owns both I/O paths and their
workers, with a single outstanding Request slot through completion consumption. The existing
Push Notification Worker signals the TUI directly through a short wakeup callback;
there is no additional notification waiter or event-dispatch thread. Dedicated
communication Wakeups carry consumable pending-work flags; ordinary input and
rendering never poll for completions or Push Notifications. The TUI event
adapter consumes completion before retained notices and owns deferred Browser reload
intentions. See [runtime ownership and flow](../../architecture/system.md#initial-frontend-runtime).
Cancellation, automatic reconnection and editor/background-save presentation remain
**Deferred Implementation**. Shutdown may wait for an outstanding synchronous call;
bounded completion under OS/IPC hangs is **Not Guaranteed**.

`BackendConnectionHandle` owns the session and exposes one typed asynchronous
Application API. It submits actual IPC operations to the session's Request Worker;
there is no separate synchronous request-sender class or matching wrapper API.
Methods accept arguments and one main-thread result callback. Session creation
returns ownership to transfer into the handle. Each worker groups its connection
and path state.

Runtime consolidation is implemented: BrowserQueryController contains only TUI state and a
latest deferred query intention, with no legacy execution worker. Integration tests
cover obsolete navigation results and Request/Push handoff through BackendConnectionHandle.
Receiver retention uses preallocated slots and wakeup callbacks execute outside
session mutexes. Request callback exceptions end the session and propagate through
main-thread completion consumption; they do not invent authoritative outcomes.

### Semantic color themes — implemented

Theme definitions are immutable data: a complete ID, display name, and fixed-size
`ColorScheme`. They are not subclasses. The TUI-owned implementation lives in
`app/include/tui/theme/color_scheme.hpp` and its matching source. Explicit RGB
palette tables are compile-time data; conversion to FTXUI colors occurs once.
Named getters index a shared internal role enumeration in constant time. Components
borrow the selected immutable scheme, which must outlive their component tree;
there is no mutable global theme or per-theme component implementation.

The two equally supported built-ins are **Hweiluh Nocturne**
(`hweiluh-nocturne`, default) and **Gueidaang Afterglow**
(`gueidaang-afterglow`). Family names use Gwoyeu Romatzyh: 回路 / Circuit and
归档 / Archive. IDs are lowercase ASCII `family-variant`: family precedes the
first hyphen; variant includes everything after it. Display names are independent;
family/variant fields and theme version numbers are unnecessary.

General roles (`primary`, `on_primary`, containers, secondary, tertiary, surface,
on-surface and outlines) and Folio interaction/feedback roles (focus,
muted text, success, warning, error, info) share one scheme. `on_X` is foreground
for background X. Components choose semantic meaning, never palette RGB literals:

| Presentation | Background | Foreground |
| --- | --- | --- |
| Main content | surface | on_surface |
| Column headers | surface | on_surface_variant |
| Inactive tab | surface | text_muted |
| Active tab | primary_container | on_primary_container |
| Focused tab | Active/inactive background | Active/inactive foreground, with cursor brackets |
| Cursor row | primary_container | on_primary_container |
| Top Bar separator | surface | primary_container |
| Ordinary separators | surface | outline_variant |
| Bottom Bar | surface_container | on_surface |
| Future Dialog | surface_container_high | on_surface |

This component mapping is a visual experiment, subject to review.

Focused tabs use brackets without an additional color highlight; focus does not
change the active module. The Top Bar separator uses primary_container along
its entire width, connecting it visually to the active tab. Critical meaning
does not rely on color alone.

Select with `[tui] theme = "gueidaang-afterglow"` in the existing configuration.
Omission inherits the factory default; invalid value types fail configuration
validation. Unknown IDs are rejected explicitly by TUI startup before connecting.
The shared configuration stores the ID, without depending on FTXUI or the TUI
registry. Selection is resolved once at initialization; no runtime theme mutation.

FTXUI `Color` supports RGB, ANSI palette and terminal-default colors. Semantic data
does not choose terminal escape sequences or alter terminal presets. Rendering
uses FTXUI's capability handling; reduced-color terminals may approximate RGB.
Light, monochrome, terminal-native and other palettes can use the same role model.
Future third-party palettes must respect their licenses. Non-color attributes
belong in a future higher-level Theme abstraction if actually needed, not in
ColorScheme. Live switching, external theme files, automatic dark/light detection,
Theme Picker and terminal images are **Deferred Implementation**, not requirements
of this color system.

### Browsing and Navigation — implemented foundation and follow-ups

Explorer naming, generic non-Navigable ListView, typed browsing positions,
action-declared Exact/Resume, Forward-preserving cursor switches and ownership-
transfer session Slots extend the original Phase 1 integration. The
[browsing contract](../../contracts/browsing.md) owns current requirements; the
[architecture overview](../../architecture/system.md#navigation--phase-1-concrete-browser-integration)
explains composition. Browser query identity now follows Root/Directory Browse,
not AllScope or highlighted Record identity. Manager's provisional positions_
store has been removed. The first [Record Viewer](../../contracts/record-pad.md)
and activation are implemented; Editor and explicit close lifecycle remain deferred.

- **NAV-ANCHOR:** Reconsider/replace the immutable Browser/Logs Root History
  Start when Main Page is designed. It remains separate from mutable deque entry
  zero. Confirmed-invalid History skipping requires an explicit validity contract;
  transient failures must not discard historical entries.
- **NAV-PREFIX:** Retain vector-based Locations. Evaluate shared prefixes only if
  deeper paths or copying become a measured issue.
- **Deferred:** choose and implement a dedicated History Back keybinding, separate
  from Escape/Contextual Back. No Forward shortcut is required.
- **Deferred:** column display priorities, Record Editor, maintenance controls,
  bounded reconnection and the remaining editor/buffer/recovery follow-ups.

### Record alerts — design baseline and implementation follow-ups

#### Classified implementation TODOs

Categories follow the [TODO convention](../../engineering/coding.md#todo-classification).
These are required functionality for the indicated scope, not optional polish.
Editor and maintenance gates do not expand the first Viewer milestone. No confirmed
implementation defect is established by this design list.

| TODO ID | Category | Status / gate | Completion condition |
| --- | --- | --- | --- |
| ALERT-01 | Required functionality | Implemented for the first Viewer; retain contract during extensions | Provide the general non-Navigable alert component, declared dismissal, focus takeover/restoration, safe action emphasis and Escape consumption without navigation fallthrough. |
| ALERT-02 | Required functionality | Implemented with Dismiss-only actions; further actions gated below | Present actual Load errors, distinguish initial failure from failed reload, retain clear failed/stale views, and support Dismiss without implying resolution. Unfinished actions stay hidden. |
| ALERT-03 | Required functionality | Design decision needed; before exposing Go Back or Close Record | Define exact navigation destinations/operations, Record close versus temporary departure, cancellation, and lifecycle when leaving RecordPadPage. Keep History Locations independent of preserved interaction state. |
| ALERT-04 | Required functionality | Design decision needed; before exposing Review Refresh… | Define scan scope, cost confirmation, execution and completion behavior; no scan starts from the initial alert. |
| ALERT-05 | Required functionality | Implemented for Load errors and known content invalidations; broader exception workflows remain gated | Apply known ordinary content changes with a restrained notification and no acknowledgment gate; distinguish invalidation from a detected error requiring an alert. |
| ALERT-06 | Required functionality | Detailed Editor design needed; before Editor delivery | Implement Save/Discard/Cancel close handling and mutation-outcome alerts, preserving drafts/evidence and preventing unsafe resubmission or closure on uncertain Save. |
| ALERT-07 | Future improvement | Workflow undesigned; reconsider with Editor recovery needs | Design Inspect Stored Record and its navigation/draft isolation before exposing it. It is not a prerequisite for the first Viewer or a substitute for required mutation failure handling. |
| DRAWER-01 | Required functionality | Implemented | Text addresses are virtual children of the stable Content parent. Info opens Content's Metadata child without reapplying a stale Text address; close/Escape uses Up + Resume to the live or restored text position. History remains Exact, Drawer actions replace/preserve Forward, and reconstruction is resolved before commit. |
| VIEWER-COPY-01 | Required functionality | Native compatibility verification needed; before claiming supported-terminal copying | Verify selection-release copying on supported terminal/multiplexer combinations, document permission/settings limitations, and discuss any required fallback. OSC 52 implementation and encoding tests alone do not establish clipboard delivery. |

The wording below records the intended options even where their TODO remains open.
Future configurable alert styling or extra recovery conveniences are improvements;
the required error handling above must not be postponed as optional visual polish.

#### Component boundaries and wording baseline

Alerts are general reusable, non-Navigable UI components. They take interaction
temporarily without changing Current Location or History, and need no independent
preservation Slot. The caller supplies text, actions and dismissal policy; the
component manages presentation, focus and buttons. It does not choose navigation,
close Records or perform Backend operations. Escape dismisses/cancels the alert
when permitted, without also reaching contextual navigation; dismissal restores
underlying focus. This differs from the Metadata Drawer, which is a semantic
child that History may restore.

The following text and action intentions are the design baseline, not implemented
workflows or authorization to expose unfinished actions. Before adding an action,
resolve its navigation, lifecycle and Backend consequences. Initial Viewer errors
may offer only Dismiss and retain a clear failed-load view when no content exists.

| Situation | Message intention | Planned actions; preferred action first |
| --- | --- | --- |
| Initial Load fails temporarily | **Couldn't open Record.** Explain the actual connection/access failure. | Retry; Go Back |
| Record not found | **Record unavailable.** This Record could not be found. | Go Back |
| Record data cannot be read | **Couldn't read Record.** Explain the specific malformed-data, unsupported-version or identity problem in plain language. No automatic repair. | Go Back; Details |
| Stale Catalog locator | **Record location is out of date.** Folio could not load it using its recorded location. | Go Back; Review Refresh… |
| Reload fails after content was displayed | **Couldn't update this view.** Previously loaded content remains visible and may be outdated. | Retry; Dismiss |
| Save outcome uncertain | **Save could not be confirmed.** Your draft is retained. The stored Record may already contain these changes. | Return to Editor; Inspect Stored Record (workflow undesigned; do not expose yet) |
| Save durable, Catalog synchronization failed | **Record saved, but Catalog synchronization failed.** Saving again is unnecessary. | Dismiss; Review Refresh… |

Normal Folio content changes instead use a restrained, nonmodal **Record updated**
notification, with content updated without waiting for acknowledgment. Successful
Refresh invalidation alone does not establish corruption or misuse. Detected
errors require an alert describing the actual problem. No external-file monitoring
is required; undetected out-of-band edits receive no special handling. Notification
and error interpretation must follow [Access](../../contracts/access.md),
[Push semantics](../../contracts/ipc.md) and
[mutation outcomes](../../contracts/mutations.md#results-and-evidence).

Action labels have distinct meanings:

- **Go Back:** navigate to a previously defined destination. Its exact operation,
  destination and whether it closes the Record require design before implementation.
- **Cancel:** abandon the pending action and stay at the existing destination.
- **Close Record:** explicitly end the logical Record session.
- **Dismiss:** close the alert only; do not imply resolution or discard a Draft.

One safe, recommended action receives primary visual emphasis; destructive actions
use danger styling. Meaning must remain clear without color. Expensive scans and
uncertain retries must not gain default emphasis merely as possible remedies.

**Review Refresh…** opens a separate confirmation, never an immediate scan:

> **Scan to rebuild the Catalog?** Folio will scan **[actual scope]** and rebuild
> its metadata Index. This may take some time. It does not repair Record contents.

Actions: **Cancel**, **Scan [scope]**. Scoped versus full-repository scan must be
explicit. Scope selection, execution and completion behavior remain deferred.

For contextual exit from an unsaved Editor, the planned confirmation is:

> **Save changes before closing this Record?** Your changes have not been saved.

Actions: **Save and Close** (preferred), **Discard Changes and Close** (danger),
**Cancel**. Save closes only after confirmed success; Cancel/Escape leaves the
Editor open. Detailed Editor implementation remains deferred. Dismissing a failed
reload leaves a small **View may be outdated** indicator; an uncertain Save retains
the Draft and a **Save unconfirmed** status. Alert dismissal, Draft deletion and
resolution are separate.

Before implementation, clarify Record close/temporary-departure behavior and the
consequences of leaving RecordPadPage. UI destruction alone does not mean closure.
History owns explicit Locations independently of preservation's interaction state;
closing need not remove History destinations. Removing Forward entries must not
automatically be equated with closing Records without an agreed lifecycle rule.


### Shared Frontend time — current boundary and deferred policy

`frontend/time/date_time.*` provides calendar-date text and explicit OS-local
minute-resolution time/date-time conversion for TUI, CLI and future GUI callers.
It accepts dates/instants rather than silently ignoring TimestampContext fields,
and returns no value on conversion failure. Each UI owns its display choices and
failure placeholder. This is the initial part of shared Frontend time handling;
user-selected timezone conversion and configuration are not implemented.

| TODO ID | Category | Status / gate | Completion condition |
| --- | --- | --- | --- |
| TIME-01 | Required functionality | Design needed; before configurable timezone display | Define shared Frontend timezone selection, treatment of stored versus display timezone, and configuration/error behavior; implement agreed conversion policy without changing date-only domain meanings. |
| TIME-02 | Required functionality | Deferred; before displaying original-context clock times in the Metadata Drawer | Implement shared Frontend timezone-aware timestamp formatting, including supported identifiers, invalid/unknown-zone behavior and original versus display context. Then replace Drawer Time and timestamp-valued Due Date placeholders with correctly contextualized values; retain stored timezone/location. Do not implement this inside TUI or pair OS-local times with unrelated stored zones. |

## Draft-preservation behavior reference

For future Editor and NR-Draft behavior design, Vim's swap-file/recovery behavior
is a non-normative reference. Editing information may obtain durable protection
independently of formal Save, without synchronously persisting every edit.
Previously protected information may survive abnormal termination while remaining
non-authoritative. Recovering editing information is distinct from saving or
applying it to the authoritative target.

This is a conceptual reference supplied by the designer, not a compatibility target
or additional Folio requirement. It selects no swap-file format, checkpoint trigger,
idle threshold, edit count, interval, editor architecture or recovery interface.
Different Frontends may satisfy the same responsibilities differently. The
[Group D Catalog](../../architecture/recovery/catalog/README.md#group-d-consolidation)
and [D28](../../architecture/decisions.md#d28--frontend-preservation-responsibilities)
own required behavior. Concrete checkpoint settings and tradeoffs remain future
Frontend design; current Viewer/navigation/session preservation is not durable
protection. No NR-Draft implementation has started.
