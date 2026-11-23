# Frontend browsing, navigation entry and preserved state

**Status:** implemented browsing slice of Phase 4.4b. Record View/Edit Pages,
automatic navigation Checks, maintenance controls and a History Back keybinding
remain deferred. History Back/Forward operations exist; the dedicated Back binding
must be selected before implementation. Escape remains Contextual Back.

## Responsibilities and identity

Navigation Manager owns semantic Current Location, History and transition commit.
The semantic hierarchy, FTXUI composition and History are distinct structures.
Only the first semantic path level is universally a Page.
Static `UnitDeclaration` objects identify logical units and hold construction
function pointers. A default unit accompanies each static Description; distinct
unit declarations may use the same C++ class and construction function. Anchors
carry declaration references, never session-capturing factories. At construction,
Manager supplies `ConstructionContext` with the session services and exact unit
identity. Owners declare children statically; no instance-time child binding is
required. Dynamically created logical units would require additional stable
identity and are outside this implementation. BrowserPage is currently
structural and non-visitable; TopBar and Explorer Section Roots are visitable.

```text
BrowserPage
  TopBar
    LogsExplorer / MemosExplorer / TodosExplorer
      typed browsing positions (same live Explorer object)
```

Each Explorer is Navigable and owns its type-specific browsing behavior. Its
composed `VirtualSubtree<BrowsePosition>` supplies typed action machinery;
Explorer resolves its virtual positions to the same retained owner. The generic
capability also supports aliasing publication for other owners. No per-position
UI object, virtual-node registry or separate browsing layer is required.

`ListView` is a reusable ComponentBase, not INavigable. Consumers register columns,
cell callbacks, preferred widths, alignment and interaction callbacks. It handles
cursor input, highlighting, clipping and scrolling; actual assigned width controls
column allocation. Column display priorities remain a future extension.
Explorers supply item identity, display content, activation and reconciliation.
Their member payload owns ListView interaction state; ListView has no separate Slot.
`TopBar` retains its three lazy logical Explorer children. `BrowserPage` mounts the
active Explorer in an ordinary FTXUI content container. Each concrete Explorer has
its own header/source and configures its ListView columns and domain rendering;
the shared Explorer UI base composes ListView and bridges the navigation and
preservation interfaces. Its owned `ExplorerModel` under `tui/logic/browser/`
holds live browsing state, interprets positions, and performs selection and
navigation reconciliation. The model has no FTXUI or concrete Page dependencies.
`BrowsePosition` and the Browser section discriminator live with that nonvisual
logic. Concrete UI identity mapping stays on Explorer. Shared date/time text
formatting lives under `tui/formatting/`, outside Page declarations.

## Browsing positions and input

Explorer class Anchors identify reachable Section Roots without extra fabricated
Root IDs. `BrowsePosition` distinguishes a highlighted Record entry, a highlighted
Directory entry, and an opened Directory scope. These are semantic roles, not
separate components or nested domain Directories. Directory nesting is unsupported;
Memo and Todo Directories are implemented, and Logs have no user Directories.

Highlighting a Directory stays in the parent list. Enter opens its scope beneath
the highlighted Directory position. Structural Up from that scope returns to the
parent list with that Directory selected. An opened scope can contain a highlighted
Record position. Exact Section Root or scope destinations need not highlight an
entry; list presentation retains its cursor index for subsequent interaction.

Explorer cursor movement declares Exact Cross Switch with Forward preservation.
TopBar cursor movement changes keyboard focus only; Enter or mouse activation
declares Cross Switch with Resume to the selected Explorer. Tab/Down from TopBar
enters the displayed Explorer with Resume. Tab out of content explicitly targets
TopBar. Entering list focus selects its retained cursor row through ordinary
cursor navigation if no entry is selected; first entry uses the first row.
Rendering and Exact Root navigation do not select an entry on their own.
Active navigation destination and keyboard focus remain distinct; mouse
tab activation does not move the Logical Cursor.

Browse uses the Backend's metadata-only `browse(DirectoryRef, RecordOrder)` API,
not AllScope queries or Record body Loads. Roots show Directories first followed
by Root Records; opened Directories show immediate Records. Query identity is the
Explorer type plus opened Directory, not the highlighted entry. Cursor movement
within unchanged contents must not submit another Backend request. Pending
contents render an empty list with stable headers; loading/error feedback remains
in the Bottom Bar. Only visible rows are formatted. Record activation into future
View/Edit Pages remains deferred; those are modes of one Record Page Type.

## Declared entry and History behavior

Owner-issued Target carries source, destination, optional Cross mode,
`EntryBehavior` and `ForwardPolicy`. Entry behavior is independent of operation:

- Exact (default) reaches the specified Location without remembered extension.
- Resume asks the destination once for an optional complete descendant Location,
  after obtaining its live or factory-restored instance. No supplied continuation
  means the Exact destination. The result must retain the declared prefix.

The destination interprets its own saved state; Manager does not interpret domain
payloads, recursively invoke Resume or impose a universal fallback. Explicit
prefixes cannot be redirected to another branch. Factories and restore do not
initiate navigation. A missing destination is constructed independently; host
retains it and composes necessary presentation without choosing Current Location.
Resolution and continuation preparation precede hosting and final commit.

| Operation | History effect |
| --- | --- |
| Down / Up | Replace current entry and discard Forward; no appended return entry |
| Cross Push | Preserve source, discard Forward, append completed destination |
| Cross Switch | Replace current entry; discard Forward by default |
| Explorer cursor Cross Switch | Replace current entry; explicitly preserve Forward |
| History Back / Forward | Move cursor to the exact saved Location; preserve the sequence |

History remains `deque<Location>` with a cursor; equal Location values may occupy
independent entries. The selected entry equals Current Location after commit.
Transitions never copy the whole History deque. Replacement prepares one Location;
Push provisionally appends one entry, removing it if hosting fails. Back/Forward
updates the cursor without copying unrelated entries. Transition-local strong
references protect live objects; weak resolution caches do not own the UI.
Factory/resolution/host failures do not commit Current Location or History.

History Start is a separate immutable Browser/TopBar/Logs Root
fallback, not a protected first deque entry. Startup still focuses TopBar.
**TODO(Navigation), NAV-ANCHOR:** Reconsider/replace this initial anchor when Main
Page is designed. Automatic skipping of confirmed-invalid History destinations
remains deferred; an exception is not proof of deletion. Ordinary Up is Exact and
skips non-visitable ancestors. Escape invokes Shell's centralized Contextual Back;
from current browsing contexts this performs Up, and TopBar consumes it as a no-op.

## Session preservation and reconciliation

`StatePreservation` directly stores unit-defined payloads without Location/History/domain knowledge.
A live eligible UI unit owns its member payload. Destruction moves that payload
into its Slot; its factory calls restore, consuming and clearing the Slot. A
surviving instance is reused without restoration. TuiShell owns the session-level
`StatePreservation` facility, alongside Navigation Manager. Eligible logical units
under pages implement `IStatePreservable` (`preserve()` and `restore()`). Static constructors associate their unit declaration's address with a typed
payload; a mismatched payload type is rejected. StatePreservation treats the
address as opaque and stores entries in a vector with linear identity lookup.
It has no strings, hash table, or knowledge of navigation declarations.
Empty entries are prepared during construction; preservation and consuming restoration
operate directly on the manager without allocating. Payload definitions belong to their owning UI units. BrowserPage, TopBar and each
Explorer have their own Slots. Internal composition helpers and ListView do not
receive independent Slots merely because they are components. There is no global
registry, per-virtual-position map or requirement to retain UI.

Each Explorer preserves one Last Visited Location and its list interaction state;
TopBar preserves its cursor and displayed Explorer. BrowserPage preserves its
subordinate Explorer choice and supports Resume through TopBar to that Explorer.
Non-visitable containers may be Resume entry points, provided the completed
destination is visitable; Exact cannot commit such a container. Preserved Locations contain
semantic Anchor identities with static construction declarations. They retain no
session services; reconstruction supplies the current session explicitly.
Explicit navigation overrides remembered navigation values. Ordinary applicable
presentation state remains. Manager's provisional positions_/BrowserPosition store
has been removed; History still independently owns complete Location snapshots.

A successful contents response can establish that a remembered entry disappeared;
Explorer falls back to its enclosing scope. NotFound for the opened Directory
falls back to its Explorer Root. The Event Loop performs this reconciliation after
completion, outside rendering and transition callbacks. Transient IPC, query and
construction errors do not prove deletion or trigger automatic fallback. Result
changes reconcile item identity first, with a bounded cursor index as presentation
fallback. Ordinary cursor movement and redraw do not repeatedly scan unchanged
contents. Slot payloads use non-throwing moves; destruction of an unhosted prepared
instance returns restored state through the ordinary preservation lifecycle.

Implementation entry points: [Manager](../../app/src/tui/logic/navigation/navigation_manager.cpp),
[Explorer UI](../../app/src/tui/pages/browser/explorers/explorer.cpp),
[browsing model](../../app/src/tui/logic/browser/explorer_model.cpp),
[LogsExplorer](../../app/include/tui/pages/browser/explorers/logs_explorer.hpp),
[MemosExplorer](../../app/include/tui/pages/browser/explorers/memos_explorer.hpp),
[TodosExplorer](../../app/include/tui/pages/browser/explorers/todos_explorer.hpp),
[ListView](../../app/include/tui/components/list_view.hpp),
[State Preservation](../../app/include/tui/logic/state/state_preservation.hpp).
