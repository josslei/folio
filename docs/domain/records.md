# Records and shared properties

Folio is a personal, cross-device information and journaling system. Its design
unifies shared system capabilities while preserving distinct business semantics.
Markdown, independent files, structured queries and optional user-initiated LLM
access support long-term use without depending on Org syntax or an LLM.

This document owns Record categories and properties. [Ownership](ownership.md),
[content and relations](content.md), [time](temporal.md), and
[lifecycle](lifecycle.md) own their shared semantics. Implementation coverage and
compatibility live in the [integration plan](../development/plans/domain-integration.md);
questions and future work live in the [design register](../development/plans/domain-decisions.md).
These design documents do not define current C++ signatures or persisted schemas.

## Entry and Record

An Entry is an independently identifiable persistent Folio object. Record is the
content/business category comprising Log, Document, TODO, Event and Habit.
Directory is a distinct Entry category. These conceptual categories require no
universal C++ base class.

Every independent Record has an authoritative UUID, its own authoritative file,
an Owner, Privacy, Created and Modified information, universal Tags, and applicable
system-defined and Type-specific properties. UUID remains stable through physical
moves and ownership extraction. Files are authoritative; Catalog/Index are
rebuildable projections. Reuse the identity, persistence and coordination mechanisms
in the [Storage contract](../contracts/storage.md), not a parallel data authority.

Checkboxes, Habit Check-ins, Markdown headings and generated Event Occurrences
are internal data or derived values, not independent Records. They have no
independent Record UUID or file.

## Properties, Metadata and Tags

Common Record data and behavior use composition-based reuse. A shared component
covers identity, Title, Created/Modified contexts, Privacy, Tags and applicable
ownership information, including local invariants and reusable behavior rather
than only a passive field bundle. Type-specific domain behavior remains independent;
property reuse does not justify a polymorphic Record base class. Domain Objects,
Snapshots and Metadata projections retain distinct purposes. Directory membership
is not universal Record data. Concrete C++ interfaces remain for design/code review.
Ownership information obeys the [single-authority rules](ownership.md#ownership-authority);
common composition does not require a persisted authoritative Child-side Owner field.

System-defined properties, user-defined structured information and content are
useful distinctions without requiring an elaborate Metadata taxonomy. Identity,
Owner and temporal information remain important properties regardless of the
final Metadata boundary. Structured content is not automatically Core Metadata.
[Structured information](content.md#structured-information) owns user-authored blocks.

| Property | Applicability |
| --- | --- |
| UUID, Owner, Privacy, Created, Modified, Tags | All Record Types |
| Title | Content/business presentation; no general nonempty-title invariant |
| Log Date | Log only, independent of Created |
| Directory | Document and TODO; no user Directory for Log |
| Task state, priority, notes, Scheduled, Deadline | TODO |
| Occurrence and cancellation | Event |
| Cadence and Check-in History | Habit |

Event/Habit Directory applicability and remaining property policies are tracked
in the [design register](../development/plans/domain-decisions.md#properties-and-organization).
Created and Modified use the technical time contexts described in [time](temporal.md).
They must not be omitted from format evolution or treated as revision tokens.

Tags are one universal Record capability. All five Types reuse the shared Tag
value representation and associated serialization/query mechanisms. A Type must
not acquire an independent Tag implementation. Global Tag management is distinct
from storing Tag values; its scope belongs in the design register.

## Log

Log is daily/time-oriented writing, not merely a Document with a date. It supports
continuous editing, Markdown, shared Tags and structured Folio information.
Multiple Logs may belong to the same calendar date. There is no mandatory daily
creation or date uniqueness invariant. Log Date is editable and independent of
Created.

Only Root owns Logs. A Log can own permitted subordinate Records, retaining their
meaningful creation and later business facts in its content. Created subordinate
Records have independent UUIDs/files. Not all structured Log information needs to
become a Record. Time-based browsing remains a first-class Log use case.

## Document

Document is general-purpose Markdown content and organization: research, ideas,
technical documentation, meeting notes, reference material and long-term plans.
A project can be a Document owning other Records rather than a new Record Type.
The former Memo implementation supplied the initial content, Tag and Directory
capabilities; their current evolution is owned by the integration plan.

Markdown content includes headings, paragraphs, lists, tables, code, blockquotes,
images, TeX/math and links. Headings form an internal outline, without Record UUIDs
or Ownership. Section links use URI fragments. Folding, outline navigation,
section focus and TOC are Viewer capabilities, not new Domain entities.
Document uses shared Tags and structured information.

Resource/attachment management, export/publishing and alternative Viewer layouts
are retained in the [future-work register](../development/plans/domain-decisions.md#deferred-features).
Content capability direction does not imply a renderer or attachment format.

## TODO

TODO provides task-specific services rather than arbitrary nested organization.
It retains title, optional notes, None/Low/Medium/High priority, task lifecycle,
and Directory capability. Empty titles remain valid; frontend input guidance is
separate from a Domain invariant. Scheduled and Deadline use [shared time](temporal.md).

Simple ordered Checkbox items have content and a completion flag, without an
independent UUID, file, lifecycle or Browser/Agenda listing. They replace the
concept of nested independent TODO Records. Complex task organization uses
Document plus TODO. The former embedded Subtask model supplies this implementation
foundation and is now represented as Checkboxes.
TODO is a composition leaf but can issue applicable Commands against other Records.

## Event

Event describes something happening or scheduled to happen, not a dated TODO.
Occurrence Start is required; End is optional, allowing point Events. Date-only,
timed, interval and multi-day semantics belong to the shared temporal model.
Do not require separate Planned/Actual pairs. Changed times may be modified while
relevant historical facts remain in their context.

Recurring Events generate virtual Occurrences with no independent UUID or file.
Individual occurrence boundaries and whole-series boundaries are distinct.
Cancellation uses the shared business lifecycle, not deletion.

## Habit

Habit is a long-term behavior Record with temporal rules, authoritative timestamped
Check-in History and derived consistency analysis. Checking in does not complete
the Habit or change its Active status. Check-ins are internal Habit data.
They can be issued from Habit Browser, Agenda or a Command in a Log without
copying Habit information into that Log.

Habit uses the [shared recurrence infrastructure](temporal.md#recurrence-and-quota)
for calendar recurrence, interval recurrence with minimum/maximum behavior and
periodic quota. Weekly N-times goals and basic consistency visualization are MVP
requirements. Progress, streaks, consistency, missed opportunities and consistency
graphs are derived from cadence and Check-in History, never competing authority.
A Habit may originate under a permitted Log and later be extracted to Root.

## Physical organization and Views

Directory, Ownership and Views have separate responsibilities. Directory is an
independently identified, UUID-backed physical folder with persisted metadata and
a logical display name. Organization is single-level; a deep ownership tree does
not authorize nested physical Directories. Record membership is independent of
Owner, and moving a file must not change identity, Owner or references.

Browser is a metadata-only projection of managed physical organization. It must
not load every body to list Records or become an ownership-tree viewer. Agenda
consumes Event Occurrences, TODO Scheduled/Deadline and Habit opportunities/quota
progress without creating Records. Calendar, TODO/Habit management, Query and
Document reading/editing are Views, not additional Types. Records should remain
discoverable through ordinary browsing as well as functional Views.

Catalog supplies structured identity, Ownership, Relations, Tags, properties and
temporal information for browsing, queries, Agenda and optional LLM access. Relevant content can be loaded when needed; routine use must not require
reading all bodies or involving an LLM. Index extensions require explicit coverage
review under the [integration safeguards](../development/plans/domain-integration.md#safety-and-compatibility-gates).
