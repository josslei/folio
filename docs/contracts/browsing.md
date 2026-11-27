# Frontend browsing, navigation entry and preserved state

**Status:** implemented browsing slice of Phase 4.4b. Record editing,
automatic navigation Checks, maintenance controls and a History Back keybinding
remain deferred. History Back/Forward operations exist; the dedicated Back binding
must be selected before implementation. Escape remains Contextual Back.

[Domain organization and Views](../domain/records.md#physical-organization-and-views)
keep physical browsing, business Ownership and presentation separate. Expanded
Record Types and functional Views reuse this navigation architecture; domain
Ownership is not a Navigation parent. Coverage and the Phase 4.4b pause live in
[development status](../development/status.md#domain-integration-and-phase-44b-pause).

## Responsibilities and identity

Navigation Manager owns semantic Current Location, History and transition commit.
The semantic hierarchy, FTXUI composition and History are distinct structures.
Navigation is a forest: each Page is the unique root of its own semantic tree.
The first Location segment identifies that Page; Shell hosts the trees without
contributing a semantic parent or Location segment. Page instances may be destroyed
and reconstructed without changing the root identity.
Static `UnitDeclaration` objects identify logical units and hold construction
function pointers. A default unit accompanies each static Description; distinct
unit declarations may use the same C++ class and construction function. Anchors
carry declaration references, never session-capturing factories. At construction,
Manager supplies `ConstructionContext` with the session services and exact unit
identity. Owners declare children statically; no instance-time child binding is
required. Dynamically created logical units would require additional stable
identity and are outside this implementation. BrowserPage is currently
structural and non-visitable. Its three Explorer Section Roots are direct semantic
children. Each Root is presented by its corresponding TopBar section; Exact Root
activation focuses that section. TopBar itself is a non-Navigable UI owner, with
no separate Anchor or Location segment.

```text
BrowserPage (unique tree root; structural, non-visitable)
  LogsExplorer / DocumentsExplorer / TodosExplorer (Section Roots on TopBar)
    typed browsing positions (same live Explorer object)

RecordPadPage (another unique tree root)
  Record Content
    Metadata Drawer
```

Each Explorer is Navigable and owns its type-specific browsing behavior. Its
composed `VirtualSubtree<BrowsePosition>` supplies typed action machinery;
Explorer resolves its virtual positions to the same retained owner. The generic
capability also supports aliasing publication for other owners. No per-position
UI object, virtual-node registry or separate browsing layer is required.

`ListView` is a reusable ComponentBase, not INavigable. Consumers register columns,
cell callbacks, preferred widths, alignment and interaction callbacks. It handles
cursor input, highlighting and scrolling. It supplies header/row elements to
[ColumnLayout](../../app/include/tui/layouts/column_layout.hpp), which uses the assigned width for allocation, alignment, spacing
and clipping. That layout accepts arbitrary elements and owns no list behavior.
Column display priorities remain a future extension.
Explorers supply item identity, display content, activation and reconciliation.
Their member payload owns ListView interaction state; ListView has no separate Slot.
`TopBar` retains its three lazy Explorer instances, while `BrowserPage` declares
and resolves them as direct semantic children. BrowserPage hosts factory-created
Explorers by arranging that retention, and mounts the active Explorer in an
ordinary FTXUI content container after commit. Ownership need not mirror the
semantic forest. Each concrete Explorer has
its own header/source and configures its ListView columns and domain rendering;
the shared Explorer UI base composes ListView and bridges the navigation and
preservation interfaces. Its owned `ExplorerModel` under `tui/pages/browser/explorers/`
holds live browsing state, interprets positions, and performs selection and
navigation reconciliation. The model owns no UI objects or concrete Pages; its
preservation payload includes the generic `ListView::State` value type.
`BrowsePosition` and the Browser section discriminator live under
`tui/pages/browser/`, shared by TopBar and Explorers within the Browser Page.
These supporting classes remain Browser-specific despite separating rendering
from nonvisual behavior. Concrete UI identity mapping stays on Explorer. Shared date/time text
conversion lives under `frontend/time/`, shared by Frontends. The current
local-time helpers explicitly use the OS timezone at the supplied instant;
UI callers choose placeholders for unavailable values. Configurable timezone
selection remains deferred (TIME-01).

## Browsing positions and input

Explorer class Anchors identify reachable Section Roots without extra fabricated
Root IDs. `BrowsePosition` distinguishes a highlighted Record entry, a highlighted
Directory entry, and an opened Directory scope. These are semantic roles, not
separate components or nested domain Directories. Directory nesting is unsupported;
Document and Todo Directories are implemented, and Logs have no user Directories.

Highlighting a Directory stays in the parent list. Enter opens its scope beneath
the highlighted Directory position. Structural Up from that scope returns to the
parent list with that Directory selected. An opened scope can contain a highlighted
Record position. Exact Section Root or scope destinations need not highlight an
entry; list presentation retains its cursor index for subsequent interaction.

Explorer cursor movement declares Exact Cross Switch with Forward preservation.
TopBar cursor movement changes keyboard focus only; Enter or mouse activation
asks BrowserPage to declare Cross Switch with Resume to the selected Explorer.
A remembered descendant activates the list; without one, an already loaded,
nonempty Root supplies its retained/default cursor row. Empty/pending contents
remain at the Root, which activates its TopBar section. Tab/Down from a focused
section enters its displayed list and selects the retained cursor row through ordinary cursor navigation; first entry
uses the first row. Tab out of content explicitly targets the same Explorer Root.
Rendering and Exact Root navigation do not select an entry on their own.
Mouse tab activation preserves the TopBar keyboard cursor, independently of the
selected section. While a descendant is loading, rendering does not move logical
focus to a Root or change Current Location.

Browse uses the Backend's metadata-only `browse(DirectoryRef, RecordOrder)` API,
not AllScope queries or Record body Loads. Roots show Directories first followed
by Root Records; opened Directories show immediate Records. Query identity is the
Explorer type plus opened Directory, not the highlighted entry. Cursor movement
within unchanged contents must not submit another Backend request. Pending
contents render an empty list with stable headers; loading/error feedback remains
in the Bottom Bar. Only visible rows are formatted. Enter opens a Record through
Exact Cross Push into the [Record Viewer](record-pad.md); editing remains deferred.

## Declared entry and History behavior

A structural child declaration uses the declaring owner's Context depth for its
destination prefix and retains the complete current path as its source. An owner
can therefore enter one of its children while a virtual descendant is current,
without an intermediate transition. Manager still rejects stale source paths.
RecordPad uses this to open Metadata from an explicitly addressed Text child.

Owner-issued Target carries source, destination, operation (Down or Cross),
`EntryBehavior` and `HistoryPolicy` (Push/Replace plus `ForwardPolicy`). Entry behavior is independent of operation:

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
| Down / Up | Default: replace current entry and discard Forward; explicit History policy may override |
| Cross Push | Default: preserve source, discard Forward, append completed destination |
| Cross Switch | Replace current entry; discard Forward by default |
| Explorer cursor Cross Switch | Replace current entry; explicitly preserve Forward |
| Metadata Drawer Down / Up | Replace current entry; explicitly preserve Forward |
| History Back / Forward | Move cursor to the exact saved Location; preserve the sequence |

History policy is independent of structural/cross destination resolution and Exact/Resume.
Static, dynamic and VirtualSubtree declarations expose entry behavior and History policy.
Legacy CrossMode helpers translate to that policy; Target stores operation identity
separately and Manager does not infer it from Push/Replace. Up accepts History policy
and entry behavior directly; its default remains Exact. Push with Forward preservation inserts
the destination immediately after the cursor, retaining the following sequence.
History remains `deque<Location>` with a cursor; equal Location values may occupy
independent entries. The selected entry equals Current Location after commit.
Transitions never copy the whole History deque. Replacement prepares one Location;
Push provisionally appends one entry, removing it if hosting fails. Back/Forward
updates the cursor without copying unrelated entries. Transition-local strong
references protect live objects; weak resolution caches do not own the UI.
Factory/resolution/host failures do not commit Current Location or History.
Every successful transition notifies the destination after commit, including an
equal Location or a different History entry with the same Location value. This
allows explicit entry addresses to be reapplied after local cursor movement;
`Result::Unchanged` describes Location equality, not skipped destination activation.
Local Record cursor movement itself does not request a transition.

History Start is a separate immutable Browser/Logs Root
fallback, not a protected first deque entry. Startup still focuses TopBar.
**TODO(Navigation), NAV-ANCHOR:** Reconsider/replace this initial anchor when Main
Page is designed. Automatic skipping of confirmed-invalid History destinations
remains deferred; an exception is not proof of deletion. Ordinary Up is Exact and
skips non-visitable ancestors. Escape invokes Shell's centralized Contextual Back;
it performs ordinary Structural Up in the Browser tree. From a highlighted Root
row, its immediate parent is the Explorer Root, whose activation focuses the
matching TopBar section. There is no intervening unfocused Root or Page-specific
Escape path-skipping. From an opened Directory scope, Up returns to its highlighted
Directory entry in the parent list. A highlighted Record inside that scope first
returns to the scope itself, following its declared parent. At an Explorer Root,
Up/Escape is a no-op because BrowserPage is not visitable. Ordinary Back replaces
the current History entry and discards Forward by default; History Back remains
independent. Exact Root Locations stay reachable.

## Session preservation and reconciliation

`StatePreservation` directly stores unit-defined payloads without Location/History/domain knowledge.
A live eligible UI unit owns its member payload. Destruction moves that payload
into its Slot; its factory calls restore, consuming and clearing the Slot. A
surviving instance is reused without restoration. TuiShell owns the session-level
`StatePreservation` facility, alongside Navigation Manager. Eligible logical units
under pages implement `IStatePreservable` (`preserve()` and `restore()`). Navigable
units associate their static declaration's address with a typed payload; the
non-Navigable TopBar uses a distinct stable logical identity supplied by
BrowserPage. BrowserPage construction arranges its consuming restore. An identity
is not a UI-instance address or necessarily a Navigation declaration. A mismatched
payload type is rejected. StatePreservation treats the address as opaque and stores entries in a vector with linear identity lookup.
It has no strings, hash table, or knowledge of navigation declarations.
Empty entries are prepared during construction; preservation and consuming restoration
operate directly on the manager without allocating. Payload definitions belong to their owning UI units. BrowserPage, TopBar and each
Explorer have their own Slots. Internal composition helpers and ListView do not
receive independent Slots merely because they are components. There is no global
registry, per-virtual-position map or requirement to retain UI.

Each Explorer preserves one Last Visited Location and its list interaction state;
TopBar preserves its cursor and displayed Explorer. BrowserPage preserves its
subordinate Explorer choice and supports Resume to that direct Explorer child.
Exact Root activation updates Current Location and list highlighting, while
retaining the Explorer's remembered descendant for a later Resume. Proven-invalid
preferences are cleared by explicit reconciliation, not repeatedly resumed.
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
[browsing model](../../app/src/tui/pages/browser/explorers/explorer_model.cpp),
[LogsExplorer](../../app/include/tui/pages/browser/explorers/logs_explorer.hpp),
[DocumentsExplorer](../../app/include/tui/pages/browser/explorers/documents_explorer.hpp),
[TodosExplorer](../../app/include/tui/pages/browser/explorers/todos_explorer.hpp),
[ListView](../../app/include/tui/components/list_view.hpp),
[State Preservation](../../app/include/tui/logic/state/state_preservation.hpp).
