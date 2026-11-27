# RecordPad and Metadata Drawer

**Status:** first read-only RecordPad milestone implemented. Editor drafts,
Save/Discard, explicit Record close/session cleanup, advanced Markdown and recovery
workflows remain deferred. Viewing and future editing are modes of one
`RecordPadPage`. The Page coordinates mode and lifecycle; View and future Edit
presentation may differ and compose useful shared components.

The [domain specification](../domain/records.md) describes expanded Record Types
and shared Tags/content semantics. The implementation details below retain current
Log/Document/Todo fields and source presentation; [coverage/migration](../development/plans/domain-integration.md)
is separate. [Semantic Editing](../domain/content.md#semantic-editing) adds a future
design topic without resuming Editor work or replacing Navigation/State Preservation.

## Page and data ownership

Explorer Enter opens a Record using Exact Cross Push. Shell retains BrowserPage
and RecordPadPage independently of which is mounted. History return reuses the
retained Page. RecordPadPage is the single logical unit for Navigation and
State Preservation across View/Edit modes. It owns
mode/lifecycle coordination, selected source snapshot, annotations, load errors,
relevance generations and latest pending Load intention. There is no separate
Record load controller or UI-owned request worker.

The Page calls the reusable Frontend `load_record()` API, which dispatches
Log/Document/Todo Loads through `BackendConnectionHandle`. The handle/session own
execution, communication and completion delivery; the Page decides whether a
result applies to its current Record and how to display it. A busy submission
retains only the Page's latest intention until communication becomes available.
Weak callbacks abandon destroyed Pages and obsolete generations cannot replace
newer destinations. The Event Loop processes completions before Push invalidation,
then asks retained Pages to process results and retry pending work. It routes
invalidations through Shell even while BrowserPage is active.

`RecordRef` and Load result types live under `frontend/access/`;
`RecordPadContent::Position` is declared in the shared content header under
`tui/pages/record_pad/`; `RecordPadPage::Position` remains a compatibility alias.
The Frontend never accesses Storage or physical locators. A loaded snapshot is
source data, not an editable draft; future editing must not turn a replacement
Load result into an implicit overwrite of draft changes.

### View, Edit and shared UI boundaries

`RecordPadView` under `pages/record_pad/` is the non-Navigable read-only content
component. It selects `LogContent`, `DocumentContent` or `TodoContent` under
`pages/record_pad/content/`, and supplies title/date and status fields to
the Page. `RecordMetadata` separately composes the Drawer fields from the snapshot. Each body owns its type-specific layout composition and uses `TextView`
for the current source presentation, scrolling and selection. The type-specific
content names are mode-neutral. Their shared `RecordText` base handles one local
title/body cursor surface; the concrete classes retain their different layouts.
Sharing their layout with future Edit controls
requires further work. This rename does not implement editable content.
Log and Document bodies display source text in different reading layouts: Log emphasizes its date and
weekday above the title, while Document begins with the document title. Todo owns its
task-detail composition, including due date, priority and Checkbox completion count.
Layout-selection policy does not belong in shared RecordPad controls. A body is reused across same-type source updates
and replaced when the Record type changes. The Page owns its reading offsets and
preservation Slot; the View borrows offsets and does not load Records, navigate or
own drafts.

`RecordPadContent` is the common RecordPad display/control component under
`pages/record_pad/`: header, mode indication, Metadata Drawer composition,
focus routing, and alert presentation. It accepts mode-specific content and
metadata bodies rather than depending on RecordPadView. It owns a
`VirtualSubtree<Position>` for content addresses and the Metadata child. The Page
bridges resolution to that capability using its existing factory and unit identity;
there is no factory, registration or preserved Slot per text position. The Page supplies fields
and weak action callbacks; controls request opening/closing metadata, and the
Page reflects the completed Navigation Location back into the shared UI. A
mode-specific address callback applies explicit cursor destinations to loaded text.

The collaboration is a diamond: RecordPadPage coordinates View-specific and future
Edit-specific presentation/interaction, both using RecordPadContent and reusable
UI where appropriate. Edit need not build on the read-only View; rendered reading
content and editable source may eventually use different components. No empty
Edit class or generic mode framework is introduced in this milestone.

Only RecordPadPage has a logical-unit declaration, construction factory and
preservation Slot. RecordPadContent, RecordPadView, its type-specific bodies and future Edit internals have
none of their own; relevant state belongs to the Page's payload. Mode changes do
not create a separate logical unit or, by themselves, a semantic History step.
Content, Text and Metadata remain virtual positions represented by the same unit.

Reusable `TextView`, `Drawer` and `Alert` remain under `tui/components/`. Sharing
only between RecordPad's modes does not make Record-specific behavior generic;
that code stays under `pages/record_pad/`. Shared controls and composition do not
create additional semantic navigation units.

RecordPadPage's single preservation payload owns reading offsets for visited
Records and the last source result. Destruction transfers the payload; the factory
consumes it into the replacement Page. Restored content can be displayed while a
new Load revalidates it after the instance was absent. In-flight callbacks and
request flags are not transferred: the old callback abandons its destroyed owner,
and the new Page submits its own pending intention after activation.
Loading and failed-load placeholders do not clamp those offsets; only loaded
content determines valid bounds. Placeholder scrolling does not alter reading state.
Its factory consumes the session Slot; destruction transfers offsets back. This is
not a second Current Location authority. Drawer visibility is always determined by
Navigation, never by restored offsets. Retention is a runtime choice, not a
requirement of the preservation mechanism. Explicit Record closure and cleanup of
inactive state are unresolved in **ALERT-03**; no Close control is exposed and Forward
truncation does not perform implicit session cleanup.

## Presentation and interaction

The Page header identifies the Record type and View mode, with the **Info**
metadata control on the same row. There is no separate
RecordPad footer: the shared Shell-hosted BottomBar displays Page-supplied type,
compact context/status alongside the global Quit hint. The Status Bar currently
has no keyboard focus targets.
RecordPadPage implements the common `Page::status_columns()` presentation
contract. Shell requests the active Page's columns uniformly; there is no
RecordPad-specific status branch or Page-feedback callback through Shell.
Connection-wide notices supplement Page content in separate columns.
BottomBar uses the generic ColumnLayout layout for all columns. The header Info
control retains Page-owned focus and input routing, including Drawer/alert blocking.
Log's reading area shows its calendar date and weekday above its title and source
body. Document uses a title-led document layout. Todo separates its completion/title,
due date and priority, Checkbox completion count, and scrolling Checkboxes/notes.
Missing due dates display an em dash. Log uses its stored calendar date without
timezone conversion. Headers, separators and the shared Status Bar do not scroll with
the body; raw source and original indentation remain intact. Content uses available
width with modest margins, not a narrow centered reading column.

The shared Status Bar shows Log's ISO date, Document's Root/Directory membership indicator, or
Todo's Active/Completed state. Directory names are not loaded for this presentation.
Shell reserves the first row for future global History Back, History Forward and
Contextual Back (the existing Escape action) controls. The Page header immediately
follows that reserved row, without an additional blank row. The header separator is immediately followed by
the first content element, with no added blank row. The body fills the remaining
space; the shared Status Bar occupies the penultimate row and the final row is a
bottom margin, also used by Browser. Record-specific type/mode controls belong in
the Page header, never the Shell navigation row.

Edit/More controls, record paging and document-progress indicators from the design
sketches are not exposed in this milestone. No Markdown parsing or link activation
occurs.
Shared `frontend/time/` helpers provide date text and explicitly OS-local
minute-resolution timestamps for existing consumers. The Metadata Drawer does not
pair these OS-local times with original timezone labels: timestamp values remain
`—` until shared Frontend timezone support is implemented (**TIME-02**). Stored
timezone/location contexts remain visible and unchanged; date-only values display
without conversion. Timestamp-valued Todo due dates also remain `—` for now.

`TextView` is a reusable non-Navigable read-only Component. View Mode displays the
cursor while text is focused. Arrows move the cursor vertically and horizontally;
the viewport follows it using the existing cursor-driven scrolling. Page Up/Down,
Home/End and mouse wheel navigate without changing
semantic Location. Tab switches between text and local controls. View Mode never
edits or implicitly enters Edit Mode. Different View/Edit cursor styles remain deferred.

### Local cursor and explicit content addresses

Record reading starts at the title. Title and body form one local cursor surface,
with no separate Tab stop between them. Down from the title enters the first body
line; Up from the first body line returns to the title. Left/Right move within the
active text, Home returns to the title start, and End goes to the last body line.
Tab/Shift-Tab switches between this surface and the header Info control. Read-only
semantics and the type-specific layouts remain unchanged. For Todo, the current
body includes the existing Checkboxes/notes presentation; independently addressed
Todo fields are not introduced by this change.

`RecordText::Cursor` identifies Title or Body and a zero-based terminal-cell
position. The Page preserves that live value as part of its Record reading state.
Arrows, Home/End, Tab, mouse focus and selection are local interaction: they do not
call Navigation Manager, change Current Location or edit History.

An explicit content destination appends a Text child carrying the cursor address
in `RecordPadContent::Position`. Its Content parent contains only Record identity;
it never embeds a cursor address. The shared content's VirtualSubtree validates the
position and declares structural actions. All such values reuse the owning Page's
construction capability; individual lines require neither UI objects nor
factories. `RecordPadPage::destination(record, cursor)` constructs an explicit
address without requiring a live destination UI. Reference/link activation
itself remains deferred.

On completed navigation, the Page records an explicit Text address in its live
reading state even when Load is pending, and RecordPadContent queues its application.
Once the
matching Record is available, the mode body applies it once, taking precedence
over restored reading state. Placeholder renders do not consume it; a later
navigation replaces the pending address. Source reloads and ordinary renders do
not repeatedly apply it. Negative or unknown-area addresses are rejected during
resolution; coordinates beyond loaded text bounds clamp using TextView's existing
bounds behavior. Addresses are cell coordinates, not byte or grapheme offsets.

Current Location and History retain the declared destination, rather than following
the live cursor. An explicit request to an equal destination still activates that
destination and reapplies its address; Location equality does not mean that the
local cursor has stayed there. Exact History return reapplies any explicit address in its saved
Location, including after reconstruction; a destination without an explicit address
retains ordinary preserved reading state.

Resume into the Content parent supplies a Text child from the Record's live cursor,
or its restored reading state after reconstruction. The Page selects the requested
Record's state before activation, even when another Record is still displayed;
RecordPadContent constructs the continuation through its VirtualSubtree. An explicit
Text or Metadata destination has no Resume extension. The existing prefix rule
remains intact: Resume never replaces an explicitly supplied cursor address.

Opening Info declares Content's Metadata child against the full current source,
including when that source ends in a Text child. It commits that Metadata destination
without an intermediate transition or text-address reapplication. Closing uses
Structural Up with Resume: Content supplies the current text position. For example,
an explicit arrival at line 10 followed by local movement to line 30 returns to
line 30 after opening/closing Info. Both Drawer actions replace the History entry
and preserve Forward; subsequent History traversal remains Exact. Retained instances
use live member state; reconstructed instances consume their preservation Slot
before Resume resolution. Restore itself never navigates.

FTXUI manages mouse selection; Shell controls, Page headers and alert buttons are
excluded from selection propagation. Completing a left-mouse selection sends only
the selected text through `TuiShell::copy_selection()`, using standard OSC52
with base64 encoding. It introduces no
Copy shortcut and uses no emulator-specific extension or OS clipboard executable.
It does not intercept the terminal's own Copy command or change native terminal
selection. Future Vim/configurable copying remains deferred.

**Compatibility limit:** OSC 52 can be ignored or restricted by terminal and
multiplexer policy; no clipboard-success acknowledgment or universal compatibility
is claimed. Native clipboard verification across supported terminals/multiplexers
is tracked as **VIEWER-COPY-01** in the linked implementation TODOs. Folio does not read the clipboard or enable clipboard permissions.

## Drawer semantics and geometry

```text
RecordPadPage (structural, non-visitable)
  RecordPadContent::Position(Content, RecordRef)
    ├── Position(Text, same RecordRef, title/body cursor address)
    └── Position(Metadata, same RecordRef)
```

`RecordRef` contains type and ID. All virtual positions resolve to the same live
RecordPadPage; malformed parent/Record/Drawer combinations are rejected during
resolution. Drawer opening uses Exact Down; its return control and contextual
Escape use Up with Resume. Both replace the current History entry and preserve Forward.
History Back/Forward restore the complete exact Location, including an open Drawer.
No intermediate Location is committed to open or close it.

The reusable non-Navigable `Drawer` component owns panel presentation, local
focus, controls and private overlay geometry. RecordPadPage supplies metadata content
and sizing, derives visibility from Current Location, and translates close
requests into Structural Up with Resume and Forward preservation. The Drawer is a
right overlay, with the underlying document's layout box unchanged.
The overlay covers the complete Page region, including its header and separator.
It begins immediately below the reserved first Shell row and ends immediately
above the shared Status Bar. Only the first row and the last two Shell rows
(Status Bar and the reserved future command line, currently a bottom margin)
remain uncovered. The underlying Page retains its full layout allocation.
At content widths below 64 columns it
occupies the full content area; otherwise it occupies 42 columns. It owns
interaction while visible; the underlying body keeps its allocation and local
cursor/selection/viewport state. The focusable right-arrow button folds the Drawer back toward the
right edge; it and contextual Escape
request the same Structural Up action.

`RecordMetadata` supplies read-only, Record-specific sections inside the common
Drawer. PROPERTIES contains Title and Privacy for all Records; Logs add Log Date,
Documents add Directory, and Todos add Directory, Pending/Completed Status,
None/Low/Medium/High Priority and optional Due Date. Log-date and due-date contexts
also retain their stored timezone/location. Privacy uses Normal/Protected/Hidden;
there is no invented Private value. No Entry ID, Directory ID or Identity section
is displayed. Directory names are resolved through the existing asynchronous
Directory Listing API after Record Load; Root denotes absent membership and `—`
denotes an unavailable name. Obsolete completions cannot replace newer Record
presentation. This query does not change Navigation or access Storage directly.

Logs, Documents and TODOs have a TAGS section with unbordered `#tag` values in wrapping
horizontal flow. CREATED and MODIFIED each retain their own
Time/Timezone/Location fields. Missing values display `—`. Section headings and
labels use semantic theme colors, with one blank row between sections, modest
interior margins, a header separator and no outer border. The Drawer explicitly applies
its theme foreground after clearing the covered cells; it does not rely on the
Shell's erased foreground or the terminal's default text color. The close control
shares the single header row rather than introducing its own bordered button. Horizontal labels align
wrapped values in their value column using existing FTXUI paragraph composition;
ColumnLayout currently clips columns rather than negotiating wrapped row heights.
The entire metadata body scrolls independently using arrows, Page Up/Down,
Home/End or mouse wheel; its scroll state belongs to the Page preservation payload.
Enter never starts editing. Future editable metadata belongs to the Record draft,
not a separate metadata editing session.

## Notifications, errors and remaining gates

Known Record invalidations trigger a Load and a brief nonmodal **Record updated**
status after replacement. Refresh/uncertain scope invalidations conservatively
invalidate loaded content; invalidation alone is not proof of corruption. There is
no external-file monitoring. Failed reloads retain the previous snapshot with
**View may be outdated** status; failed initial Loads show a clear unavailable view.

The generic non-Navigable `Alert` owns temporary focus, action presentation and
Escape consumption. Initial Load/reload errors currently offer **Dismiss** only,
without changing Location, History or the Record session. The previously focused content or control regains focus after dismissal.
Missing Records, stale locations, malformed data, unsupported formats and identity
conflicts receive distinct explanations when identified by Backend error reasons;
Backend diagnostics remain available in
the message. These failures do not authorize automatic recovery or navigation. No Refresh, Go Back, Inspect Stored Record or Editor actions are
exposed. Their approved wording and classified implementation gates are owned by
[Record alert TODOs](../development/plans/application.md#classified-implementation-todos).
Contextual Escape first dismisses alerts, then closes a Drawer, then uses the
existing exact Record History return. Record close semantics remain **ALERT-03**.
The provisional Browser/Logs History anchor and its Main Page TODO remain unchanged.

Implementation: [RecordPadPage](../../app/include/tui/pages/record_pad/record_pad_page.hpp),
[RecordPadView](../../app/include/tui/pages/record_pad/record_pad_view.hpp),
[RecordPadContent](../../app/include/tui/pages/record_pad/record_pad_content.hpp),
[Frontend Record loader](../../app/include/frontend/access/record_loader.hpp),
[TextView](../../app/include/tui/components/text_view.hpp),
[Alert](../../app/include/tui/components/alert.hpp),
[Drawer](../../app/include/tui/components/drawer.hpp).
