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
The current Backend NR-Core implementation stage is formally closed conditionally
for macOS: D31–D35, Record Move/Save/Create and Directory Create/Rename Recovery,
automatic orchestration, bounded Journal maintenance and the obligation-level audit
are complete. See [formal closure](#backend-reliability-and-recovery-stage-closure).
Broader workflows and verification qualifications remain distinct from this closure.

## Journal foundation

Implemented: independent native Journal/Ticket handles; bounded validated immutable
Event histories; explicit durable Open/Append/Close; root ownership and serialized
handle operations; lightweight enumeration; explicit bounded whole-file reclamation.
D33 / REC-STORAGE-01 now stores one append-only file per Ticket with versioned
framing, direct append, validated-prefix tail reconciliation, shared runtime metadata
and durable whole-file unlink. The provisional directory/Event-file layout is
recognized as Unsupported and preserved.
Selected details and platform limits belong to the linked implementation design.
Windows acquisition is unsupported; Linux native verification remains outstanding.
No production business caller, startup path or automatic maintenance invocation uses
Journal yet. Existing Entry/Catalog/Session Marker behavior is unchanged.

Verification on macOS Debug: parallel incremental build passed; 21 standalone
Journal tests passed, including deterministic sync injection, fatal boundaries,
concurrent handles and child-process interruption. The full normal CTest suite
passed: **646/646**, with local IPC access. The initial sandboxed
full run had 112 IPC/listener-related failures; rerunning with required local IPC
permissions passed. Focused clang-tidy, changed-file clang-format, documentation
links, whitespace and Catalog structural/reference/binding checks passed.
The Catalog's 57 RCs, 142 Obligations, ten Assumptions and 83 resolved applications
are unchanged. Unit/syscall injection and process interruption are separate evidence;
neither certifies universal filesystem or power-loss safety. No Linux/Windows
native runtime or resource-limit suite was run for this foundation.

REC-STORAGE-01 verification on macOS Debug: **661/661 normal tests** and
**9/9 opt-in resource-limit tests** passed (resource suite serial). The 26 Journal
tests cover every short Frame boundary, partial Close, complete unconfirmed Frames,
repeated reconciliation failures, process exits, concurrent handles, stale handles,
corruption retention and explicit reclamation. The new resource test confirms the
16 MiB budget preserves history and reserves closure. Deterministic counts show
100 normal appends perform 100 writes/file-sync calls and zero prior-history reads;
101 Events occupy one file, with 8266 framing/header bytes for a seven-byte key,
versus 101 files plus one directory and 9400 envelope bytes previously.
Focused clang-tidy passed for four affected production and three test units; the
new resource test is checked separately with the resource compilation database.
Changed-file formatting, documentation/whitespace and dependency checks passed.
Verification assumes stable synchronized prefix bytes and exclusive ownership;
recognizable short suffixes can be reconciled, but arbitrary corruption cannot
be classified as an incomplete append. No hardware power-loss, Linux/Windows
native verification or business-specific RC satisfaction is claimed. D31/D32 and
the normative Catalog/model remain unchanged. No business, execution, lifecycle,
dispatch, maintenance scheduling or Vault integration was added.

## Record Save and Create Recovery

Implemented Backend protected Record Save/Create with self-contained durable
content/context envelopes, stable Journal associations, strict base/identity and
Ownership validation, owned staging reconciliation, explicit closure and existing
automatic startup/runtime dispatch, exclusion and service restrictions. See the
[canonical protocols and limitations](../architecture/recovery/record-write.md).

macOS Debug validation: **779/779 normal tests** and **10/10 serialized
resource-limit tests** pass. This adds 45 Save/Create Recovery tests, one shared
Persistence regression and one 20 MiB protected-Record resource test. Normal and
resource builds, task-file formatting, documentation/whitespace and role/include
dependency checks pass. D31–D34, normative RC/model files and unrelated pre-existing
Config/Logging/I/O changes remain unchanged. No staging, commits or pushes.

Full analysis covers 128 main translation units with final changed-unit rechecks:
124 are clean; four retain the eight independently established baseline diagnostics
tracked in HARNESS-ANALYSIS-01. All five resource-test translation units are clean.
Repository-wide formatting still finds six unchanged baseline files, tracked in
HARNESS-FORMAT-01; task-modified files pass. Neither check is characterized as
wholly clean. The complete task diff is reviewed.

Protection covers the independently exercised scenarios, including interrupted
association, repeated child-process termination, retirement before closure and
reclamation, and progress of independent work despite corrupt artifacts. This is
not hardware power-loss evidence or blanket satisfaction of every applicable RC
history. Public mutation responses and IPC remain unchanged; broader durable-work
reporting remains REC-RESULT-01.

Frontend draft/submission retention, Vault, general artifact resolution and
maintenance scheduling remain unimplemented. Directory integration is described
in [Backend Directory Recovery](#backend-directory-recovery). Ambiguous partial protected
envelopes remain preserved and blocking. Windows refuses required protection;
native Linux and hardware power-loss verification remain open. The separate
REC-REPOSITORY-01 is resolved by D35; NormalRepository is retained.

## Record Move Recovery

Implemented: first production Move Ticket protection and explicit closure; strict
versioned payload Codec without Record bodies; validated persistent continuation
without a previous runtime receipt; operation-associated staging reconciliation;
pre-Catalog startup discovery; inactive-work coordination; exclusive bounded
Composite execution on existing workers; periodic retry; whole-service restriction
and restoration after authoritative/Catalog resolution. See the
[canonical implementation and RC mapping](../architecture/recovery/record-move.md).

The original Move delivery included no normative Catalog/model or public IPC/result
changes. Save/Create are now implemented separately; Vault, a general Entry artifact
resolver and a maintenance scheduler remain deferred.
REC-REPOSITORY-01 is resolved; REC-TERM-01 and REC-MAINT-NAME-01 were subsequently resolved by lifecycle consolidation. Native Windows Journal
protection remains unavailable; nontrivial production Move refuses before effects.
Linux native verification and hardware power-loss evidence remain open.

macOS Debug validation on 2026-12-03: **733/733 normal tests** and **9/9
serialized resource-limit tests** pass (44 new tests, including 36 Move Recovery
cases). Full normal/resource builds, changed-file formatting, Markdown links,
whitespace and role/dependency checks pass. Existing D31–D34 records, the normative
RC Catalog/model, public mutation/IPC representations and unrelated pre-existing
Config/Logging/I/O edits are preserved.

clang-tidy checks all 125 main translation units, with final changed-unit rechecks:
121 are clean; four retain eight independently reproduced pre-task diagnostics.
All four resource-test translation units are clean. The baseline findings are
tracked as [HARNESS-ANALYSIS-01](documentation-harness-plan.md#harness-analysis-01--baseline-analyzer-findings);
no findings are suppressed and analysis is not reported wholly clean.

The complete task diff is reviewed. No staging, commits or pushes. Injected syscall
failures, constructed partial artifacts and actual child-process interruptions are
distinct evidence; none establishes universal power-loss safety or satisfaction of
all admissible histories of the Move/Recovery RCs. Retries follow the existing Serve
lifetime and resume automatically at the next startup after legitimate shutdown.
Save/Create are covered by the subsequent implementation above. Vault, maintenance
scheduling, broader public durable-work reporting and general conflict/artifact
resolution remain deferred.

## Record Move capability composition

Move's Composite Command now orders guarded destination publication, source removal
and Catalog synchronization inside the existing complete Reservation. Trusted
instructions preserve native validation, Revision policy and ordered cumulative
evidence as one logical Move effect. Scope abandonment marks changed unsynchronized
work Inconsistent before releasing protection; fatal causes remain fatal. The
coarse Repository Move APIs are removed; standalone tests compose native capabilities.
See the [implementation design](plans/domain-foundation-design.md#meaningful-composite-existing-record-move).

At the capability-decomposition checkpoint no production Move Journal workflow was enabled; the [Move Recovery checkpoint](#record-move-recovery) now supersedes that limit. D35 resolves the Repository review; RequestCoordinator Ticket naming
TODO and Journal maintenance parameter naming TODO remain in the Recovery plan.
Changed implementation files: `server/include/execution/{command,command_ir,process}.hpp`,
`server/include/operations/write_instructions.hpp`,
`server/include/storage/normal_repository.hpp`,
`server/src/execution/request_coordinator.cpp`,
`server/src/operations/{write_instructions,record_processes}.cpp`, and
`server/src/storage/normal_repository.cpp`. Tests update Application mutation/
concurrency and Storage Repository/callback suites, with a new test-only
`tests/storage/move_test_helpers.hpp`. Canonical Command/Recovery architecture,
Storage/Mutation contracts, the DF implementation design, this status and the
Recovery plan record the resulting boundaries. Existing D31–D34 edits are retained.

macOS Debug verification on 2026-12-03: **689/689 normal tests** and **9/9
serialized resource-limit tests** pass, including 13 new Move boundary tests.
Normal/resource builds, formatting of 14 task C++ files, 1022 documentation links,
whitespace and dependency/source-boundary checks pass. No CMake dependencies changed;
pre-existing shared/Frontend diffs are unchanged. Complete diff reviewed; no staging,
commit or push.

clang-tidy analyzed 32 affected translation units: **30 pass; two retain three
baseline findings**. These reproduce with pre-refactor headers via a temporary
VFS overlay: an uninitialized-argument finding in
`lib/include/folio/ipc/messagepack_codec.hpp:283` through `ipc_server.cpp`, and two
stack-address-escape findings in `tests/application/command_ir_test.cpp:91,387`.
No diagnostics are suppressed or unrelated code changed; static analysis is not
claimed fully clean. The final expanded Move test source also passes independently.

Verification is macOS Debug only. Native Linux/Windows verification remains open;
Windows source-removal durability is still unconfirmed. Fault injection establishes
simulated execution evidence, not power-loss safety or business Recovery RC satisfaction.

## Backend Recovery and Execution integration — D34

Implemented on 2026-12-03: neutral `folio::persistence` owns generic publication,
replacement, staging/refusal, durability and protocol evidence independently of
Backend, Journal and IR. All consumers and private fault-injection seams migrated;
no Recovery forwarding APIs remain. D34 supersedes only D32 ownership, preserving
I/O/protocol separation, D31/D33 and the normative RC Catalog/model.

BackendContext explicitly provisions one RecoverySystem/Journal after ownership
on POSIX. Configured State and a canonical dataset-path digest isolate the root.
Finish drains/releases Process resources, explicitly finalizes Recovery, then
finalizes Catalog and releases ownership. Live Ticket handles refuse finalization
and retain the session/ownership for retry. No implicit durable closure occurs.
Windows provisioning remains blocked by the existing Journal directory-durability
limitation; existing services continue and Journal instructions fail explicitly.

Backend-private Open/Access/History/Append/Close instructions use existing typed IR.
`execute_required` reuses required-success propagation; `execute` remains inspectable.
Process-local RuntimeTicket references share a move-only native handle. Separate,
bounded Journal evidence survives ordinary/fatal completion; authoritative effects,
mutation results and IPC remain unchanged. See the [implemented contract](../architecture/recovery/backend.md#implemented-command-integration).

macOS Debug verification: **676/676 normal tests**, **9/9 serialized resource-limit
tests**, formatting of **51 working-tree C++ files**, focused clang-tidy of **31
affected translation units**, documentation links, whitespace and dependency-source
checks passed. Analysis used the current build SDK after the tool initially selected
an older SDK lacking `std::stop_token`. Fault injection and unit/process tests do
not certify hardware power-loss safety. No native Linux/Windows or business-specific
Recovery RC satisfaction is claimed.

Key source changes: shared `persistence/persistence.hpp/.cpp` and internal helpers;
all Config/Logging, Storage, lifecycle and Journal protocol consumers; new Backend
`recovery/system.hpp/.cpp`, `execution/journal_instructions.hpp/.cpp`; Command/IR,
Process and RequestCoordinator headers/implementation; BackendContext/states; moved
Persistence tests and new synthetic Journal execution/lifecycle tests; CMake source
lists. Canonical architecture/contracts, D34, the implementation design and Recovery
plan reflect these actual boundaries. Existing unrelated worktree edits are retained.

At the D34 checkpoint production business Journal workflows, discovery/dispatch,
readiness/continuation orchestration, maintenance scheduling, Entry artifact
resolution and Vault integration were absent. The current Move checkpoint above
supersedes that limitation only for its documented scope. The Recovery plan retains the
Backend Recovery consolidation, runtime Ticket terminology cleanup and
Journal maintenance parameter naming cleanup. Next design: granular business
capabilities and Composite composition, authorization/protection, followed by
Recovery lifecycle/service-safety orchestration.

## I/O and shared Persistence separation

The following is the historical D32 checkpoint. D34 supersedes generic protocol
ownership with neutral Persistence; see the current integration section below.

D32 is implemented: platform filesystem/handle, byte, namespace, locking and sync
capabilities remain in shared I/O; shared Persistence owns basic atomic/staging and
durable lifecycle protocols and their evidence. Config/Logging, Repository,
Index/Session Marker, directory ownership setup and standalone Journal consumers
are migrated with no duplicate compatibility APIs. Selected contracts and the
capability/dependency inventory live in [shared persistence](../architecture/recovery/persistence.md).
At the D32 checkpoint Journal layout and public lifecycle were unchanged; D33
subsequently replaces the layout as described above. Backend-specific ownership
checks remain local. No Entry repair or business/IR/lifecycle Recovery integration
was added. REC-STORAGE-01 records the completed single-file redesign and
verification limits; REC-TERM-01 was subsequently resolved by lifecycle consolidation.

Verification on macOS Debug: parallel builds and **653/653 normal tests** passed;
**8/8 resource-limit tests** passed separately with parallelism 1. This includes
four primitive-handle tests and three shared-only persistence tests, plus all
existing atomic/fault, Config, Repository/Index/Marker and 21 Journal tests.
Changed-file formatting, documentation/whitespace checks and dependency inspection
passed. Focused clang-tidy passed on 13 affected production units and the two new
test units. The default Homebrew analyzer used incompatible libc++ headers for the
Backend ownership unit; selecting the Apple build SDK headers resolved the parse
failure. Linux/Windows native verification remains outstanding; no stronger
platform durability, universal power-loss safety or business RC satisfaction claim.
The RC Catalog and mathematical model were not modified.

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
| Configuration/Logging/I/O/Recovery persistence | Shared factory-template Configuration, process spdlog, platform I/O capabilities and Persistence-owned atomic/staging/durability protocols |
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

## D35 Backend architecture consolidation

Implemented [D35](../architecture/backend-consolidation.md): retain NormalRepository,
CatalogCoordinator and native CatalogMaintenance; remove general Access/Mutation
Orchestrators; explicitly own EditLocks in BackendContext. Typed access/write/move
and Catalog instruction implementations retain application enforcement and result
adaptation. Repository receipts, WriteProtection and normal/Recovery reuse remain.
REC-REPOSITORY-01 is resolved. Frontend implementation remains outside current scope.

macOS Debug verification on 2026-12-04: parallel normal/resource builds pass;
**785/785 normal tests** and **10/10 serialized resource-limit tests** pass with
local IPC permissions. Six focused EditLocks/typed-access tests are added; all
previous regression cases remain (the mutation suite is renamed).

Static analysis covers **133 main translation units**, with final affected-unit
rechecks: **129 clean**, eight independently tracked baseline diagnostics in four
units (HARNESS-ANALYSIS-01). All **five resource-test units** are clean. The new
inline test adapters initially exposed callback type-erasure analyzer findings;
concrete callbacks and ownership transfer at the scheduler boundary resolve them
without suppression. Analysis selects the Apple SDK matching the build; the default
Homebrew headers otherwise fail to parse existing C++20 thread APIs.

All **32 task C++ files** pass formatting. Whole-tree formatting retains the six
unchanged HARNESS-FORMAT-01 files; no unrelated formatting cleanup is included.
Documentation links, whitespace and role/include dependency checks pass. Full task
diff reviewed against the pre-D35 workspace snapshot; existing edits are preserved.
Repository, Journal, RecoverySystem and envelope protocol sources are unchanged;
Move/Save/Create and Recovery IR compositions are unchanged. No staging/commit/push.

Existing hardware durability, native Linux/Windows verification and RC qualification
limits remain. Next Backend work: Recovery consolidation and
outstanding maintenance responsibilities, and Backend-specific RC verification.
REC-TERM-01 and REC-MAINT-NAME-01 were subsequently resolved by lifecycle consolidation.

## Backend Directory Recovery

Implemented [Directory Create/Rename protocols](../architecture/recovery/directory.md)
following D35. Create durably protects allocated identity and exact metadata before
physical effects, assembles an owned folder, publishes the complete logical Directory,
confirms ancestor/namespace durability and reconciles Catalog before explicit closure.
Existing envelope discovery, claims, bounded retries and service restrictions now
include Directory Create. Rename retains required Revision and weak replacement
semantics without an invented durable completion obligation or Record Save envelope.

Shared internal names now describe Entry reuse (`EntryWriteResponsibility`,
`ContinueEntryWrite` and envelope helpers); Record-specific native validation remains
separate. No new execution abstraction, scheduler or public/IPC change is introduced.
D31–D35, normative RC Catalog and model are unchanged.

macOS Debug verification (2026-12-04): **807/807** normal tests and **11/11**
serialized resource-limit tests passed; both builds passed. Added 22 focused
Directory tests and one large-metadata resource case. Tests exercise injected
ordinary/fatal failures, real child-process exit (including repeated continuation),
automatic Bootstrap/runtime dispatch, conflicts, mixed Record work, restrictions
and restoration. These are not hardware power-loss tests.

Static analysis covered 133 main translation units: 129 clean, with the same eight
`HARNESS-ANALYSIS-01` baseline diagnostics in four unchanged units (IPC callbacks,
MessagePack, CodecError and Command IR callbacks). Checker/file identities were
compared with D35; final native/Directory-test rechecks were clean. All five
resource-test units were clean. Homebrew clang-tidy used the macOS SDK sysroot
explicitly. All 16 task C++ files pass formatting. Whole-tree formatting retains
only the six unchanged `HARNESS-FORMAT-01` files. Documentation links, whitespace
and role/include dependency checks pass. The complete task diff was reviewed;
unrelated earlier edits remain, the index is empty, and no commit/push was made.
Native Linux, Windows directory durability and hardware power-loss verification
remain open. Ambiguous pre-activation envelopes and unowned/corrupt/conflicting
objects remain protected and restricting. No blanket RC satisfaction is claimed.

Next Backend scope: Recovery consolidation, outstanding maintenance responsibilities
and Backend-specific RC/platform verification. REC-TERM-01 and REC-MAINT-NAME-01
were subsequently resolved by lifecycle consolidation; Frontend implementation, Vault, Directory lifecycle and new maintenance
scheduling are outside this delivery.

### Directory integration changed files

29 paths changed relative to the pre-task working tree (one added protocol document).
Earlier uncommitted Persistence, Journal, Record Recovery and D35 work is preserved.

- [docs/README.md](../README.md)
- [docs/architecture/backend-consolidation.md](../architecture/backend-consolidation.md)
- [docs/architecture/command-system.md](../architecture/command-system.md)
- [docs/architecture/overview.md](../architecture/overview.md)
- [docs/architecture/recovery/README.md](../architecture/recovery/README.md)
- [docs/architecture/recovery/backend.md](../architecture/recovery/backend.md)
- [docs/architecture/recovery/directory.md](../architecture/recovery/directory.md)
- [docs/architecture/recovery/record-write.md](../architecture/recovery/record-write.md)
- [docs/architecture/system.md](../architecture/system.md)
- [docs/contracts/mutations.md](../contracts/mutations.md)
- [docs/development/plans/recovery.md](plans/recovery.md)
- [docs/development/roadmap.md](roadmap.md)
- [docs/development/status.md](status.md)
- [server/include/codec/record_write_recovery.hpp](../../server/include/codec/record_write_recovery.hpp)
- [server/include/execution/command.hpp](../../server/include/execution/command.hpp)
- [server/include/execution/command_ir.hpp](../../server/include/execution/command_ir.hpp)
- [server/include/execution/process.hpp](../../server/include/execution/process.hpp)
- [server/include/operations/record_write_recovery.hpp](../../server/include/operations/record_write_recovery.hpp)
- [server/include/storage/normal_repository.hpp](../../server/include/storage/normal_repository.hpp)
- [server/include/storage/normal_repository_test_hooks.hpp](../../server/include/storage/normal_repository_test_hooks.hpp)
- [server/src/codec/record_write_recovery.cpp](../../server/src/codec/record_write_recovery.cpp)
- [server/src/operations/record_processes.cpp](../../server/src/operations/record_processes.cpp)
- [server/src/operations/record_write_recovery.cpp](../../server/src/operations/record_write_recovery.cpp)
- [server/src/operations/write_instructions.cpp](../../server/src/operations/write_instructions.cpp)
- [server/src/recovery/system.cpp](../../server/src/recovery/system.cpp)
- [server/src/storage/normal_repository.cpp](../../server/src/storage/normal_repository.cpp)
- [tests/application/mutation_instructions_test.cpp](../../tests/application/mutation_instructions_test.cpp)
- [tests/application/record_write_recovery_test.cpp](../../tests/application/record_write_recovery_test.cpp)
- [tests/resource_limits/record_write_resource_limits_test.cpp](../../tests/resource_limits/record_write_resource_limits_test.cpp)

## Backend Recovery lifecycle and maintenance consolidation

Implemented after Directory Recovery, preserving D31–D35 and the normative RC
Catalog/model. [Lifecycle policy](../architecture/recovery/lifecycle-maintenance.md)
is canonical; [the preliminary obligation inventory](../architecture/recovery/backend-verification.md)
prepares the next dedicated Backend verification gate without declaring satisfaction.

The existing Recovery Composite now runs bounded Journal reclamation after successful
Journal/envelope reconciliation: 16 histories examined and four Closed files removed.
Healthy Serve admits an immediate opportunity, then every 30 seconds; restricted/unready
service retains the existing one-second bounded retry poll and rotating supported-work
selection. One reserved internal admission and exclusive execution remain; there is no
new thread/scheduler or shutdown resolution/maintenance loop. Open responsibilities
and runtime claims are not discharged by resource release or reclamation.

Empty protected-payload scans now confirm directory durability before Closed associations
can be reclaimed, covering a previous unconfirmed unlink. Ambiguous/inaccessible evidence
skips reclamation and remains restricting. Maintenance errors have separate retained evidence
and do not independently mark business state inconsistent. Current-work restrictions and
Catalog reconciliation still govern restoration across independent operation types.

Synchronized internal diagnostics expose outstanding/active/recovering/unsupported counts,
per-unresolved-identity attempt observations, discovery and maintenance failures, whether
maintenance ran, and cumulative confirmed removals. BackendContext and the existing completion
state retain full ordinary/fatal evidence; no payload logging or public IPC exposure is added.
REC-TERM-01 resolves to RequestCoordinator::Completion; REC-MAINT-NAME-01 resolves to
Journal removal_budget. Existing EntryWriteResponsibility mechanisms remain shared where
semantics coincide; Move retains its distinct publication/continuation protocol.

macOS Debug verification: **814/814 normal tests** and **11/11 serialized resource tests**
pass, including seven new lifecycle/maintenance/diagnostic tests. Updated four regression
expectations to account for automatic reclamation, preserving independent unresolved-work
and authoritative-state assertions. Existing child-process interruption, uncertain removal,
stale-handle and fatal maintenance tests remain covered; simulated synchronization errors
are distinct from process exits and neither proves hardware power-loss durability.

Both incremental builds pass. Full clang-tidy: 133 main units, 129 clean, the same eight
HARNESS-ANALYSIS-01 baseline diagnostics (checker/file identities compared with Directory
baseline); all five resource-test units and the five final changed native/test rechecks
are clean. All 16 task C++ paths pass formatting; whole-tree
formatting retains the same six HARNESS-FORMAT-01 files. Documentation, whitespace and
role/include/dependency review pass. No new dependency, platform capability, public
mutation response or IPC contract was introduced. Complete task diff reviewed; earlier
uncommitted work preserved; no staging, commit or push.

Remaining: dedicated per-obligation activation/assumption and interruption-boundary review,
Backend RC verification, native Linux and Windows durability, split-mount Directory layouts,
hardware durability evidence, ambiguous-artifact intervention and cross-role outcome/confirmation
questions. No general resolver or historical receipt service exists. Frontend, Vault and
unrelated lifecycle/business features remain outside this Backend scope.

### Lifecycle consolidation changed files

Relative to the pre-task workspace (earlier uncommitted work preserved):

- Execution/lifecycle: server/include/execution/request_coordinator.hpp,
  server/src/execution/request_coordinator.cpp, server/include/runtime/backend_states.hpp,
  server/src/runtime/backend_states.cpp, server/src/ipc/ipc_server.cpp.
- Recovery: server/include/recovery/journal.hpp, server/src/recovery/journal.cpp,
  server/include/recovery/system.hpp, server/src/recovery/system.cpp,
  server/src/operations/record_write_recovery.cpp.
- Tests: tests/application/backend_states_test.cpp, concurrent_execution_test.cpp,
  journal_execution_test.cpp, move_recovery_test.cpp, process_runtime_test.cpp,
  record_write_recovery_test.cpp (all under tests/application/).
- Documentation: docs/README.md, docs/architecture/overview.md,
  docs/architecture/backend-consolidation.md; docs/architecture/recovery/backend.md,
  journal-implementation.md, record-write.md, lifecycle-maintenance.md (new),
  backend-verification.md (new); docs/development/plans/recovery.md,
  docs/development/roadmap.md and this status file.

## Final Backend RC verification

The 2026-12-04 obligation-level audit is recorded in the
[Backend verification inventory](../architecture/recovery/backend-verification.md).
It checks all 142 Catalog obligations: 109 Backend contributions (96 Backend-owned,
13 cross-role) and 33 Frontend-only exclusions. Primary assessments are 66 supported
by inspected source and relevant evidence, 19 platform/assumption dependent,
11 implemented with incomplete evidence, and 13 cross-role contributions. These are
qualified reporting categories, not normative satisfaction labels.

Two demonstrated progress defects were corrected without changing D31–D35 or the
normative Catalog/model: mutually blocking valid duplicate pairs from interrupted
Moves, and ambiguous Journal namespace information starving independently validated
existing work. Private Recovery graph normalization validates exact Journal-backed
Move pairs; ordinary Catalog reconstruction still rejects duplicates. Partial Journal
namespace observation preserves explicit uncertainty, restrictions and strict
association/reclamation requirements. Seven targeted tests include actual child exit,
restart and another fatal interruption, plus conflict/corruption containment.

Validation is macOS Debug. The complete regression suite passes **821/821** tests.
The initial sandbox run's eight native lifecycle failures were EPERM at socket/ownership
setup; the authorized native run passes. The serialized resource-limit suite passes
**11/11**. Full clang-tidy checks 133 units:
129 clean, with the same eight tracked baseline diagnostics in four units; five resource
units are clean. Final `record_processes.cpp` and `record_write_recovery_test.cpp`
rechecks are clean. All
task C++ files pass formatting; whole-tree formatting retains the same six unrelated
baseline files. Documentation (1679 local links), whitespace, inventory and role/dependency
checks pass. No native Linux/Windows, split-mount or
hardware power-loss evidence is claimed. Actual child-process exits and deterministic
I/O injection are distinguished in the inventory.

The implementation stage was **formally closed on 2026-12-04 for the verified macOS
slice**, following acceptance of this audit, with the explicit evidence limits retained. Unconditional Backend RC satisfaction and
multi-platform release closure are not recommended. Frontend/Vault implementation,
public IPC changes and destructive general artifact intervention remain outside scope.
No new architecture decision or normative conflict was required.

Task-modified paths (relative to the pre-audit working tree; prior edits preserved):

- Native interfaces/implementation: `server/include/recovery/journal.hpp`,
  `server/include/storage/normal_repository.hpp`,
  `server/src/operations/record_processes.cpp`, `server/src/recovery/journal.cpp`,
  `server/src/recovery/system.cpp`, `server/src/storage/normal_repository.cpp`.
- Tests: `tests/application/move_recovery_test.cpp`,
  `tests/application/record_write_recovery_test.cpp`, `tests/recovery/journal_test.cpp`.
- Documentation: `docs/architecture/overview.md`,
  `docs/architecture/recovery/backend-verification.md`,
  `docs/architecture/recovery/journal-implementation.md`,
  `docs/architecture/recovery/lifecycle-maintenance.md`,
  `docs/architecture/recovery/record-move.md`,
  `docs/development/documentation-harness-plan.md`,
  `docs/development/plans/recovery.md`, `docs/development/roadmap.md`,
  `docs/development/status.md`.

The task diff was reviewed independently of the earlier uncommitted work. Catalog,
assumption definitions/applications, mathematical model and decision records compare
byte-for-byte unchanged. The index remains empty; nothing was staged, committed or pushed.

## Backend Reliability and Recovery stage closure

**Accepted and closed: 2026-12-04, conditional macOS implementation scope.**
D31–D35 implementation, Record Move/Save/Create and Directory Create/Rename Recovery,
automatic discovery/dispatch, active-work coordination, bounded retry, service
restriction/restoration, lifecycle finalization and automatic bounded Journal
maintenance are complete. The obligation-level audit above is complete; its final
baseline is **821 regression tests and 11 serialized resource-limit tests**.
All **142 normative obligations** are accounted for: **109 Backend contributions**
and **33 Frontend-only exclusions**. The 109 assessments remain **66 S, 19 P,
11 I and 13 X**, as defined in the [detailed inventory](../architecture/recovery/backend-verification.md).

This closes implementation, not unconditional RC satisfaction or multi-platform
acceptance. REC-VERIFY-01 retains all eleven incomplete evidence assessments,
including maximum-bound fairness, mixed-protocol interruption/restoration and
unverified positive abandonment/supersession behavior. Native Linux, Windows
directory durability, split-mount and hardware power-loss limitations remain;
unsupported required protection still refuses conservatively. External assumptions,
cross-role dependencies, ambiguous/conflicting information restrictions and tracked
static-analysis/formatting debt remain unchanged. No normative obligation is discharged
by this administrative closure.

Frontend implementation and Vault are outside the completed scope; their contracts
and future integration requirements remain intact. The next pending Work Package
in the existing roadmap sequence is **NR-Lifecycle — Normal Lifecycle Operations**
(Delete/Trash/Restore and associated retention/recovery), subject to its existing
design and authorization gates. It has not been started by this closure.
