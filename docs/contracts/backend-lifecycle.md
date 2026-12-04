# Backend lifecycle and ownership contract

**Status:** implemented for the current Normal Backend. This is the authoritative
contract for lifecycle sequencing, resource ownership, cleanup and module failure
containment. [IPC](ipc.md) owns transport/admission details; [Storage](storage.md)
owns Catalog/Index/Marker safety. The [system overview](../architecture/system.md)
explains component relationships.

## Command Process integration

A Command [Process](../architecture/command-system.md) is distinct from the OS
Backend process. Explicit Backend business submissions can have no Frontend Session;
do not fabricate one. Retain accepted Process context across suspension and
connection loss; close admission, drain applicable accepted work and release
Reservations before finalization. The current lifecycle below remains the baseline.
Accepted DF verifies last-Frontend shutdown and optional-context work retention together;
no autonomous background producer, cancellation or bounded-hang guarantee is added.
Fatal safety constraints cannot be downgraded by Composite failure handling. Review
future exception adapters against the known-defect contract before new execution.

The [Recovery System](../architecture/recovery/README.md) distinguishes responsibilities
from their runtime representation. Existing retained-work and orderly-draining
contracts do not promise execution across Backend crashes. That commitment remains
an open Reliability Contract question; losing a Process does not itself establish
that all applicable responsibilities were discharged.

## Principles and invariants

The lifecycle owner controls termination; modules return errors. Applicable cleanup
obligations survive ordinary operational failure. Ownership outlives explicit
Catalog finalization. Stop admission and settle accepted execution before closing
workers and finalizing Storage. Reporting does not certify consistency or replace
finalization; Report attempts sanitized fatal availability delivery through the [bounded Push path](ipc.md#report-and-finish) before Finish closes sessions.

## User configuration and executable

One OS user has one Folio data configuration with separately configurable Normal/Vault authoritative roots. OS accounts provide user separation. There is no Multi-Workspace Manager, named Workspace selection, registry, or management UUID.

The agreed direction is a single `folio` executable: default invocation launches TUI; command arguments request CLI operations such as `folio todo ...`. Exact grammar is Open/Deferred. Both modes use the same formal Public Application API. Current default `folio` opens the Logs/Documents/TODOs Browser; private Backend dispatch is implemented as described below.

The same executable has an internal Backend mode. Process launching and exclusive ownership are implemented in Phase 4.1a;
connection handshake and readiness in 4.1b. Default TUI startup connects to or
launches the Backend and retains its connection.

## Lifetime and exclusivity

The lifecycle states are Bootstrap → Serve → Stopping → Report → Finish, with
ordinary failures routed to Report and mandatory Finish. Start on demand. At the
final Frontend disconnect stop admission, drain accepted operations, finalize
Catalog state and release resources. A bounded ten-second initial connection
window allows the launching Frontend to arrive; established sessions have no
arbitrary idle delay or permanent daemon lifetime.

An OS lock prevents concurrent Backend owners. File existence is not lock ownership. OS termination releases locks; stale files must not permanently block startup. Keep lock identity outside independently clearable Cache. Locking and [Session Marker](../development/plans/recovery.md) have different purposes. Startup/connect/shutdown races need tested protocol design.

The Backend supplies known UUIDs/locators, Ready-state checks, creation checks and matching result callbacks, and serializes check → persistence → Catalog synchronization. It invokes initialize only after acquiring exclusive ownership, then finish_session after stopping/draining work during orderly shutdown, with explicit errors/retries. finish_session orders shutdown_save before durable Marker removal; shutdown_save alone leaves the Marker intact. No destructor persistence or runtime once-only save guard is used.

## Process startup and ownership

Frontend launching and discovery live in `app/src/`; Backend
ownership and lifecycle live in `server/src/runtime/`. Shared IPC primitives and
protocol codecs live in `lib/`. Each module owns its headers; only the
[dispatcher](../../app/src/main.cpp) consumes both role entry points. Presentation
stays in `app/src/tui/`. Public read operations, Browser navigation and Push query
invalidation, Directory browsing and the read-only Record Viewer are implemented.
CLI operations, Record Editor/close workflows, maintenance controls, buffers and
bounded reconnection remain deferred.

`app/src/main.cpp` uses a preliminary CLI11 parser to detect private `--backend-process`, allowing unrelated arguments and disabling help handling.
If present anywhere, all other arguments are ignored. The switch is absent from
help. Otherwise CLI11 parses normal Frontend arguments.
CLI11 handles help, invalid arguments and parser exit statuses; no separate
execution parser or request model is maintained. Frontend launch lives in app/src/frontend/connection/backend_launcher.cpp, OS process mechanisms in
app/src/process.cpp, Backend entry in server/src/backend.cpp, and exclusive
ownership in server/src/runtime/repository_ownership.cpp. Unrecognized/incomplete arguments fail before opening
the TUI. This argument
format is private bootstrap plumbing, not a supported command/configuration API.
The Frontend function `launch_backend()` in `backend_launcher.hpp` resolves the
current executable through private OS helpers and starts it with only
`--backend-process`. Paths come from configuration, never command-line arguments.
Successful launch means process creation, not ownership or readiness.

`ConnectionSession::connect()` and `connect_or_start_backend()` establish an owned
Frontend session in `app/src/frontend/connection/connection_session.cpp`. `BackendConnectionHandle`
takes exclusive session ownership and exposes asynchronous typed Application
calls; its session executes blocking IPC on the Request Worker.
These Frontend facilities are reusable by a future GUI. The TUI holds a session during its lifetime; it does not implement process
launching or IPC connection policy. Generic `launch_process()` and
`current_executable()` declarations and implementations are role-private in app/include/process.hpp and app/src/process.cpp. Tests receive explicit private include access; no
Frontend implementation source is compiled into tests.

On POSIX, `launch_process()` uses a detached double-fork/exec sequence. All C++
argument preparation happens before fork; children perform only signal-safe OS
operations before exec. The intermediate is reaped by the caller, the final
process is adopted by the OS reaper, terminal streams go to `/dev/null`, and
unrelated descriptors are closed. A close-on-exec pipe reports exec errors; it
is not application IPC. The process may outlive its launcher. Environments using
an application subreaper must reap their adopted children; this utility does not
change global SIGCHLD policy. On Windows, `CreateProcessW` uses native Unicode
arguments, detached execution and disabled handle inheritance; returned process
and thread handles are closed. Process IDs are diagnostic and may be reused.

`RepositoryOwnership::acquire(paths)` is called **only in the Backend**, before any
Catalog lifecycle access. Its move-only RAII value holds nonblocking exclusive
locks until destruction or process termination. POSIX uses `flock`; Windows uses
`LockFileEx`. RAII releases handles only, never saves an Index or clears a Marker.
`AlreadyOwned` is distinct from invalid paths, permission and other I/O errors.
Partial acquisition releases every already-acquired handle.

Lock targets are centralized in the ownership implementation:

- `<application.state>/backend.lock` protects the user's configuration owner.
- `<normal_root>/.folio-backend.lock` protects the physical Normal root even when
  different State directories or filesystem aliases are supplied.
- `<vault_root>/.folio-backend.lock` protects an **existing** Vault root. An absent
  Vault is never created for locking; future Vault initialization must establish
  its ownership before use.

Missing State/Normal directories may be created during explicit acquisition.
Existing root aliases are canonicalized, with existing StoragePaths overlap
validation retained. State locking cannot live beneath Cache or Runtime. Lock
files must be regular, not symlinks/reparse points; POSIX additionally rejects
foreign-owned and hard-linked lock files. Files are never truncated or removed.
They may remain indefinitely without implying a running owner. Multiple
candidates contend on the same physical file; a loser releases its other locks.
These support files are not authoritative Entries and must be excluded from
future Git synchronization.

This is cooperative local-filesystem ownership, not a security boundary against
external writers. Do not unlink/replace lock targets or roots during ownership.
Cross-user shared storage is not a supported service: permissions/ACLs may deny
acquisition, and no cross-user registry or permissions provisioning is supplied.
Network-filesystem locking semantics require separate validation. Acquiring these
locks alone does not establish a durable Session Marker or application readiness.
See the OS contracts for [flock](https://man7.org/linux/man-pages/man2/flock.2.html)
and [LockFileEx](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-lockfileex).

The executable dispatches Backend mode to the single public
`folio::application::run_backend()` entry point. Backend startup resolves
configuration and effective paths internally, then acquires ownership before
initializing Storage. Tests inject effective startup paths explicitly with
isolated temporary paths; no Storage types appear in the public Backend header.
Platform path resolution alone creates nothing. Configuration loading may create
missing configuration from the factory template; it does not initialize Storage.

## Ownership and endpoint resource grouping

`RepositoryOwnership::acquire()` acquires the Repo locks and then establishes the
IPC listener. Its private implementation retains both resources. Failed endpoint
setup releases the acquired locks. Endpoint addresses are derived by the shared IPC settings helper from resolved
application paths; IPC transport no longer depends on StoragePaths or Repo identities.
Endpoint derivation is not a second configuration loader.

The Backend serves connections through `RepositoryOwnership::accept()`. Before
explicit Catalog finalization it calls `stop_listening()`, which closes admission
and removes its owned endpoint while retaining Repo locks. Destruction also closes
the listener before releasing lock handles. Neither operation saves the Index or
finalizes the Marker; those remain explicit Backend lifecycle responsibilities.

## Module failure containment

**BACKEND-01 completed:** the NormalRepository, MetadataCatalog,
CatalogCoordinator, Query and runtime/lifecycle review found no confirmed
production defect at that snapshot. Mutation integration subsequently completed
pre-write readiness, operation-specific validation and persistence-evidence mapping;
DF further tightened checked execution and unexpected-exception propagation.
Post-persistence callbacks cannot substitute for preconditions.

The review verified failed-candidate isolation, old-view preservation, Inconsistent
Index-save refusal, Marker retention, primary/secondary error preservation and
request-specific failure routing. Regression evidence remains in
[Repository callback tests](../../tests/storage/normal_repository_callbacks_test.cpp)
(`NonstandardPreflightExceptionDoesNotPoisonSession`),
[Access tests](../../tests/application/metadata_access_test.cpp)
(`MalformedRecordFailureDoesNotPoisonOtherReadsOrFinalizeSession`,
`FinalizedSessionRejectsAccessAndManagedCreation`) and
[multi-Frontend integration tests](../../tests/application/metadata_access_integration_test.cpp)
(`MissingWrongTypeAndStaleErrorsLeaveConnectionUsableWithoutDiscovery`). The
original macOS Debug audit passed 378 regular tests; current DF evidence supersedes
that count. New operations still require corresponding boundary review; no
arbitrary-hang, exhausted-allocation, power-loss or other-platform proof follows.

Backend modules, currently `NormalRepository`, `MetadataCatalog`, and
`CatalogCoordinator`, must not terminate the process on operational failure.
If a module's internal state cannot support correct execution, it must reject
the affected operation with an explicit error rather than continue unsafely.
Errors must remain available for collection; a later error must not erase an
earlier failure. Fatal, unresolvable errors must be recognizable so the Backend
lifecycle owner can initiate termination. Modules do not terminate the process
themselves. Forced termination, crashes, and failures that make further execution
impossible are outside this ordinary error-handling guarantee.

Nonfatal operation errors must not terminate the Backend. Return them through
Application error contracts to the requesting Frontend; do not broadcast a
request-specific error to unrelated Frontends. For example, a Save failure for
Frontend B belongs to B's final response, not to Frontend A's browsing session.
The request/response path already routes current Query results to their
originating connection; Normal Mutation final results follow the same routing.

If a failure also changes shared service availability, affected Frontends may
need a separate availability notification. That notification must contain only
relevant, safe shared-state information, not another Frontend's operation error
or sensitive context. Future lifecycle/Push notification design must explicitly
define recipients. Error severity alone does not determine broadcast scope.
Fatal, unresolvable service failures are handled by the lifecycle owner;
ordinary operation rejection and lifecycle termination remain distinct.

The executor continues consuming accepted requests, invoking handlers and
retaining their actual results or exceptions. Draining guarantees an execution
attempt, not success. Modules enforce their own state and operation preconditions;
the executor does not add a general health check or classify which queued
operations may succeed after a previous failure. BACKEND-01 scope and regression
evidence above record verification of this principle.

`run_backend()` defines five lifecycle states: Bootstrap, Serve, Stopping,
Report, and Finish. Bootstrap performs configuration, ownership acquisition,
and Storage initialization. Serve serves connections. Stopping closes admission.
Unrecoverable failures in Bootstrap, Serve, or Stopping go to the same Report state;
Report always proceeds to Finish, including when reporting fails. BackendStateMachine
executes Finish's final cleanup action before finishing, rather than merely
using it as a loop termination condition.

The independent private `BackendStateMachine` module only executes registered
handlers and follows the supplied transition table. It has no Storage, IPC, or
configuration dependencies. `backend_states.cpp` implements five standalone
handlers and registers them once against a shared data-only `BackendContext`.
`run_backend()` shows the transition table and assembles the machine with those
handlers. Handler implementation changes do not alter the lifecycle table.
State-machine tests register synthetic handlers directly; no production test hook is
needed.

Finish closes admission even when Stopping was bypassed, attempts session finalization only
after successful initialization, and releases resources including ownership.
Failed startup cannot certify an incomplete Catalog or clear its Marker.
Finalization failure or an ordinary finalization exception still allows resource
release. Final cleanup diagnostics use the process logger; they are retained internally
without returning to Report.

The context retains ordered typed diagnostics tagged with their lifecycle phase.
Process, IPC, and Coordinator errors keep their codes, paths, system errors, and
nested causes; exceptions keep their exception pointers. The first failure is
primary and later reporting/cleanup failures append without replacing it.
Formatting occurs only for presentation. The successful-initialization flag records
a cleanup obligation established during startup, not current consistency:
Coordinator retains authority to reject unsafe finalization and preserve its
Marker. Resource ownership itself determines which handles need release.

Report retains the existing bounded startup handshake rejection where an endpoint
was established, without printing internal diagnostics to the terminal. Configuration and ownership
failures before an endpoint exists still lack reliable Frontend delivery. On serving failure accepted work drains before final resource release; no final
broadcast is guaranteed. Report attempts sanitized Fatal availability delivery to
usable paired Push sessions and waits for receipt ACKs, recipient failure or the
configured delivery timeout before Finish. Multiple Frontends remain independent,
and the final disconnect ends the session. Pre-IPC bootstrap delivery and complete
Frontend error presentation remain deferred.

Ordinary action exceptions follow the same failure transitions. If notifying the
owner of an action exception also throws, the executor retains both exceptions
and still advances toward Finish. The owner collects those notification failures
after the lifecycle ends. Logging failure cannot change retained operational errors or prevent resource release. These are execution-path guarantees,
not guarantees against process termination or resource exhaustion that makes
further cleanup impossible.

Platform runtime verification for this phase is macOS only. Windows/Linux native
execution, access-control and shutdown behavior still require platform testing.

## Backend lifecycle call flow — Implemented

Normal and abnormal termination retain distinct state transitions. Operational
failure does not promise successful execution of queued work: the executor
attempts each accepted action and retains its actual result or exception. Modules
remain responsible for checking their own preconditions and consistency.

```text
BACKEND MAIN THREAD        CONNECTION WORKERS          REQUEST COORD. THREAD      EXECUTION WORKERS
------------------------   ------------------------   ------------------------   --------------------------
run_backend()
[Bootstrap]
Load configuration
Acquire Repo ownership
Initialize Storage/Catalog
Establish durable Marker
  Failure -----------------------------------------------------> [Report]

[Serve]
Construct RequestCoordinator ----------------------> Start coordinate()
    Construct ExecutionPools --------------------------------------------------> Shared Access / one writer
                                                                                workers wait for tasks
Construct IpcServer (borrows coordinator and reporter)
IpcServer::run() [blocks]
  Wait/accept -----------> Start connection worker
                           Handshake -> Ready
                           Receive/decode
                           admit_operation() ---------> Shared bounded queue
                           Send Accepted               Select eligible Process
                           Wait for result             Grant Reservations ------> Resume / execute / encode
                           Deliver final result <------ Complete ticket <-------- Report completion
                           Repeat
  Accept more connections  Detect disconnection;
                           accepted work is not cancelled
  Stop condition
  Close admission/listener
  Failure -----------------------------------------------------> [Report]

[Stopping - normal]
drain_backend_requests() ------------------------------------> Dispatch remaining work -> Complete accepted work
                           Attempt final delivery      Collect completions
                           Reap exited workers         Exit coordination
Join coordination and all execution pools
Collect retained failures

[Report - also entered directly on Bootstrap/Serve failure]
drain_backend_requests()           Usable connections remain    Failure path drains/joins;
                           without new admission        normal path already drained
Collect retained failures
Existing startup rejection where applicable
Push sanitized fatal availability; bounded receipt-delivery window

[Finish]
Ensure drained [exceptional fallback]
close_connections() -----> Wake / close streams / exit
Join remaining connection workers
Finalize eligible Catalog (save Index; clear Marker only when safe)
Release RepositoryOwnership
```

The [Steps 5–6 plan](../development/plans/catalog-concurrency.md#lifecycle-and-thread-ownership)
records the design rationale. The diagram above describes the implemented concurrent
execution baseline; ordinary business work runs through typed Processes and scoped
Reservations. One write worker remains a temporary DF restriction.

`drain_backend_requests()` is idempotent and does not close usable connections. The
repeated calls establish the prerequisite on both termination paths and provide
Finish's exceptional fallback; they do not certify clean Catalog state.
`take_failures()` transfers and clears retained failures, without logging or
sending them. Connection workers parked after admission closes are woken by
Finish's cooperative stop signal; threads are not forcibly terminated.
Report sends sanitized fatal availability through paired Push;
keeping streams alive is resource preparation, not a placeholder wire message.
Catalog finalization eligibility, error propagation, and the transition table are
unchanged.

## Drain exception contract

Operation errors and exceptions are outcomes collected during draining, not
failures of draining itself. The executor catches action exceptions, retains
original exception pointers on tickets, publishes completion, and continues with
all remaining accepted actions. IpcServer retains handler failures for lifecycle
diagnostics without rethrowing them from `drain_backend_requests()`. Repeated draining
is harmless. Completion means execution has stopped, not that every action
succeeded or that Catalog state is consistent.

Report also retains unexpected drain-preparation exceptions locally so they
do not skip the reporting action. Finish retries draining before finalization;
catching an exception is not evidence that execution has stopped.

Do not add `noexcept` merely to hide thread/synchronization infrastructure
failures: termination would bypass cleanup, and incomplete draining must never
be represented as complete. This operational guarantee excludes failures that
make further execution impossible. See the hung-operation boundary below.

## Unpredictable hangs — Agreed limitation

Find and fix concrete preventable hangs in existing code: incorrect lock
ordering, missing wakeups, loops without progress, and waits with an applicable
safe termination mechanism. This does not prove the absence of overlooked
bugs, deadlocks, or stalled OS operations.

An unpredictable hang may block the sequential executor during Serve and may
also prevent draining and orderly shutdown. No operation-completion deadline
or bounded shutdown is guaranteed. Slowness is not evidence of operation failure.
Do not add watchdogs, progress tracking, automatic process termination, or new
timeout/cancellation policies solely to hide this limitation; none is authorized
by this decision. Existing bounded IPC transfer waits remain unchanged.

Do not forcibly terminate an operation thread, finalize Catalog while execution
may still access it, fabricate a final result, or automatically replay an
unconfirmed Mutation. If the user forcibly terminates the Backend, treat that
as a crash: OS ownership is released by the OS, the durable Session Marker
remains for an active session, and subsequent startup uses the existing
Marker-based recovery path. This restores Catalog consistency, not proof of a
particular Mutation's outcome, and does not promise Draft Recovery.

Revisit additional hang-handling mechanisms only for a concrete requirement
through design review. No such mechanism is currently scheduled.


## Shared fatal-error reporting

`BackendContext` owns `FatalErrorReporter`, which outlives IPC, execution workers
and reporting callbacks. It retains fatal causes and signals a wake token; it
does not perform I/O, close sessions, cancel work, or transition lifecycle states.
`IpcServer::run()` observes that signal and exits into the existing lifecycle
error path. Report drains accepted work and collects remaining causes before
fatal Push delivery; Finish preserves existing finalization rules.

RequestCoordinator receives an injected fatal-reporting callback. Its exception
boundary covers preparation, dispatch and execution; modules do not depend on
IpcServer to report failures. Push publication wiring uses the same reporter while
containing errors after persistence, so a Push production failure cannot rewrite
the authoritative Mutation outcome. Fatal IPC infrastructure errors also use
this inbox. Ordinary Application errors remain request-specific results, and
recipient transport/ACK failures remain session-local. No new lifecycle machine
or error-code-based authoritative outcome mapping is introduced.

Implementation: [reporter](../../server/include/runtime/fatal_error_reporter.hpp),
[execution boundary](../../server/src/execution/request_coordinator.cpp),
[Backend wiring](../../server/src/runtime/backend_states.cpp). Fatal inbox
allocation/synchronization exhaustion is not guaranteed recoverable.

## Failure cause and invariant boundary

Distinguish unpredictable environmental failure, interruption of supported operations,
supported synchronization conflicts, implementation defects and misuse. Supported
operation failures require appropriate handling and Recovery. Do not impose
persistence/runtime/architectural overhead solely for arbitrary misuse; low-cost
detection/rejection is appropriate, comprehensive misuse recovery is not guaranteed.

A confirmed implementation defect violating an invariant is a fatal error governed
by the existing containment/reporting lifecycle, not a reason to design automatic
bug-repair machinery. An invariant violation alone does not identify its cause:
interruption, supported conflicts and other failure scenarios require investigation
before labeling the violation a bug. Concrete operation guarantees remain owned
by the operation and Recovery designs. Unexpected unclassified exceptions from
Access/Command handlers or Repository mutation/projection code cross the fatal
boundary with any already-known authoritative evidence. Expected invalid data,
filesystem, compatibility and synchronization outcomes use typed operational errors
instead. Fatal containment preserves known effects; it does not convert them to a
fabricated NotApplied result.

Codec adapters translate only declared validation failures (`std::invalid_argument`)
and TOML syntax errors into ordinary invalid-data results. Unexpected exceptions,
including invariant markers, escape to fatal containment with persistence evidence.
Index codecs retain their explicit bounded-allocation failure result; unrelated
logic exceptions are not treated as malformed cache data.


## Recovery capability provisioning

[D34](../architecture/decisions.md#d34--neutral-persistence-and-backend-recovery-execution)
adds a BackendContext-owned RecoverySystem after RepositoryOwnership and before
admission on POSIX. Journal acquisition errors fail Bootstrap and retain their
typed cause. After draining/closing execution, Finish releases Process resources
and explicitly finalizes Recovery before Catalog finalization and ownership release.
Outstanding Ticket handles refuse finalization: retain Marker, Storage and Backend
ownership for retry. No automatic Ticket closure or Recovery dispatch is implied.
The [instance contract](../architecture/recovery/backend.md#runtime-instance-and-provisioning)
owns roots, access validity, exception-cleanup fallback and the Windows activation
blocker; existing Windows services remain available without Journal-dependent work.

## Record Move Recovery lifecycle integration

[Move Recovery](../architecture/recovery/record-move.md#discovery-coordination-and-progress)
adds assessment after ownership/Journal acquisition and before ordinary Catalog
initialization. Unresolved work retains protection and enters restricted Serve with
bounded automatic attempts on existing workers. Ordinary grants and new Ready
handshakes are withheld until authoritative/projection conditions permit service.
This continues a durably authorized Move; it does not replay an unconfirmed runtime
Process or authorize arbitrary Mutation retry. Shutdown drains attempts and preserves
unresolved Tickets/Marker instead of certifying a clean Index over them. Existing
fatal handling, ownership, IPC representation and unpredictable-hang limits remain.
