# Concrete Reliability Contract Catalog

**Status:** initial specification draft for designer review. Existing guarantees
are normalized separately from new/review-pending specifications. NR-Core remains
in conceptual design; implementation and its final scope have not started/been
settled. Catalog coverage is not NR-Core delivery scope.

## Specification ownership and files

- [Established entries](established.yaml) contain existing declared guarantees,
  with their original strength and supported-use limits. They are concrete RC
  specifications; referenced contracts continue to own detailed operation, format,
  platform and protocol definitions incorporated by reference. This extraction
  neither silently supersedes nor weakens those definitions. Correct discrepancies
  explicitly rather than treat the shorter predicate as an exemption.
- [Review entries](review.yaml) contain approved future requirements, new designer
  directions, candidate predicates and incomplete specifications. These entries
  do not acquire normative force merely by being in the Catalog. Group B/C/D entries
  traceable to D26/D27/D28 record designer-approved future requirements; pending bindings
  do not turn those selected directions back into unreviewed candidates. No normative
  entry depends on an incomplete draft. The established atomic replacement
  interface and the newly selected weak interruption-preservation property are
  intentionally distinct in scope.
- [Assumptions](assumptions.yaml) define independent reusable history predicates.
  The ten selected parameterized declarations have `established` status following
  designer review. This approves their definitions and responsibility boundaries,
  not any particular application or implementation satisfaction. Exact protection
  scopes, intervals and liveness strength still require concrete specification.
  D30 establishes the operation-specific external-invalidation declaration under
  Policy A, independently of the existing coordinated-access misuse boundary.
- [Review questions](../catalog-review.md) retain missing product decisions and
  concrete activation-coverage questions. They are not vague normative predicates.

YAML is the sole concrete specification representation. Markdown explains the
model, rationale, conventions and review questions; do not maintain a parallel
prose transcription of the entries or a separately maintained relationship index.
The [formal model](../reliability-contracts.md) now supports parameterized
specifications; Assumption declarations are migrated. E-I–E-III finalize declaration-owned parameters and explicit Assumption
Applications below; specific unresolved applications remain marked for review. The temporary
[inventory](../../../development/reports/reliability-contract-inventory.md) remains
supporting discovery material, not normative authority or current verification.

## Entry conventions

A contract has `id`, `title` and a nonempty `obligations` list. An Obligation has
`id`, `participant`, `activation`, `guarantee` and an Assumption Assignment
representation (with any future unresolved applications explicitly distinguished). The
semantic tuple remains exactly $(P,C_{\mathrm{act}},G)$; status, traceability and explanatory fields
are specification metadata, not additional mathematical components. Assignment
remains external and conjunctive. Empty `assumptions: []` assignments remain valid.
Every application is an object; none of the ten established declarations is
parameterless. Parameterless specifications omit `parameter_space` and use the
model’s singleton-domain interpretation, never an empty or dummy domain. RC organization and namespaces imply no
common applicability or inheritance. Declaration identity plus parameter instantiation distinguishes
specification instances even when their responsibility tuples are extensionally
equal; neither is an extra tuple component.

IDs are globally unique, semantic, dot-separated names prefixed by `rc`,
`obligation` or `assumption`. Relocation or RC regrouping alone does not change
identity. Local predicate names, when present, are unambiguous within an
Obligation; not every node needs one. These names are specification references,
not runtime UUIDs or new domain identities.

Each predicate node contains exactly one of:

```yaml
predicate: Natural-language history predicate.
```

```yaml
all_of:
  - predicate: First required property.
  - not:
      predicate: Excluded property.
```

```yaml
any_of:
  - name: first-alternative
    predicate: First sufficient alternative.
  - predicate: Second sufficient alternative.
```

`all_of` means conjunction, `any_of` inclusive disjunction, `not` negation.
These objects nest recursively; an optional `name` labels any node. Do not mix
bare strings and objects or invent a temporal DSL. Temporal scope is explicit in
natural language. Activation reads only a finite prefix; a Guarantee may constrain
past, present, intervals or future history. No new activation-coverage axiom,
Commitment object, mandatory discharge field or Observation Model is introduced.

## Status and traceability

Status is per Obligation, independently of `implementation_status`:

| Status | Meaning |
| --- | --- |
| `established` | Existing explicitly approved requirement normalized here |
| `designer-decision` | New direction explicitly selected, but exact concrete fault/scope formulation remains under review |
| `approved-future` | Approved future responsibility, with detailed boundaries still requiring review |
| `candidate` | Concrete proposed predicate awaiting approval |
| `incomplete` | Predicate depends on missing decisions and cannot yet be adopted as a complete guarantee |

Review-pending status must not be read as implementation acceptance. A selected
principle can be established while its proposed predicate is incomplete.
`implementation_status` is `implemented`, `partially-implemented`,
`not-implemented` or `unverified`; implemented means supporting mechanisms exist,
not universal satisfaction. Unsupported behavior is stated as an exclusion in
predicates/limits, never as a fictitious positive guarantee.

`traceability` groups specification, implementation and verification entry points
at RC level to avoid repetition across related Obligations. Paths are relative
to repository root, with symbols/test names after `:` and multiple references
separated by `;`, with symbols within one path separated by commas. Each obligation inherits these evidence entry points, not
Assumptions. Broad test-file references do not assert every predicate is covered.
`rationale`, `review_questions`, implementation status and evidence are non-normative.
Question keys link to headings in the [review document](../catalog-review.md).

## Participant roles

| Role | Responsibility scope |
| --- | --- |
| Folio | System-wide behavior supported by participant obligations |
| Backend | Managed API/execution/persistence/lifecycle responsibilities, potentially spanning successive instances when explicitly specified |
| RequestingFrontend | A protocol client interpreting admission/results and participating in paired Push; no prescribed UI architecture |
| OfficialFrontend | Folio's shipped Frontend, including its Event Loop, navigation and current Viewer |
| DraftPreservingFrontend | A Frontend explicitly undertaking draft/submission protection; includes planned official workflows, not every client |
| Repository | Authoritative persistence/filesystem responsibility within Backend |
| Catalog | Joint projection/publication role implemented by MetadataCatalog and CatalogCoordinator with their distinct responsibilities retained |
| CommandExecutor | Checked instruction/evaluator responsibility within Backend |
| RecoveryParticipant(q) | The one participant individually assigned by composite instance q; every separately assigned participant is independently quantified, not an existential choice or new service/class |

Successive runtime instances may fulfill one role; that does not promise that a
Process survives termination. Roles do not imply exclusive transfer: Frontend
preservation and Backend completion can overlap. CatalogMaintenance orchestrates
reconstruction; Repository, MetadataCatalog and CatalogCoordinator retain the
accepted CAT-FACTORY-01 boundaries.

## Assumption review and verification

The revised model permits independently parameterized Assumptions and Obligations.
For fixed parameters an Assumption remains a complete-History Predicate; its
Extension is a subset of the History Space. The model-level granularity problem
is resolved by per-instance applicability and universal quantification, not by
intersecting applicability across all instances. State positions are not implicit
parameter values; ordinary specification quantification binds parameters.

### Declaration-owned Parameter Spaces

E-I and E-III use this structure only on individual Assumption or Obligation
declarations:

```yaml
parameter_space:
  name: RecordMoveInstance
  symbol: q
  domain: >
    An individual authorized Record Move and its source, destination,
    authorization and Revision context.
```

`name` is a human-readable space name, `symbol` its locally bound variable, and
`domain` the normative admissible set. The symbol is scoped to the containing
Participant expression, Activation, Guarantee, Assumption Predicate and applications.
Assumption symbols (`x` in the current declarations) are independent of Obligation
symbols (`q`). Reusing symbols or names never shares instances. An unqualified
"specified" or "this" instance in a predicate refers to that declaration's bound
parameter; `q` may be composite, and named components are projections of that
specified instance, not additional free variables. No type registry or runtime
identity is implied. `definition` remains the recursive Assumption Predicate,
visibly distinct from `parameter_space.domain`.

Parameterized declarations have exactly `name`, `symbol`, `domain`. Parameterless
ones omit the entire field. RCs have no Parameter Space, inherited parameters,
shared applicability or RC-wide bindings. Group B's former RC shorthand has been
expanded into independently declared Obligation domains. Unrelated established
parameterless duties remain parameterless.

### Assumption Applications

E-II uses objects uniformly, with ordinary mathematical function application:

```yaml
assumptions:
  - assumption: assumption.environment.storage.conforming-semantics
    argument: >
      The storage interactions for preparing the durable intent of operation q,
      in its storage environment during its preparation attempt.
```

A parameterized Assumption requires an admissible semantic `argument`; an application
of a parameterless Assumption omits it. Direct `argument: q` is valid only when q
itself is admissible. Names need not match across spaces. Empty `assumptions: []`
means an empty Assignment and the whole History Space as Applicability Domain.
Bare IDs are not canonical application syntax. The Assignment remains external
to the homogeneous Obligation 3-tuple and conjunctive per instantiated declaration.

Several objects may reference the same declaration with distinct arguments. Only
identical applications are duplicates; shared IDs alone do not make them identical.
Natural-language arguments identify semantic contexts, not executable selectors.
Their intervals have fixed responsibility/event boundaries evaluated within history;
they cannot select convenient successes, ignore failed interactions or choose an
arbitrary operation/interruption. Folio failure to discover information or schedule
work does not remove its admissible parameter instances.

### Completed applications and future unresolved bindings

All current Assumption Applications have explicit admissible arguments; no pending
application records remain. [D30](../../decisions.md#d30--external-invalidation-and-catalog-closure)
establishes the tenth declaration and binds the six Move/Save/Create completion
cases, resolving Group E's last general blocker. This completes representation and
general applicability closure, not every workflow predicate or implementation claim.

If a future application is genuinely unresolved, preserve its declaration reference,
affected Obligation, intended direction and exact issue separately under explicit
pending status; never invent an argument or replace it with an empty Assignment.
Only resolved objects belong in `assumptions`. Structural validation cannot establish
natural-language admissibility or promote future requirements to implementation.

### External interaction and Policy A

The following Assumptions have different responsibility boundaries:

| Declaration | Constraint |
| --- | --- |
| `assumption.external-interaction.storage.coordinated-access` | External writers must not bypass the applicable Folio coordination boundary for managed authoritative information; violation is unsupported external interaction or misuse. |
| `assumption.external-interaction.operation.completion-prerequisites` | External actions must not invalidate authorization or authoritative prerequisites necessary to fulfill a particular outstanding durable operation. |

Permitted out-of-session editing is not necessarily misuse, but may invalidate an
outstanding operation's prerequisites. The new condition is operation-specific and
does not prohibit external modification generally or extend managed coordination
over Backend downtime. A user-initiated supported Folio API mutation is Folio-managed
execution, not automatically external invalidation. Folio owns admission, authorization,
concurrency and outstanding-responsibility coordination.

Unrelated Record changes, harmless authoritative changes, process/OS failure alone,
Folio-created invalid state and Folio-managed mutations do not violate the new
Assumption. Its interval ends with fulfillment or legitimate discharge; later changes
do not retroactively exclude an already resolved responsibility. It assumes neither
successful execution/Recovery nor general operation completability.

**Policy A — No External Invalidation:** an external prerequisite invalidation while
the durable responsibility is outstanding can exclude that complete history from the
corresponding completion Applicability Domain. Restoration of the prerequisite does
not make this complete-history Assumption true again. This does not establish the
stronger eventual-prerequisite-stability completion policy. Applicability failure is
not a discharge event and does not authorize forgetting the responsibility. Independent
preservation, context retention, authorization, containment, restriction integrity,
truthfulness and non-abandonment have no new assignment. If authorized progress becomes
possible again, non-abandonment applies under its own conditions; earlier conflict
cannot justify permanently ignoring available authorized work.

### Ordinary execution and interruption coverage

Six liveness declarations now have paired ordinary-execution and
`.after-interruption` declarations: Move/Save/Create completion, non-abandonment,
service restoration and protected-draft access. Their original IDs own the ordinary
case, retaining the original Guarantee as one alternative. The other alternative is
an actual relevant service interruption while the responsibility is outstanding,
which activates the paired duty; it is not completion or discharge of the underlying
responsibility. The ordinary scope explicitly includes its initially responsible
runtime, without imposing Runtime Survival or a restart requirement.

Each counterpart binds q to the original responsibility r and a particular service
interruption j with the required participants. Activation tests j's occurrence while
r remains outstanding, without requiring recognition, successful initialization or
resumption. `argument` supplies that explicit j to Eventual Service Resumption.
Every relevant interruption has its own universally quantified instance; no first,
last, single or favorable interruption is selected. Normal histories must satisfy
the original ordinary Guarantee. Interrupted histories activate the continuation
case whether service interruption is forced or orderly. Repeated interruptions may
precede the stable opportunity already required by the unchanged resumption Assumption.
An internal scheduling failure, deadlock or label cannot itself count as interruption;
Folio-owned failures are not external exclusions. No conditional Assignment, new
extraction function, scheduler, execution architecture or new model is introduced.

For non-abandonment, authorized opportunity still comes from independent external
and authorization facts. For restoration and access, continuing prerequisites stay
in temporal Guarantees, not future-dependent Activations. Discharge/retention,
recognition, transmission gates and authorization do not acquire liveness Assumptions.

### Derived queries

Declaration references are IDs appearing in resolved applications or explicitly
pending records; distinguish those two sources. Used declarations are the union of
resolved referenced IDs over a collection; common declarations are the intersection
for a nonempty collection. Queries including pending references must label them
pending and cannot imply an instantiated Assignment. For specified instantiated
Obligations, used/common instantiated Assumptions are the union/intersection of
the actual applications, as defined by the model. Equal declaration IDs with
different arguments do not establish equal Assumptions, Extensions or Applicability
Domains. None of these derived queries creates RC-wide assignment or inheritance;
do not maintain a duplicate authoritative index.

### Assignment design guidelines

Choose parameters at the semantic granularity required: separate operation or
information instances sharing one Record Identity may need independent
applicability. Neither universal Operation Instance parameters nor runtime IDs are
required. Define each Assumption independently of its using Obligations; the using
specification chooses the appropriate application.

Where safety and liveness require different applicability, consider independent
Obligations. Do not mechanically split mixed Guarantees. Failure to restart,
resource exhaustion, disconnect or runtime termination must not remove independent
preservation duties. Never assume recoverability, successful Recovery, valid
Folio state, correct scheduling or the possibility of intended completion as a
substitute for an external prerequisite.

The following is assignment guidance, **not** a normative matrix or automatic
family-wide assignment:

| Responsibility | Potential Assumptions / boundary |
| --- | --- |
| Durable draft preservation | Storage semantics; no external irreversible loss |
| Submission preparation gate | None; withhold transmission if protection is unavailable |
| Replacement preservation | Storage semantics; irreversible loss; applicable coordinated-access scope |
| Durable Move/Save completion | Applicable storage assumptions; external progress; eventual resumption; eventual external resources |
| Recovery information retention | Storage semantics; irreversible loss; applicable coordinated-access scope |
| Ordinary runtime cleanup | Runtime survival; external progress where appropriate |
| Outcome truthfulness | Normally no communication-availability condition |
| Eventual communication delivery | Communication availability and relevant execution assumptions; no universal delivery duty |
| Checked Command validation | Do not exclude incorrect authoring or ordinary defects |
| Catalog reconciliation | Determine separately for the particular safety/liveness responsibility |

Runtime Survival never conditions cross-interruption preservation/completion.
External progress excludes no Folio scheduling, deadlock or starvation defects.
Coordinated access preserves the existing out-of-session editing boundary; its
managed interval is not extended between interruption and Recovery; D30 supplies
the separate operation-specific completion boundary. Communication and
cooperative-native-code declarations may remain unused. See the selected
[initial Fault Coverage](../README.md#initial-fault-coverage) for the target boundary.

For each activation, verification identifies applicable assumptions, required
history properties, relevant termination/discharge facts, evidence and its limits.
Distinguish out of scope, not activated, fulfilled and violated from insufficient
evidence and an incomplete observation awaiting eventual fulfillment. The latter
are verification limitations, not new truth values in complete-history semantics.
Existing finite tests are evidence only. No runtime interpreter, Contract Graph,
permanent validation framework or universal transaction mechanism is required.

## Group C consolidation

[D27](../../decisions.md#d27--reconciliation-and-service-responsibilities) selects
C-I scoped restriction permission (conservative global restriction permitted),
C-II evidence-based outcomes without universal history lookup, and C-III conditional
eventual restoration. The added review entries are approved future requirements,
not implementation claims. Each declares its own Obligation `parameter_space`;
there is no shared applicability domain; E-I–E-III now supply the final syntax.

Existing declarations are reused rather than copied:

| Group C application | Existing owner |
| --- | --- |
| Authoritative basis / non-repair | `rc.catalog.authority` |
| Candidate validation / retained snapshots | `rc.catalog.publication` |
| Global Inconsistent restrictions | `rc.catalog.consistency` |
| Full/Scoped Refresh and Check limits | `rc.catalog.reconciliation` |
| Runtime interruption does not discharge durable completion | Group B operation-specific completion/retention and `rc.recovery.completion.discharge` |
| Frontend retry authorization / missing confirmation | `obligation.communication.retry.uncertain-outcome` and `rc.communication.request.outcome` |

Recovery readiness and responsibility-resolution independence add future scope
beyond those established projection guarantees. No separate authoritative-basis
Obligation or general eventual-completion Obligation is introduced. Intervention
applies Group B authority boundaries to unresolved resolution choices.

Outcome assessment is declared separately for Backend and RequestingFrontend,
so one participant's fulfillment cannot substitute for the other's. Backend retry
integrity supplements the existing Frontend retry contract. No new role or runtime
component is introduced. Empty assignments on safety duties demand conservative
handling when evidence is unavailable, not successful evidence retrieval.

Non-abandonment and restoration now use explicit, individually scoped applications
and paired interruption instances; no family-wide automatic matrix applies.
Projection correctness continues under its
existing contracts; no new conditional assignment weakens publication or readiness
safety. Structural validation cannot prove natural-language argument admissibility.

## Group D consolidation

[D28](../../decisions.md#d28--frontend-preservation-responsibilities) selects D-I
checkpoint policy freedom with meaningful progress, D-II mandatory pre-transmission
protection, D-III evidence-based authoritative-protection discharge and D-IV eventual
authorized accessibility with legitimate supersession and no age-based abandonment.
The YAML records approved future requirements, all not implemented.

Existing `rc.frontend.draft.preservation`, `rc.frontend.submission.preservation` and
`rc.frontend.preservation.discharge` retain their IDs. In particular, the existing
`obligation.frontend.draft.checkpoint-integrity` remains the durable-retention owner;
new checkpoint-establishment predicates do not duplicate that responsibility.
Context preservation owns authoritative-update isolation. Existing reconnection,
IPC outcome/retry and Group C evidence duties continue without duplicate entries.
New establishment, workflow-boundary and restoration RCs supply missing scope.
Each Obligation declares its own information/workflow-specific Parameter Space.

Draft, submitted, authoritative and reconciliation information are overlapping
semantic descriptions, not runtime states. Independent version responsibilities
may share a physical representation. Record or Editor identity alone is insufficient;
no edit UUID or runtime instance allocation is required. Official applicable
workflows owe these duties; third-party clients may adopt equivalent preservation
without making Backend correctness conditional on it.

Checkpoint correctness, prior-information retention, truthful status, restoration
fidelity and authorization are separate where applicability differs. Storage,
execution, runtime-survival, resource and relevant resumption applications now have
explicit declaration-local arguments; workflow refinements remain identified.
Runtime Survival
can constrain establishment during an editing runtime, never established retention;
resumption is relevant only to actual interruptions. Submission/release safety gates,
truthfulness, discharge, cleanup, version isolation and authorization have empty
assignments and can be satisfied conservatively without successful storage access.

Exact submitted information, established target identity, applicable expected
Revision, creation context, correlation and workflow-required base information need
protection; serialized IPC messages and duplicate copies are not required. API
Success semantics remain unchanged. Acceptance is no responsibility transfer.
Current equality does not prove historical completion or sufficient authoritative
protection. Remaining evidence and authorization refinements belong to the
[review questions](../catalog-review.md), not another comprehensive A–D review.
