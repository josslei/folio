# Documentation index

Read the [compact baseline](architecture/overview.md) for shared architectural
context. Then follow the impact of the task, including connected modules; do not
load every detailed document for a local cosmetic change. The
[principles index](architecture/principles.md) links high-risk decisions to their
contract owners, code and verification.

## Understand the system

| Document | Purpose and audience |
| --- | --- |
| [Architectural baseline](architecture/overview.md) | Compact human-readable working context for everyone, especially agents |
| [System architecture](architecture/system.md) | Human-oriented component diagrams, model and responsibility explanation |
| [Principles](architecture/principles.md) | Concise contract/evidence navigation; not independent rule definitions |
| [Decision register](architecture/decisions.md) | Accepted rationale, consequences and unresolved extensions |
| [Reliability Contract Model](architecture/recovery/reliability-contracts.md) | Formal responsibility, Assumption, activation, satisfaction and refinement semantics; conceptual foundation |
| [Concrete Reliability Contract Catalog](architecture/recovery/catalog/README.md) | YAML obligations/Assumptions, status conventions and concrete designer-review questions |
| [Backend Directory Recovery](architecture/recovery/directory.md) | Create activation, owned folder publication, continuation and Rename replacement boundary |
| [Recovery lifecycle and maintenance](architecture/recovery/lifecycle-maintenance.md) | Bounded reclamation, orchestration, restrictions and internal diagnostics |
| [Backend RC verification inventory](architecture/recovery/backend-verification.md) | Obligation-by-obligation implementation/evidence pointers and remaining gaps |
| [Journal foundation](architecture/recovery/journal-implementation.md) | Native Journal API/storage, bounds, concurrency and platform limits; Backend Recovery owns lifecycle/Command integration |
| [Recovery System](architecture/recovery/README.md) | Shared RC foundation, approved Backend R1 and Journal abstraction, participant boundaries and open design |

The accepted [Command System](architecture/command-system.md) owns Application
execution. The [DF plan](development/plans/domain-foundation.md) and
[Implementation Design](development/plans/domain-foundation-design.md) own its scope
and concrete design. The [DF completion record](development/reports/df-completion.md)
records formal acceptance on 2026-11-27, review closure and final verification;
[current status](development/status.md#df-accepted) owns current capabilities and limits.

## Domain design

The integrated domain specification defines conceptual requirements, not current
C++ or persisted formats. Read its [coverage/migration plan](development/plans/domain-integration.md)
and [open-decision/future-work register](development/plans/domain-decisions.md)
separately to determine implementation coverage and unresolved choices.

| Canonical document | Responsibility |
| --- | --- |
| [Records and properties](domain/records.md) | Entry/Record distinction, five Types, universal Tags and organization/View boundaries |
| [Ownership and Composition](domain/ownership.md) | Rooted tree, creation permissions, extraction and Privacy direction |
| [Relations and content](domain/content.md) | Commands, Domain Actions/history, structured blocks, URIs and Semantic Editing |
| [Temporal system](domain/temporal.md) | Business semantics, shared recurrence/quota and Agenda inputs |
| [Lifecycle](domain/lifecycle.md) | Cancel, Delete, Trash, Archive and compound consistency boundary |

## Find the affected contract

| Task involves… | Authoritative detail |
| --- | --- |
| Reliability guarantees, abnormal conditions or Recovery design | [Reliability Contract Model](architecture/recovery/reliability-contracts.md), [Recovery System](architecture/recovery/README.md), [Recovery delivery plan](development/plans/recovery.md) |
| File/module organization, reusable Frontend responsibilities, or component/layout extraction | [Module-boundary conventions](engineering/coding.md#responsibility-and-module-boundaries), [Frontend/TUI architecture](architecture/system.md#frontend-and-tui-organization) |
| Startup, process/connection ownership, shutdown, errors or draining | [Backend lifecycle](contracts/backend-lifecycle.md), including the [thread/call-flow diagram](contracts/backend-lifecycle.md#backend-lifecycle-call-flow--implemented) |
| IPC messages, admission, queueing or executor boundaries | [IPC](contracts/ipc.md) |
| Frontend/TUI ownership, UI regions and navigation | [Browsing and navigation](contracts/browsing.md), [Frontend/TUI architecture](architecture/system.md#frontend-and-tui-organization), [Frontend UI terminology](development/plans/application.md#frontend-ui-terminology--approved) |
| Browsing, metadata queries or loading content | [Access](contracts/access.md), [RecordPad and Drawer](contracts/record-pad.md) |
| Create/Update/Move, locks, failure outcomes or confirmation | [Mutations and editing](contracts/mutations.md), [Storage](contracts/storage.md) |
| Entry layouts, Catalog/Index consistency or Session Marker | [Storage](contracts/storage.md) |
| Entry schema compatibility, safe editing or Migration | [Compatibility policy and current audit](contracts/storage.md#entry-compatibility-and-version-domains) |
| Factory defaults, schema or effective paths | [Configuration](contracts/configuration.md) |
| Process diagnostics, privacy or logging failures | [Logging](contracts/logging.md) |
| Generic bytes, paths or native filesystem capabilities | [I/O](contracts/io.md) |
| Atomic publication, staging and durability protocols | [Shared Persistence](architecture/recovery/persistence.md) |

Runtime contracts describe the current Normal baseline and required engineering
semantics. Domain concepts have one canonical owner above; coverage, migration,
sequencing and unresolved choices live in development material. Existing locally
marked engineering follow-ups retain their identifiers and authority. Contracts
favor precise, context-efficient prose while remaining human-readable;
illustrations remain where they clarify an important contract. They are not AGENTS.md
files and are not necessarily paired with duplicate human versions.

## Work on the project

| Document | Purpose / status |
| --- | --- |
| [Coding](engineering/coding.md) | Existing C++/organization conventions and code-documentation responsibilities |
| [Build](engineering/build.md) | Dependency, CMake, compilation and run details |
| [Testing](engineering/testing.md) | Isolation, focused/full validation, concurrency, resource limits and examples |
| [Security](engineering/security.md) | Sensitive-data and dependency/security working constraints |
| [Harness](engineering/harness.md) | Existing facilities versus pending tooling/discovery checks |

Root [AGENTS.md](../AGENTS.md) contains global instructions and routes to distinct
[Frontend](../app/AGENTS.md), [Backend](../server/AGENTS.md) and
[shared-code](../lib/AGENTS.md) constraints. Consult all affected scopes explicitly
for cross-directory tasks; automatic discovery is not assumed verified.

## Current state, future plans and history

- [Current status](development/status.md): implemented capabilities, known limits,
  scoped verification evidence and platform release policy.
- [Roadmap](development/roadmap.md): canonical Work Packages, capability dependencies, provisional product milestones, design gates and existing-obligation assignments; not implementation authorization.
- [Documentation/harness plan](development/documentation-harness-plan.md): agreed
  audiences, knowledge ownership, sequence and pending cleanup work.
- Active plans: [Application integration](development/plans/application.md),
  [Consistency Checking & Catalog Refresh](development/plans/catalog-refresh.md)
  (implemented Normal maintenance contracts; linked follow-ups distinguish open/later work),
  [Catalog views and concurrent Access](development/plans/catalog-concurrency.md)
  (implemented concurrent baseline, Push transport and read-only Viewer reloads; Editor reactions and reconnection remain deferred),
  [Recovery](development/plans/recovery.md), [Vault](development/plans/vault.md),
  [Git Sync](development/plans/git-sync.md). Accepted direction is distinguished
  from open decisions; these are not implemented capabilities.
- [DF completion](development/reports/df-completion.md): concise acceptance and
  verification record for the completed Domain Foundation Work Package.
- [Report retention policy](engineering/coding.md#development-report-retention):
  temporary review material is consolidated or removed after durable knowledge and
  open obligations reach their canonical owners; no report archive is maintained.

## Authority and status

Headers define current signatures; implementation/tests provide evidence of actual
behavior; approved contracts define required semantics. A discrepancy is an
inconsistency to investigate, not automatic proof that either code or prose is
correct. Give each contract one owner, allowing linked summaries elsewhere.

Keep conceptual design prose separate from implementation/status marks. Use linked
development status, coverage/migration plans and decision registers rather than
marking every domain paragraph. Distinguish **Implemented**, **Approved but not implemented**, **Open/Deferred**,
and **Historical/Superseded** as appropriate to a document or section. Historical
verification totals are not live counts or guarantees. Preserve rationale and
future TODOs when updating current contracts. Additional indexes or reference
sections should solve a real navigation problem, not create another required hop.

For the first production Recovery workflow, see
[Record Move Recovery](architecture/recovery/record-move.md): durable context/Codec,
normal and continuation Composites, startup ordering, staging ownership, automatic
attempts, service restrictions and qualified verification.

[Record Save and Create Recovery](architecture/recovery/record-write.md) covers
operation-specific activation, independently discoverable protected content,
validated continuation and shared automatic orchestration.

- [D35 Backend consolidation](architecture/backend-consolidation.md): typed Instructions, EditLocks and retained Repository/Catalog ownership.
