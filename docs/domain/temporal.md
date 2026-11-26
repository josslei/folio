# Temporal semantics and recurrence

This document owns shared business-time meaning. [Records](records.md) explains
Type-specific use. Technical codecs remain owned by [Storage](../contracts/storage.md).
Coverage and unresolved temporal details are tracked in the
[integration plan](../development/plans/domain-integration.md) and
[decision register](../development/plans/domain-decisions.md#temporal-decisions).
Illustrative rule shapes do not establish a persisted format.

## Technical representation

Reuse `Timestamp` (`std::chrono::system_clock::time_point`), `TimestampContext`
and `DateContext`. An instant and a calendar date are distinct. Preserve available
system-clock precision rather than reducing to seconds. Contexts retain a timezone
string and optional location; persisted contexts require a nonempty timezone.
Created and Modified retain these contexts.

UTC serialization does not mean original timezone context can be discarded.
The existing text codec uses UTC `Z`, up to nanosecond fractional precision within
platform representability; numeric-offset examples cannot be fed directly into
that parser. The Index uses seconds plus nanoseconds. A timezone identifier is
context, not proof of implemented timezone conversion. Frontend display-time
support and shared business-time evaluation have distinct responsibilities; neither
belongs in TUI-only logic. See **TIME-02** in the
[Application time plan](../development/plans/application.md#shared-frontend-time--current-boundary-and-deferred-policy).

## Business meaning

| Concept | Meaning |
| --- | --- |
| Occurrence | When something happens or is scheduled to happen |
| Scheduled | When task work is planned to begin |
| Deadline | Latest acceptable completion time |

Existing Todo `DueDate` maps conceptually to Deadline; this does not rename a C++
identifier or stored field. Scheduled adds a distinct semantic property. Log Date
is a calendar affiliation, independent of Created. Timeline is a View concept.
Clocking is a separate future topic, not another name for Occurrence.

## Recurrence and quota

Event recurrence, Habit cadence and applicable TODO recurrence share structured,
extensible rule infrastructure. Avoid independent engines or an ever-growing
switch on Daily/Weekly/Monthly/Yearly fields. RFC 5545/iCalendar RRULE ideas are
useful references, without requiring its complete implementation or exact syntax.

Shared responsibilities include rule representation/validation, calendar arithmetic,
interval evaluation, recurrence generation and timezone/DST handling. No scripting
language or plugin dependency is selected. Structured extensibility preserves room
for future rules without silently deciding advanced expressions.

| Consumer | Interpretation |
| --- | --- |
| Event | Virtual Occurrences |
| Habit | Completion opportunities/windows, interval bounds, quota periods and Check-in evaluation |
| TODO | Repeated task scheduling under task-specific semantics |

Periodic Quota uses shared temporal infrastructure without being forced into an
Event recurrence model when its meaning differs.

## Event boundaries

Occurrence Start is required and End optional. Support point, interval, all-day
and multi-day meaning. A recurring series begins at its initial temporal anchor;
individual occurrence boundaries differ from whole-series boundaries. Optional
`until` bounds the series; absence means indefinite recurrence. Occurrences are
calculated dynamically, not persisted as independent Records.

No mandatory Planned/Actual pair is introduced. Complex recurrence, occurrence
exceptions, individual cancellation/rescheduling and advanced series manipulation
are retained in the design register.

## Habit evaluation

Authoritative timestamped Check-ins and cadence generate progress/consistency,
not another authoritative statistics store. MVP includes calendar recurrence,
interval recurrence (including minimum/maximum intervals), periodic quota, weekly
N-times goals and basic consistency visualization. Examples include every day,
Monday/Wednesday/Friday, every 2–4 days and at least five times each week.

Habit remains Active after Check-in. Agenda can show expected opportunities,
current/overdue windows and quota progress. Boundary rules and whether multiple
same-day Check-ins count independently remain in the design register.

## TODO and Agenda

TODO uses Scheduled and Deadline; applicable recurrence reuses shared rules.
Org `+`, `++` and `.+` are references for later task-semantics decisions, not an
approved repeating-task state machine.

Agenda consumes Event Occurrences, TODO Scheduled/Deadline and Habit opportunities
or quota progress. It creates no independent Records merely to display them.
Date-only, timezone, DST and quota-boundary semantics need coordinated definition
before serializers or generation behavior can be specified.
