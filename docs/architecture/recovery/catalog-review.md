# Concrete Catalog review questions

**Status:** focused residual questions after Groups A–E consolidation. The
[Catalog](catalog/README.md) owns declarations; the
[parameterized model](reliability-contracts.md) remains the sole mathematical model.
D25–D29 select the Assumptions, Fault Coverage, A–D responsibility directions and
E-I–E-III representation. These decisions are not reopened. Question keys remain
stable for existing Catalog and historical review references.

## General Catalog closure

[D30](../decisions.md#d30--external-invalidation-and-catalog-closure) resolves the
external-invalidation blocker under Policy A. All ten Assumptions are established
and all six affected applications are resolved. There are no remaining general
Catalog interpretation or binding blockers. The Catalog is sufficiently established
as the normative foundation for Recovery System Architecture; this statement does
not authorize starting that work or claim implementation satisfaction.

The remaining questions below are specific workflow, delivery and evidence gates,
not a request for another general review of Groups A–E.

## Workflow-specific refinements and delivery gates

### fault-scope

The initial Fault Coverage and semantic storage arguments are selected. Refine
operation admissible states, actual storage failure domains and platform durability
evidence before NR-Core claims the relevant guarantee. The arguments already bind
information and responsibility intervals; selecting physical representations belongs
to later architecture, not a reason to leave the binding implicit. POSIX synchronization,
Windows flush limitations and MUT-01 ancestor/bootstrap durability remain distinct.
Weak replacement preserves an admissible previous OR intended state, not both forever.

### move-boundary

Before NR-Core Move delivery, establish sufficient protected continuation and
release evidence for current-state versus strict expected-Revision mode, original
authorization, Modification Context, Ownership and missing-Entry constraints.
Durable intent activates protection before placement changes; destination readability
alone is not completion. The representation and ordinary/post-interruption coverage
are resolved; no journal or execution mechanism is selected.

### save-boundary

Before NR-Core Save delivery, establish sufficient payload, Revision/Ownership,
authorization and compatibility context and evidence of prior fulfillment without
reapplying a stale Save. Durable actual replacement information can activate completion;
no separate plan is required. Weak preservation and stronger replacement retention
remain independently owned. No historical lookup or replay follows.

### create-boundary

Before NR-Core Create delivery, refine protected intended identity, creation and
authorization context and evidence associating fulfillment with that creation instance.
Separately submitted requests are not deduplicated. Additional Frontend historical
association and alternative-destination evidence belong to their submission workflows.

### completion-discharge

Before exposing a workflow that abandons or supersedes an outstanding responsibility,
define its authorization, protected-information continuity and release evidence.
No general cancellation API is required before NR-Core; unsupported abandonment
must remain unavailable. Conflicts, missing evidence, permanent resource loss and
Assumption failure do not supply permission.

### recovery-service

Before NR-Core services rely on recovered information, refine sufficient evidence
for safe admission, unresolved status and required projections. Conservative restriction
is already permitted without successful retrieval. Additional intervention authorization
is required before exposing that resolution workflow; no universal interface is needed.
Existing global Catalog restrictions and API Acceptance distinctions remain binding.

### directory-boundary

Before NR-Core exposes Directory recovery, establish exact durable activation,
identity/metadata sufficiency and completion duties for Create, including interrupted
ancestor/bootstrap creation and physical folders without logical metadata. Determine
whether Rename needs a distinct eventual completion duty and its activation. Current
logical integrity/retention requirements do not settle these questions. Directory
Rename has no Modification Context; lifecycle behavior remains NR-Lifecycle scope.

### submission-scope

Before the corresponding official Editor/creation/Apply workflow, refine exact
reconciliation/base/authorization context for its Record types and editable fields.
Mandatory protection before every applicable transmission is selected, regardless of
labeling. Generic protocol clients do not acquire official draft internals. This is
an NR-Draft/workflow gate, not a blocker for Backend-only NR-Core.

### preservation-discharge

Before each authoritative-equivalence discharge workflow, specify sufficient evidence
of correct Record identity, information scope and authoritative durability. Ordinary
Load, equal content or a hash alone is insufficient. Create may additionally need
creation-instance association; user-authorized alternative destinations do not prove
historical Create. Define legitimate protected supersession/abandonment and context
release without removing other version responsibilities. These are NR-Draft/workflow
gates, not a new historical-outcome service or a requirement to resolve every future
workflow before NR-Core.

### historical-outcome

Any workflow needing stronger historical knowledge must specify its evidence and
retention before exposure. Missing response, Backend-confirmed Unknown and NotApplied
remain distinct; current equivalence does not prove execution. No universal receipt,
lookup, durable Acceptance or indefinite history retention is required. Group C's
evidence duties and Group D's protection-evidence discharge direction are settled.

## Deferred design and verification scope

### progress-scope

The six ordinary/post-interruption liveness pairs resolve service-resumption arguments:
q explicitly contains the relevant interruption for each counterpart; normal execution
requires none. Stable resumption remains the unchanged external condition, never
successful initialization or scheduling. Detailed complete-history, stable-opportunity
and incomplete-observation liveness verification remains deferred. Before claiming
liveness for NR-Core, supply corresponding execution/resource evidence; no arbitrary-
hang termination bound or successful accepted-work draining follows (BACKEND-02).

### draft-establishment

D-I's meaningful checkpoint progress and unprotected editing window are selected.
Concrete settings, timing/edit counts and behavior tradeoffs belong to future
Frontend design. Their absence is not a generic Catalog defect. Current Viewer and
session-state retention do not implement durable drafts. See the non-normative
[Vim reference](../../development/plans/application.md#draft-preservation-behavior-reference).

### lifecycle-operations

NR-Lifecycle owns Delete/Trash/Restore/Permanent Delete, Directory lifecycle,
protection intervals, retention/cleanup eligibility, conflicts and interrupted
transitions before those features are exposed. Do not substitute a generic predicate
for missing workflow criteria; non-root cascade remains gated by DO.

### real-data-compatibility

Before initial real use, define Dataset version preservation and migration prerequisites,
interruption safety and incompatible-data readiness (ENTRY-COMPAT-04, ENTRY-MIG-01/02).
This delivery gate remains despite deferred detailed migration design. Unknown-field
round-trip is not required; read-only protection remains current policy.

### communication-scope

A stronger delivery-liveness contract is deferred until a workflow needs it. Current
bounded failure handling, paired ACK receipt semantics and truthful interpretation
remain. Communication availability is not assigned to truthfulness or preservation;
transport defaults are not universal completion bounds (PUSH-VERIFY-01 remains open).

### trust-scope

Cooperative Native Code remains unused. No checked-instruction/Builder guarantee
is conditional on correct authoring or absence of ordinary bugs. Any future application
requires independent scope review; no sandbox/purity mechanism is selected.

### vault-extension

Vault/Git contracts remain later scope. Preserve encrypt-before-persist and encrypt-
only Frontend direction; keys, crypto, cross-domain preparation, synchronization and
Recovery mechanisms are unselected. Git text merge is not semantic reconciliation;
Undo, business history, Audit Log and Recovery remain distinct.

## Validation and status limits

Structural/reference/binding checks validate representation and explicit pending status.
Natural-language admissibility and applicability require focused semantic review;
mechanical checks cannot prove them. Completed applications do not promote approved
future duties to implementation satisfaction or turn incomplete workflow predicates
into complete guarantees. Generic incomplete context and system-wide information
entries remain review inputs, not alternative normative owners of concrete A–D duties.
The temporary Inventory and historical inputs are preserved. General Composition and
detailed history, liveness, fault and evidence verification are deferred; the absence
of a selected implementation mechanism is not a semantic defect. No architecture or
implementation work is authorized by this consolidation.
