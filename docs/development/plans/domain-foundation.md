# DF implementation plan — accepted baseline

The scope and seven implementation increments were accepted and internally
resequenced for the structured-IR correction. DF and its targeted final corrections
were formally accepted on 2026-11-27. All seven increments are closed. Concrete
representations and algorithms are recorded in the
[Implementation Design](domain-foundation-design.md); acceptance and verification
are recorded in the [completion record](../reports/df-completion.md). The accepted
[Command architecture](../../architecture/command-system.md), [domain](../../domain/records.md),
[coverage map](domain-integration.md) and [roadmap](../roadmap.md) remain canonical
for their responsibilities. Current verification and remaining limitations live
in [status](../status.md). The paused Editor sequence and all later Work Packages
remain outside DF.

## Outcome and scope

Restore coherent Log, Document and TODO workflows on the new foundation without
losing existing architecture, correctness or Frontend work. Implement composition
of common Record data/behavior, Memo→Document, Subtask→Checkbox, shared Tags on
implemented Types, Owner Authority/explicit Root, Composition Schema, ownership
validation/relations and the reusable Folio Semantic Parser. No existing Dataset
migration implementation is needed; all schema versions remain 1 before v1.0.
Preserve unknown-field/write-protection safeguards and independent version domains.

The Application refactor must establish a usable Command foundation, not a dormant
framework alongside old routing. Existing operations should use it. The minimum
instruction set is driven by existing workflows; no Event/Habit placeholders or
unused general instruction inventory is required.

## Immediate, limited and deferred capabilities

| Capability | Corrective DF implementation boundary | Later extension |
| --- | --- | --- |
| Typed IR and explicit execution | Current supported business requests construct/normalize to typed Commands; one shared interpretation/dispatch path; optional Session context with explicit requirements | New content/CLI/integration sources add representations without duplicate execution |
| Process composition | Immutable structured IR with typed result dependencies, ordinary branches, Resource Scopes, bounded loops and Composite calls; existing Move/Save are concrete design workflows and a generic coroutine interpreter is only the evaluator mechanism | DO/SC richer business Commands; no user-defined executable Processes |
| Hybrid planning and Reservations | Multiple resource requirements, all-or-none grant, one pending/active slot, non-expansion, reliable release, non-worker-blocking wait, discovery/revalidation and later reacquisition | Broader scopes only for concrete operations; no generalized resource taxonomy |
| Scheduling | Unrelated progress, conflicting-request fairness, bounded suspended/accepted work, concurrent metadata/Loads, coarse Maintenance exclusion | CONS-03 priority remains separately reviewed; no arbitrary priority scheduler requirement |
| Writers and Catalog | Keep globally serialized authoritative writing as an explicit restriction; synchronized publication seam capable of a coordinated change set when required, no stale-root replacement | Production parallel writers after independent-write and in-flight Inconsistent review |
| Editing and revisions | Separate policy/resource interfaces and minimum stale-state validation for affected existing writes before weakening Edit Lock restrictions | NA/NR-Draft conflict presentation/draft reconciliation; advanced merge deferred |
| Results | Preserve current outcomes and correlation; Process completion separates business result from actual effects and can retain multiple modification observations | DO/NR-Core operation-specific compound evidence and durable recovery |
| Ownership | Actual authority, Root persistence, static Composition and full structural validation/projection; supported existing workflows may remain Root-only | DO ownership-aware creation, extraction, cascade, Cancel and compounds |
| Parser and Save boundary | Shared side-effect-free recognition with source/context/diagnostics; explicit resolution seam, no persistence hooks | DO/SC coordinated owned creation on Save; SE diagnostics/preview UX |

Do not implement generalized transactions, rollback, receipts, deduplication,
automatic replay, autonomous scheduling, complete compound Recovery, complete
Semantic Editing, full content grammar, Event/Habit, recurrence, Vault or Git Sync.
Foundation tests can exercise multiple effects without exposing unsafe compound
business operations. A coordinated publication seam is not evidence of crash safety.

<a id="review-gates"></a>

## Accepted implementation gates

| Gate | Accepted decision | Implemented resolution |
| --- | --- | --- |
| Command and Process shape | Typed Backend Command variant, immutable structured IR, same-Process Composite calls and generic coroutine interpreter | Implemented without a parallel Bus, Registry, VM, separate Planner or programmer-authored coroutine business composition |
| Resource lifecycle | Real Entry/Placement/Ownership resources, normalized requirements, all-or-none grant and bounded continuation state | Implemented through RequestCoordinator and scoped move-only Reservations; waiting holds no Worker |
| Revision safety | Exact authoritative bytes, load/save carriage and validation under the final Reservation | Implemented as 32-byte BLAKE2b-256 tokens; Modified time is not a revision |
| Results and fatal errors | Runtime-owned ordered effects plus business result, fatal latch and existing Mutation adaptation | Implemented; Repository persistence evidence survives fatal and ordinary failures |
| Ownership representation | Explicit Root, unified Owner declaration, source context, projection inputs and invalid-tree rejection | Implemented with `root_owned = true`, `rel=owned`, shared validation and whole-candidate rejection |
| Parser/DF Save scope | Shared side-effect-free recognition plus a conservative managed Save boundary | Implemented with private cmark 0.31.2; unsupported Creation Intent/Ownership changes return NotApplied before writes |
| Catalog validity | Reject invalid reconstruction candidates while distinguishing stale views from authoritative divergence | Implemented; failed Refresh evidence can mark existing Catalog Inconsistent and block new writes |
| Lifecycle and context | Optional Session context, accepted Process lifetime and concurrency eligibility | Implemented with real session checks where needed, accepted-work retention and fatal unwind |
| Compatibility and guards | Schema 1, no Dataset migration and explicit approval for exact classification changes | Implemented under the approved common/root/TODO-Tag guards and pre-v1.0 policy |

The [concrete design](domain-foundation-design.md) records the implementation
decisions. The table preserves their gate responsibilities for review.

## Implemented sequence

The increments below were review units within DF, not new Work Packages or changes
to roadmap order. Each left a coherent, testable intermediate baseline.

### 1. Pin contracts and regression baseline

Resolved the immediate gates above with concrete existing request scenarios and
resource/effect tables. Inventoried public Frontend methods, wire alternatives,
handler branches, ownership/persistence formats and affected guards. Recorded
retained behavior and intentional breaking changes, baselined existing Core, codec,
Catalog, application, IPC and Frontend tests, and reviewed exact guard changes.
Deliverable met: approved interfaces, transition boundaries and synthetic examples,
without a complete future instruction catalog.

### 2. Establish shared domain and persistence shapes

Introduced composed common Record behavior and static shared-Core Composition rules;
completed Document/Checkbox terminology and Tags for existing Types across models,
Snapshots, Metadata, serialization and matching consumers. Directory remains
separate. Explicit Root persists; Log/Document Markdown+TOML and TODO TOML Notes and
Checkboxes remain. UUID, time precision/context, empty titles and multiple Logs/date
are preserved. API/wire/Frontend updates remain coordinated and schema domains
remain separate at version 1. Deliverable met: round-trippable existing Types and
compatibility/write-protection tests.

### 3. Establish reusable content and Ownership Foundation

Added side-effect-free Parser recognition and source-aware diagnostics for the
approved minimum grammar. Authority resolution/structural validation is separate
from execution and handles explicit Root versus Owner declarations, duplicate UUID
claims including same-owner duplicates, Composition, self-links and cycles.
Derived Catalog indexes direct relations and queries Owner/Children with traversed
ancestry/descendants. Maintenance and operation paths reuse validation;
CatalogMaintenance construction and Coordinator publication ownership remain intact.
Scan, Check, Refresh, Index reconstruction and ordinary Load do not execute
declarations. Deliverable met: usable Ownership foundation and explicit
invalid-input behavior.

### 4. Route existing business work through typed Commands

Commands now construct directly from typed request adapters while retaining IPC
admission, Accepted/final delivery, Push and Frontend asynchrony. Business validation
and Repository handlers are reused. Execution Context is separate from Command,
allowing explicit sessionless supported instructions and checking editing/session
permissions where appropriate. Process dispatch no longer treats Access/Mutation as
mutually exclusive top-level categories. Structured IR composition, dependencies
and ordinary-failure handling are exercised by Record Move/Save, without
waiting on separately admitted child work. Deliverable met: current request families
use one Command path with faithful results.

### 5. Replace single-target scheduling with scoped Reservations

Adapted existing bounded admission/coordination and ExecutionPool support. Process
retention, waiting, grants, Worker dispatch and completion are distinct. The runtime
enforces one active-or-pending request, all-or-none multi-resource access, no
expansion, instruction minimum permissions and failure-safe release. Eligible work
resumes without occupying Workers during waits. Conflict fairness, locator
protection, maintenance exclusion, concurrent views/Loads and shutdown drain remain.
A serialized WriterPermit remains across persistence/publication. Deliverable met:
deterministic scheduling/concurrency verification, without throughput claims.

### 6. Introduce revision validation and effect-aware completion

Revision/dependency evidence now travels through actual Load/modify paths, validates
under the final Reservation and rejects stale writes before authority work.
Non-editor mutations no longer universally require an Edit Lock; exclusive Edit Mode
and session-retained editing rights remain. Process results carry business outcomes
and ordered authoritative effects through existing Mutation responses. Fatal
reporting bypasses ordinary failure handling without losing known effects.
Deliverable met: no known lost-update gap, faithful outcomes and no accidental replay.

### 7. Integrate and verify completion

Corrective verification covers the composed foundation across Storage, Repository, Catalog, public methods,
IPC and preserved Frontend workflows, including optional context, disconnect,
shutdown and failures at grant/execution/publication boundaries. Status records the
verified boundary and restrictions. No independent Editor implementation or new
product capability entered this increment. Deliverable met: coherent tested Normal
foundation accepted after targeted re-audit and final corrections. CAT-FACTORY-01
is the immediate follow-up; it and later Work Packages require separate authorization.

Concrete sequencing used a minimal Process/Reservation runtime slice before
dispatch cutover, with pre-reserved effect capture before new write execution.
Revision envelopes began with the shared model work; replacement validation and
permission cutover completed before non-editor lock removal. Parser/ownership Save
rejection existed before new persistence paths could accept content. This retained
all seven increments and avoided a window with neither old nor replacement safety.

## Verification and acceptance

Used existing suites and targeted additions with synthetic temporary datasets, in
addition to parallel incremental builds and the full relevant Normal suite.
Resource-limit tests ran separately with `--parallel 1` under
[testing standards](../../engineering/testing.md). Exact results and native platform
limits are recorded in [status](../status.md).

Required checks included:

- Common-property local invariants, Type-specific behavior, Tag reuse, time/context
  preservation, empty-title and same-date Log regressions; version-1 codec samples,
  unknown-field protection and approved Metadata/Snapshot coverage.
- Owner Authority, explicit Root, no implicit promotion, duplicate declarations,
  same-title distinct UUIDs, Composition, cycles, pending/missing-established targets;
  passive parsing and no execution during maintenance; immutable relation views.
- Read/read concurrency and write conflicts; all-or-none multi-resource grants;
  invalid second/pending/expanded requests; reliable release on normal/ordinary/
  fatal paths; discovery revalidation and two sequential Reservation scopes.
- A waiting Process leaves Workers available; unrelated progress and conflicting
  fairness; bounded accepted/waiting state; coarse Maintenance isolation; retained
  immutable-view queries during publication. Preserve CONS-03 as an unresolved
  priority policy, not a new unverified general fairness guarantee.
- Exclusive Edit Mode, non-editor updates after replacement validation, stale save
  rejection, revisions after moves/status/updates and cross-dependency invalidation
  where relevant; no check/write race.
- Business failure after successful effects, handled instruction failure followed
  by business success, partial/unknown effects and multiple evidence observations;
  fatal escalation despite ordinary-failure handlers, callback/encoding failure and
  missing confirmation without false NotApplied.
- Accepted work survives disconnect and waits; optional Session does not invent
  editing permission; shutdown drains before finalization and releases captures.
  Preserve arbitrary-hang limits and platform-specific durability qualifications.
- Regression of typed request families, Push/ACK, Browser/Viewer, Navigation,
  Exact/Resume, History, session preservation, Directory physical organization and
  current metadata query cost; no implemented feature scheduled from scratch.

DF acceptance does not certify production parallel writers, generalized multi-file
atomicity or new crash Recovery. Exposed operations must still satisfy existing
safety contracts; unsupported new operations remain unavailable.

## Future integration points and retained obligations

NR-Core extends authoritative failure reconciliation/durable preparation, NR-Lifecycle
adds Trash/Restore, and NA/NR-Draft deliver basic Editor/draft safety. DO supplies
ownership-aware compound business operations and coordinated Save effects; SC
extends content representations/Commands; SE extends interactive analysis. VE/VR
add privacy authorization/encrypted recovery; GS adds synchronization. None is
silently moved into DF by the Command architecture.

[Roadmap obligation mapping](../roadmap.md#existing-obligation-redistribution)
retains all existing IDs. MUT-06 now spans DF protection and NA/NR-Draft UX;
MUT-02/03/04/09/11 and IPC-05 remain operation-specific evidence/Recovery boundaries.
CONS-03 priority/fairness review remains distinct from required resource conflict
fairness. CAT-FACTORY-01 is the next focused review after DF.
ENTRY-COMPAT/ENTRY-MIG safeguards and
future migration obligations survive the current no-Dataset-migration policy.

## Deferred performance observation — DF-AUD-008

- **Category:** Future improvement. **Status:** Observation; no demonstrated
  regression and no correctness blocker.
- **Concern:** Save/Move still repeat authoritative reads, decoding, parsing and
  validation; Reservation scheduling scans grants and older queued work. Existing
  synthetic Debug measurements are not a pre-DF comparison or throughput benchmark.
- **Completion condition:** If workflow measurements establish a material cost,
  evaluate a localized optimization and verify it against a comparable baseline.
  Preserve final-boundary Revision/Ownership checks, authoritative dependency
  protection, Reservation fairness and lifecycle guarantees. No separate mandatory
  optimization Work Package is established.
- **Existing evidence:** 20 repetitions per synthetic native Debug workflow observed
  median GTest body times of 6 ms for Load/Move/Load (5–26 ms), 4 ms for Composite
  Move (4–5 ms), and 6 ms for combined Log/TODO Save (6–7 ms). These are small
  workflow sanity measurements, not a pre-DF comparison or throughput baseline.
  Measure representative sizes and body-only/metadata-only Save before optimizing.
