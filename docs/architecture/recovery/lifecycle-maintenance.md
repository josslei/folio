# Backend Recovery lifecycle and maintenance

**Status:** implemented infrastructure consolidation following D35. This document
owns invocation policy and internal observations; [Journal](journal-implementation.md)
owns physical reclamation and business protocols own fulfillment. It does not
establish blanket Reliability Contract satisfaction.

## Execution and progress

Backend ownership precedes RecoverySystem provisioning. Discovery occurs before
ordinary Catalog initialization. One bounded initial continuation can reconstruct
a partially established authoritative representation; unresolved work enters
restricted Serve rather than an invented Ready state. Existing RequestCoordinator
workers execute the Recovery Composite without a Frontend Session.

The existing one-second coordinator poll admits at most one internal Recovery
Process. Restricted service or an unready Catalog remains eligible at that cadence.
Healthy service admits a scan/maintenance opportunity every 30 seconds, with the
first opportunity immediate. Admission has one reserved internal slot and uses
the existing exclusive Recovery Reservation and writer progress barrier. No new
thread, timer service or scheduler exists. An unfinished attempt prevents another
admission. Each attempt selects at most one inactive supported Ticket using the
rotating identity cursor; corrupt or unsupported work does not consume that
selection when independently eligible work exists. Namespace and history bounds
remain explicit; this is bounded work, not a wall-clock completion guarantee.

Runtime claims retain ownership and exclude concurrent continuation. Claim release,
ordinary/fatal failure and shutdown do not close Tickets. Stopping disables new
admission, drains accepted work, then finalizes Catalog and Recovery before releasing
dataset ownership. Shutdown performs no drain-until-resolved loop or maintenance
sweep. Restart rediscovers durable work; runtime cursors and diagnostics need not survive.

## Reclamation policy and ordering

A discovery invocation first reconciles Journal establishment and protected Entry
envelopes, then validates Ticket histories and records outstanding work. Only after
successful evidence reconciliation does it invoke `Journal::maintain(16, 4)`:
at most 16 histories examined and four whole Ticket files removed. Listing remains
bounded by Journal's namespace limit; maintenance is not a streaming storage engine.
There is no age retention requirement or historical receipt service: any validated,
durably Closed Ticket is eligible. Open Tickets are never closed by maintenance.

Envelope retirement must precede loss of its Closed association. Reconciliation
confirms the protected payload directory even when its scan is empty, covering an
unlink whose previous directory synchronization failed. Unreadable or ambiguous
payload/Journal evidence skips reclamation. This prevents a retired envelope from
being rediscovered as new work after its Closed Ticket disappears. Normal and
Recovery business closure ordering is unchanged.

Journal serializes maintenance with handle access, confirms closure and the root
retry barrier, invalidates affected handles before unlink, and synchronizes removal.
Existing handles can observe NotFound; cleanup never implicitly closes them. Its
rotating cursor advances across Open and failing histories. Failed maintenance may
have made partial physical progress; retained evidence reports publication versus
confirmed durability. Subsequent invocation confirms an uncertain namespace removal.
No global compaction or separate persistent maintenance state is introduced.

## Restrictions and diagnostics

Restrictions derive from unknown discovery, all known unresolved work and Recovery
claims, rather than the latest attempt result. A missing previously observed Open
Ticket is not closure. Completion of one Ticket does not clear another's restriction.
Catalog reconciliation must separately establish supported readiness. A maintenance
error alone neither establishes business inconsistency nor sets discovery-required;
ordinary reclamation failure is diagnostic and retried. Fatal exceptions retain
their original context and reach the existing lifecycle fatal boundary.

`RecoverySystem::diagnostics()` returns a synchronized in-memory snapshot: outstanding,
active, recovering and unsupported counts; latest discovery error; whether the latest
scan attempted maintenance; last maintenance error; and cumulative confirmed removal
count (a lower bound after partially failed invocations). Counts describe the latest
completed discovery and current runtime claims, not an omniscient durable inventory.
Recent unresolved attempts are classified as Blocked, Conflict, InvalidEvidence or
Unavailable from actual application error codes. They are per identity, cleared on
confirmed resolution, and never used as authorization or persistent lifecycle states.
An unclassified failure remains Blocked; no inference of conflict is invented.

BackendContext retains the latest full ProcessCompletion; RequestCoordinator::Completion
retains authoritative and separate Journal effects and fatal exceptions. FatalErrorReporter
remains the lifecycle diagnostic owner. Diagnostics do not duplicate payloads into
logs, retain completed operation history, or change IPC. External presentation remains
deferred. An observation of current equality is not historical proof.

## Ownership and remaining limits

Shared Persistence owns generic protocols; Journal owns framing and physical reclamation;
RecoverySystem owns claims, discovery, diagnostic observations and maintenance invocation;
operation-specific EntryWriteResponsibility shares envelope establishment/association/
retirement for the actually compatible Record writes and Directory Create. Move retains
its different information and publication receipt protocol. NormalRepository continues
to own authoritative representations and continuation validation. No new general resolver
or Orchestrator is introduced.

REC-TERM-01 is resolved by `RequestCoordinator::Completion`, runtime request completion
state distinct from persistent Journal Tickets. REC-MAINT-NAME-01 is resolved by
`removal_budget`, bounded in whole Tickets. The native default remains 4096 removals;
production explicitly selects four.

Namespace overflow, ambiguous pre-activation envelopes, unsupported representations,
conflicting authoritative information and missing evidence remain conservative blockers.
They need justified resolution, not deletion. External storage availability, executor
progress and intact synchronized prefixes remain assumptions. There is no guarantee
for arbitrary hangs. Native Linux, split-mount layouts, Windows directory durability
and hardware power-loss verification remain gaps. See the [verification inventory](backend-verification.md).

## Obligation audit corrections

The [Backend audit](backend-verification.md) corrected two concrete progress paths.
Discovery uses Journal's bounded partial namespace observation after an establishment
error; candidates still require full native history validation. Uncertainty remains
restricting and disables reclamation/new envelope association through incomplete evidence.
Strict enumeration remains unchanged. Safe existing work can progress without deleting
an ambiguous artifact or pretending discovery is complete.

For multiple valid interrupted Moves with duplicate pairs, exclusive Recovery execution
reads Open Move contexts and Repository independently validates exact authoritative pairs
before excluding redundant sources from a private ownership graph. Ordinary reconstruction
and Catalog publication retain complete validation and duplicate refusal. The projection
is neither a publication receipt nor historical completion evidence.
