# Current development status

**Status:** living capability/limitation summary after Phase 4.4a, initial
Phase 4.4b Frontend integration and the corrective Domain Foundation implementation.
Update when
capabilities or verification change; milestone reports do not override this page.
The [Catalog/concurrent Access design](plans/catalog-concurrency.md) and Normal
Consistency Check/Refresh are implemented. Paired-session Push transport now adds
independent delivery/ACK, bounded invalidations, request-time retention, Edit Lock
cleanup notifications and Report-stage fatal availability delivery. Browser query
invalidation and the first read-only Record Viewer are integrated; unfinished
Editor/reconnection work from Phase 4.4b is assigned to NA and NR-Draft in the
[Work Package roadmap](roadmap.md). The
[cleanup sequence](documentation-harness-plan.md) records preceding harness work.

## DF accepted

DF was **formally accepted on 2026-11-27** following review and acceptance of the
[DF completion record](reports/df-completion.md). The structured
Command IR, generic coroutine evaluator, checked instructions, Reservations,
Ownership resolution and Revision validation form the accepted DF baseline.
Confirmed DF audit defects are closed; DF-AUD-008 remains a performance observation,
not an unresolved correctness defect. Exact nested Snapshot guard updates, TODO Tags
and Root ownership projection were separately approved. The refactor retains the
paused Editor boundary and deferred
Work Packages; it does not authorize NA, ownership-aware compound operations, Vault
or synchronization.

## DF Application foundation

The [Command System](../architecture/command-system.md) and revised
[Implementation Design](plans/domain-foundation-design.md) are implemented within
the accepted DF baseline. The codebase contains composed common
Record properties, Document/Checkbox terminology, TODO Tags, explicit Root
persistence, reusable semantic parsing and Ownership projection/validation,
content-fingerprint Revisions, immutable structured Command IR and a generic
coroutine interpreter. Production submission, Maintenance and Edit Control use the
same checked Command architecture; maintenance retains coalescing and coarse
isolation through the same resource table. One writer remains a temporary
restriction. The [completion record](reports/df-completion.md) records accepted
review closure and verification. Parallel writers, complete Owned Creation,
compound Recovery and advanced editing remain deferred under the
[DF plan](plans/domain-foundation.md). D19–D21 in the
[decision register](../architecture/decisions.md) retain approved rationale.

## Domain integration and Phase 4.4b pause

Phase 4.4b TUI implementation remains paused as an independent phase. Domain
documentation integration is accepted as the working design baseline. DF is
accepted; CAT-FACTORY-01 is closed after localized responsibility clarification and verification.
The implemented Browser, semantic Navigation, State
Preservation, read-only RecordPad/Metadata Drawer and verification history remain
valid work. Editor, Save/Discard, close lifecycle, reconnection and all existing
TODO identifiers remain unfinished work, not cancelled scope.

The [domain specification](../domain/records.md) covers Log, Document, TODO, Event
and Habit. The implemented Normal domain contains Log/Document/TODO and Directory;
Event and Habit remain conceptual Types only. Owned Creation, full structured content/Commands, Action History,
recurrence/quota, Agenda and Semantic Editing remain deferred.
Normal/Protected/Hidden values exist; secure Vault persistence does not.
The current breaking refactor needs no
Dataset migration; the [pre-v1.0 schema policy](../contracts/storage.md#pre-v10-refactor-policy)
keeps schema versions at 1 while preserving future compatibility safeguards.
The [coverage/migration plan](plans/domain-integration.md) records reuse and gaps;
the [decision register](plans/domain-decisions.md) separates accepted direction,
candidates and future design. DF verification is recorded below; later design
documents do not establish additional runtime capabilities.

## Planning baseline

The [roadmap](roadmap.md) now uses Work Packages and provisional product milestones.
Foundation-first DF includes real Ownership/Composition validation; Event/Habit
need not be implemented in DF. A usable Normal Log/Document/TODO application is the
first product outcome, with scoped Recovery, lifecycle and Editor/draft safety.
Full temporal/semantic capabilities, Vault and sync do not block initial use.
CAT-FACTORY-01 follows accepted DF and is closed.
Later Work Packages remain unstarted and require separate authorization.

## Capability snapshot

| Area | Current state |
| --- | --- |
| Core and Normal Storage | Implemented Log/Document/TODO common properties, explicit Root, authoritative files, Ownership projection, Catalog/Index and durable Session Marker |
| Runtime | One Backend, multiple Frontends, immutable structured typed Command IR, generic coroutine interpreter, trusted Instruction Contracts, scoped Reservations, event-driven IPC, shared bounded admission, concurrent Access and one temporary write worker |
| Public Access | Browse, scoped metadata query, Directory listing, typed Record loading |
| Normal Mutations | Create/Update/Move, Directory Create/Rename and immediate Todo status changes |
| Catalog maintenance | Generic low-cost Check, unified Scoped/Full Refresh, atomic reconciliation, Full Refresh execution sharing |
| Editing control | Connection-owned Entry Edit Locks with accepted-work lifetime retention |
| Revision safety | Exact-file BLAKE2b-256 tokens on affected Loads and writes; stale full replacements return NotApplied/RevisionConflict |
| Semantic foundation | Side-effect-free cmark-backed Ownership Parser, shared Composition validation and passive authoritative-state resolution |
| Configuration/Logging/I/O | Shared factory-template Configuration, process spdlog and byte-oriented atomic file operations |
| Frontend | Directory-aware asynchronous Browse, typed Explorer positions, generic ListView, Exact/Resume, session preservation, Forward-preserving cursor navigation, themes and 80×24 fallback; read-only Record Viewer/Metadata Drawer integrated; Editor, close lifecycle and History Back binding remain unfinished |
| Push | Independent Request/Push connections, receipt ACKs, bounded invalidations and Report delivery; Browser query invalidation integrated, complete editor/UI reactions and reconnection deferred |
| Not implemented | Persistent Draft/compound Recovery, Delete/Trash, Vault and Git Sync |

## Verification evidence

The accepted DF baseline was last verified on native macOS arm64 Debug on
2026-11-27: build passed, **624/624 regular tests**, **8/8 serial resource-limit
tests**, and **44/44 targeted C++ ASan/UBSan tests** passed. This includes direct
persistence bypass attempts, malformed IR, Ownership resolution/diagnostics,
Session retention and existing IPC/lifecycle regressions. Documentation and
whitespace checks passed. See [DF completion](reports/df-completion.md#final-verification-and-limits)
for scope, commands and qualification; documentation-only report cleanup does not
rerun or certify runtime behavior.

Seven unrelated pre-existing clang-format violations remain after correcting DF
formatting. Static analysis is uncertified because Homebrew clang-tidy 23.1.5
could not resolve C++20 threading types with the configured Apple SDK. Targeted
sanitizers do not constitute a full campaign; C dependencies were not separately
instrumented. ThreadSanitizer, Release, Linux/Windows runtime, power-loss and
arbitrary-hang guarantees remain outside the evidence. The conditional
[PUSH-VERIFY-01 investigation](plans/application.md#push-verify-01--shutdown-timing-investigation)
remains open before claiming shutdown timing reliability.

## Safety audit completion

BACKEND-01 is complete for the reviewed Normal paths and Mutation integration.
Its [scope and live regression evidence](../contracts/backend-lifecycle.md#module-failure-containment)
now reside with the contract. Future operations require their own checks; this is
not proof against arbitrary hangs or resource exhaustion.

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
