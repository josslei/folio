# Journal abstraction

**Status:** approved R1 abstraction; standalone native Journal foundation implemented.
This document owns the Journal abstraction within [Backend Recovery](backend.md), subordinate to
the [RC Catalog](catalog/README.md). Capability descriptions are not finalized C++
interfaces or a persisted schema. The selected native API, ownership, format,
persistence, concurrency and reclamation protocols are owned by the
[implementation design](journal-implementation.md), which distinguishes verified
capabilities from platform limits and deferred integration.

## Purpose and vocabulary

The Journal manages persistent information associated with persistent work:
establishment, retention, access, extension and eventual reclamation. It is neither
a transaction engine, business executor, scheduler, diagnostic logger nor mandatory
repository of complete business data. It cannot independently decide business
fulfillment. Its scope includes future planned continuation across runtimes, such
as unfinished batched work across orderly shutdown, without selecting Batch
contracts, workflow management or scheduling now.

| Term | Meaning |
| --- | --- |
| Journal | Persistent information management infrastructure |
| Ticket | Independently identifiable persistent work-associated object |
| Ticket Handle | Runtime object providing access to a Ticket |
| Journal Event | Logical event establishing or extending persistent Ticket History, including lifecycle transitions |

Entry and Record retain their existing domain meanings and are not Journal object
names. Physical encoding vocabulary is deferred; Journal Frame is only a possible
candidate.

## Identity, information and compatibility

Ticket Identity is independent of Record Identity, Entry Identity, MutationId and
Process Identity. D31 left representation and generation open; the foundation now
selects independent UUIDs and explicit Event association in the linked implementation design.

The minimal conceptual information comprises Ticket identity, `dispatch_key`,
Journal format version and business-owned payload information. This is not a
persisted schema and adds no speculative lifecycle metadata. The dispatch key
identifies corresponding business processing logic, not a function pointer, class
name or implementation location. The Journal need not understand its business meaning.
Journal-managed representation and opaque business payload remain distinct: Journal
owns its representation compatibility; business modules and codecs own payload
compatibility.

## Append-only ordered Ticket History

A Ticket accumulates persistent information through Journal Events. Ordinary
operations cannot modify previously established Events or their protected information
in place. Logical work state can change without rewriting that established history.
This requires neither Event Sourcing, deterministic replay, complete execution
history nor progress Events for every operation. Initial establishment followed by
closure can suffice.

Business modules choose required information. Opaque payloads need not be full data
copies, snapshots, standardized business events, every execution step or a universal
progress representation. Required durable information may be protected elsewhere;
the business module must establish the protection required by its RCs.

Journal infrastructure supplies appropriately ordered, accessible history with
well-defined integrity and completeness semantics. It associates Events with Tickets,
preserves required ordering, validates Journal lifecycle constraints, recognizes
malformed, incomplete or unsupported representations, and avoids false claims of
complete history or enumeration. Business modules interpret payload history.
Reusable history utilities require demonstrated common needs; no mandatory reducer,
replay or aggregation framework is selected. Physical ordering, framing, integrity
verification and incomplete-write handling are selected foundation details in the
linked implementation design. Indexing and further history-access optimization
remain separate design work.

## Minimal lifecycle and closure

The logical lifecycle is **Open → Closed**. Opening establishes a Ticket under
applicable durable establishment semantics. Open Tickets permit appends. Explicit
durable closure terminates persistent work management; Closed Tickets cannot be
reopened or ordinarily appended to. Subsequent work may establish a new Ticket.
These states prescribe no persisted enum, marker, layout or encoding.

Close is not business success. Business logic may authorize closure only when all
applicable responsibilities requiring the Ticket's information have been fulfilled,
legitimately discharged or otherwise satisfied through an authorized mechanism.
The Journal reliably establishes closure but does not judge that business decision.
Successful durable closure establishes reclamation eligibility. No separate
Closed-but-not-reclaimable state, retention flag or release mechanism is selected.

An Open Ticket need not be executing. Its lifetime is independent of Process,
thread, Backend session and Ticket Handle; it may remain Open across abnormal
interruption or orderly shutdown. No generic Pause, Suspend, Resume or Reopen Event
is introduced. Business-specific deferral, scheduling, continuation and authorization
information belongs to the business module. Ticket existence does not establish RC
activation; actual contractual conditions do. Deferral cannot excuse applicable
progress duties.

## Maintenance and reclamation

Closure permits but does not require immediate physical reclamation. Reclamation
and compaction are planned maintenance, separate from ordinary operations, without
unpredictably expensive implicit maintenance side effects. No continuous scanning
or maintenance worker is assumed. Design must minimize unnecessary runtime overhead
while accounting for storage availability and reliability requirements.

Append-only logical history permits safe physical reorganization. Maintenance must
preserve still-required information, ordering and integrity. Initially, partial
reclamation within Open Tickets is unnecessary; prefer whole-Ticket reclamation
where appropriate after legitimate closure. Completed histories need not be retained
permanently. Scheduling, triggers, eligible-Ticket retention, physical reclamation,
segmentation, rotation, compaction, resource limits and crash-safe maintenance
protocols were deferred by D31. The foundation now implements explicit whole-Ticket
single-file reclamation; scheduling, retention, compaction and resource policy
remain deferred.

## Diagnostic and privacy boundary

The [Diagnostic Logging System](../../contracts/logging.md) records runtime diagnostics;
the Journal protects persistent work information. Logs may describe Journal lifecycle
and maintenance activities but must not automatically copy complete business payloads.
Emit relevant diagnostics when activities occur, rather than reconstructing them
from reclamation. Successful logging is not a reclamation prerequisite.

Diagnostic logs are not authoritative recovery data, completion evidence or a
historical outcome ledger. Future reliable long-term business history needs its own
requirements; neither Journal nor ordinary diagnostics implicitly supplies it.
Preserve privacy and future Vault constraints, including protection of sensitive
durable information, without selecting a Vault Journal representation.

## Interface direction

Access is Handle-based. Logical Ticket identity alone does not justify a separate
public identity-based management interface or extra management layer. Required
capabilities are durable establishment, append-only extension, access to existing
Tickets and ordered history, explicit durable closure, enumeration with appropriate
completeness semantics, and planned maintenance.

D31 intentionally left signatures, ownership and concurrency open; earlier illustrative
interfaces did not select an API. The [foundation design](journal-implementation.md)
now records actual signatures and handle semantics, selected with the Persistence
Protocol. Journal and its Ticket access objects encapsulate identity allocation,
sequence management, lifecycle checks, persistence, synchronization and evidence.
Callers do not manage Event paths, temporary artifacts or persistence protocols.
The [remaining design work](../../development/plans/recovery.md#remaining-r1-design-work)
tracks remaining service-safety/orchestration and business integration; D34 implements
[Command capabilities and POSIX lifecycle provisioning](backend.md#runtime-instance-and-provisioning).
