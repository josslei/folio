# Current development status

**Status:** living capability/limitation summary after Phase 4.4a and initial
Phase 4.4b Frontend integration. Update when
capabilities or verification change; milestone reports do not override this page.
The [Catalog/concurrent Access design](plans/catalog-concurrency.md) and Normal
Consistency Check/Refresh are implemented. Paired-session Push transport now adds
independent delivery/ACK, bounded invalidations, request-time retention, Edit Lock
cleanup notifications and Report-stage fatal availability delivery. Browser query
invalidation and the first read-only Record Viewer are integrated; unfinished
Editor/reconnection work from Phase 4.4b is assigned to NA and NR-Draft in the
[Work Package roadmap](roadmap.md). The
[cleanup sequence](documentation-harness-plan.md) records preceding harness work.

## Domain integration and Phase 4.4b pause

Phase 4.4b TUI implementation remains paused as an independent phase. Domain
documentation integration is accepted as the working design baseline; the next
major implementation WP is DF, pending its dedicated design review and authorization.
The implemented Browser, semantic Navigation, State
Preservation, read-only RecordPad/Metadata Drawer and verification history remain
valid work. Editor, Save/Discard, close lifecycle, reconnection and all existing
TODO identifiers remain unfinished work, not cancelled scope.

The [domain specification](../domain/records.md) covers Log, Document, TODO, Event
and Habit. Current code still implements Log/Memo/Todo and Directory. Owner,
Composition, universal Tags, structured content/Commands, Action History,
Event/Habit, recurrence/quota, Agenda and Semantic Editing are not implemented.
Normal/Protected/Hidden values exist; secure Vault persistence does not.
The [coverage/migration plan](plans/domain-integration.md) records reuse and gaps;
the [decision register](plans/domain-decisions.md) separates accepted direction,
candidates and future design. Documentation integration establishes no new runtime
verification or implementation authorization.

## Planning baseline

The [roadmap](roadmap.md) now uses Work Packages and provisional product milestones.
Foundation-first DF includes real Ownership/Composition validation; Event/Habit
need not be implemented in DF. A usable Normal Log/Document/TODO application is the
first product outcome, with scoped Recovery, lifecycle and Editor/draft safety.
Full temporal/semantic capabilities, Vault and sync do not block initial use.
This is accepted sequencing, not evidence of implementation or a finalized DF plan.
Current capabilities and verification below are unchanged.

## Capability snapshot

| Area | Current state |
| --- | --- |
| Core and Normal Storage | Implemented independent models, authoritative files, Catalog/Index and durable Session Marker |
| Runtime | One Backend, multiple Frontends, ownership, event-driven IPC, shared bounded admission, short coordination, concurrent Access and sequential Mutations |
| Public Access | Browse, scoped metadata query, Directory listing, typed Record loading |
| Normal Mutations | Create/Update/Move, Directory Create/Rename and immediate Todo status changes |
| Catalog maintenance | Generic low-cost Check, unified Scoped/Full Refresh, atomic reconciliation, Full Refresh execution sharing |
| Editing control | Connection-owned Entry Edit Locks with accepted-work lifetime retention |
| Configuration/Logging/I/O | Shared factory-template Configuration, process spdlog and byte-oriented atomic file operations |
| Frontend | Directory-aware asynchronous Browse, typed Explorer positions, generic ListView, Exact/Resume, session preservation, Forward-preserving cursor navigation, themes and 80×24 fallback; read-only Record Viewer/Metadata Drawer integrated; Editor, close lifecycle and History Back binding remain unfinished |
| Push | Independent Request/Push connections, receipt ACKs, bounded invalidations and Report delivery; Browser query invalidation integrated, complete editor/UI reactions and reconnection deferred |
| Not implemented | Persistent Draft/compound Recovery, Delete/Trash, Vault and Git Sync |

## Verification evidence

The [browsing verification](reports/browsing-verification.md) records the Explorer,
ListView, entry-policy and session-preservation changes and their scoped checks.

The [Push verification record](reports/push-notifications-verification.md) records
451 regular tests passing on macOS Debug, focused repetition and native timing
limitations. Linux/Windows, ThreadSanitizer and opt-in resource verification are
not claimed for this change.

The [Catalog maintenance verification record](reports/catalog-maintenance-verification.md)
records 435 regular tests passing on macOS Debug after Check/Refresh integration.
Linux/Windows, ThreadSanitizer and the opt-in resource suite were not verified in
that change. Current Viewer capabilities are described in the
[RecordPad contract](../contracts/record-pad.md); Editor and reconnection remain deferred.

The [Steps 5–6 verification record](reports/concurrent-access-verification.md)
reports the initial 416-test baseline and shared-pool follow-up (418 regular
tests passing on macOS), with resource-limit checks, repeated
concurrency checks and scoped Catalog-retention measurements. Linux/Windows and
ThreadSanitizer verification are not claimed.

Prior implementation sessions reported 400 regular and 7 opt-in resource-limit
tests passing on macOS after the AccessOrchestrator refactor. This is a prior
verification snapshot, not a fresh run or an automatically maintained count.
The [earlier 4.3a report](reports/normal-mutations-verification.md) records its
then-current 399/7 result; the [failure-containment audit](reports/backend-failure-containment-audit.md)
records its earlier scope and 378-test result. Counts describe different snapshots.
Documentation reorganization itself does not establish new runtime verification.
Linux/Windows native execution and actual power-loss verification remain pending.

## Safety audit completion

BACKEND-01 is completed for the reviewed Normal paths, with 4.3a mutation
integration follow-through. See the [audit report](reports/backend-failure-containment-audit.md)
for scope, evidence and limitations. Future operations require their own checks;
this is not proof against arbitrary hangs or resource exhaustion.

## BACKEND-02 — Preventable-hang review and agreed limitation

**Review performed / Not Guaranteed:** Inspection of current executor, IPC,
shutdown, Storage loops, and I/O progress handling found no confirmed
preventable-hang defect. Existing request coordination/IPC/lifecycle tests passed on macOS;
this is not proof that all hangs are excluded or native Linux/Windows verification.
Fix concrete preventable hangs when identified. Follow the
[agreed unpredictable-hang boundary](../contracts/backend-lifecycle.md#unpredictable-hangs--agreed-limitation):
operation completion and shutdown duration are not bounded, no unsafe thread
termination or finalization is permitted, and unconfirmed Mutations are not
replayed. Watchdogs, progress tracking, automatic termination, and new timeout
policies are not scheduled. This supersedes the earlier TODO proposing stall
detection in the next runtime subphase; reopen only for a concrete requirement
and design review.

## Platform release verification policy

Linux native runtime verification remains pending and should run when an
environment is available. Windows implementation may remain runtime-unverified
until release preparation. Native process/IPC/security/shutdown verification is
a gate for claiming Windows support, not a requirement to delay every platform's
first release. If Windows cannot be verified and corrected in time, omit Windows
support from the first release. No platform code is removed by this decision;
macOS results and cross-compilation do not establish native Windows correctness.

