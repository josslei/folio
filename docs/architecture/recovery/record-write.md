# Record Save and Create Recovery — implemented integration

This document owns the Backend implementation for full Record replacement Save
and Record Create (Log, Document and TODO). D31–D34 and the unchanged
[Reliability Contract Catalog](catalog/README.md) remain authoritative. Directory
Create uses the [Directory protocol](directory.md), sharing the exact-byte envelope
without inheriting Record semantics. TODO status-only changes, Frontend drafts
and submission retention are outside this Record implementation. [Move](record-move.md) retains its distinct protocol.

## Normal execution and activation

The existing `save_program` and `create_program` Composite Commands in
[`record_processes.cpp`](../../../server/src/operations/record_processes.cpp)
retain declaration parsing, protected target inspection, Ownership validation,
strict Save Revision validation and scoped `PersistMutation` execution. Trusted
Instruction contracts repeat mandatory validation under the final Reservation.
The existing Entry, Placement, Directory, Ownership and WriterPermit requirements
continue covering the write. Editor Save still requires its actual Session/Edit
Lock; continuation uses previously established authorization, not a fabricated
Frontend Session or a newly acquired editing base.

`PersistMutation` remains a cohesive guarded Record persistence capability.
`typed mutation Instructions` builds the actual Snapshot after its native checks;
Repository validates encoding, immutable context, safe layout and creation
uniqueness before invoking a per-call `WriteProtection` callback. The callback
protects the exact encoded bytes, eliminating a second independently prepared
business representation. Standalone native Repository callers retain their
explicit caller-owned protection policy. Production checked execution always
provides the guard and refuses required protection on unsupported platforms.

The guarded native write orders:

```text
validate current authorization, Revision and candidate
confirm Directory/ancestor and applicable owner durability
atomically establish self-contained protected envelope (preserve staging on failure)
open associated Journal Ticket; claim it for this runtime invocation
publish intended bytes by owned atomic create or replacement
confirm required authoritative durability
perform matching Catalog callback
durably retire redundant envelope; authoritative intended bytes now protect content
explicitly close Ticket
release runtime claim/handle
```

The envelope is the activation representation: complete authorized content,
identity and context can become durable before Journal association succeeds.
Discovery therefore recognizes envelopes independently and establishes a missing
association. A failed Journal Open does not erase an already activated responsibility
or permit authoritative publication. No complete intended information is abandoned
merely because normal execution returned an ordinary failure.

Save and Create are distinct. Save protects the actual replacement and its strict
exact-byte base before destructive replacement; the existing atomic rename alone
does not retain intended content/context after every failed attempt. Create
protects the already allocated identity before publication and always continues
that identity. Neither operation treats caller confirmation as authoritative
completion. There is no request deduplication or historical receipt guarantee.

## Persistent representation and Codec

[`record_write_recovery`](../../../server/include/codec/record_write_recovery.hpp)
is a Backend Codec alongside the Journal and Move Codecs. Stable keys are
`folio.normal.record-save.v1` and `folio.normal.record-create.v1`.

Strict bounded TOML context contains version, Record UUID/type, safe relative
locator, optional Save base Revision, intended exact-byte Revision, original owner
and artifact UUID. No base denotes Create. Dispatch and context must agree.
Unknown fields, unsupported versions, malformed hashes and unsafe paths fail.
The context is below 64 KiB and fits Journal's existing Event bound.

Each payload is a self-contained envelope in a sibling of the dataset-isolated
Journal directory: `<dataset-key>.payloads/<artifact-uuid>.payload`. It contains a
versioned magic header, canonical decimal context length, BLAKE2b fingerprint,
context and exact serialized Record bytes. The fingerprint covers the framing
prefix and complete context/payload; the context additionally binds the intended
Record Revision. Business payload interpretation remains outside Journal. Authorization derives
from trusted creation under the final Reservation and exclusive namespace ownership;
a valid checksum or plausible filename alone is not authorization. This integrity
encoding is not an authentication mechanism against a hostile State-directory writer.

The original Record body is not copied: only intended bytes are retained. This
extra copy is necessary while replacement can consume its stage and while an
outstanding responsibility may conflict with a subsequent external state. Ordinary
authoritative staging cannot independently provide this full retention contract.
After confirmed authoritative completion, its intended bytes independently protect
content. The redundant envelope is durably retired before Ticket closure, preventing
rediscovery after closed-Ticket reclamation. Both versions are not retained
indefinitely as a new normative requirement.

Payloads are independent of Journal Event size. Existing Entry readers impose no
finite byte limit; this implementation preserves that compatibility boundary.
Discovery processes one envelope at a time rather than loading every payload.
The namespace is bounded to 8192 filesystem objects; exhaustion refuses further
protection. Journal bounds remain unchanged. Large objects still require memory
proportional to their encoded size, with temporary encoding/hash copies.

## Continuation and artifact resolution

`RecoverySystem::discover_ticket` reconciles Journal Open establishment, then calls
business-owned `reconcile_entry_write_payloads`. Under exclusive Recovery execution
and the payload-directory lock, this bounded scan matches context against Open and
Closed Tickets. Complete valid unpublished envelope stages can be synchronized and
published without replacement. Exact redundant aliases are removed only after
canonical protection is confirmed. A durable envelope lacking a Ticket gets the
same context associated with a new runtime Ticket; it never allocates another
Record identity. Closed associations authorize envelope disposal.

Corrupt/unsupported envelopes, unknown objects, conflicting contexts, multiple
Tickets claiming an allocation and ambiguous incomplete envelope stages remain
protected and blocking. In particular, this implementation does not infer that a
partial envelope is disposable merely from a temporary filename. An interrupted
pre-activation partial envelope can require investigation; no completion guarantee
is claimed for such insufficient information. Complete-envelope staging and
Entry staging are different protocols.

The existing `recovery_program` Composite dispatches the claimed History by stable
key. Save/Create execute `ContinueEntryWrite`, full authoritative `RefreshRequest`,
then required-success `CloseJournalTicket`. Continuation retires the redundant
envelope after confirmed authoritative completion and before closure. If interrupted
after retirement, exact intended authoritative bytes can be read and synchronized
instead; the full native validation still runs before dependent operations. The native
`NormalRepository::continue_record_write`:

- Validates the envelope's exact bytes, Record identity/type, compatibility,
  immutable context and placement. Save requires the protected base or intended
  Revision; missing Save data is not recreated. Create accepts only its original
  identity at its authorized placement, with no conflicting representation.
- Builds validated current and prospective authoritative Ownership graphs. Original
  owner, target existence/types and relevant Directory metadata must remain valid.
  Conflicts or missing prerequisites retain responsibility instead of authorizing
  overwrite, deletion, rebasing or automatic discharge.
- Confirms prerequisite durability and independently protected intended bytes.
  The persisted artifact UUID owns the exact authoritative create/replace stage.
  Only that stage may be discarded before retry; unrelated pending stages still
  block publication. No general Entry artifact resolver is introduced.
- If intended bytes are already visible, confirms file and namespace durability
  now. Equality is not reported as proof of an earlier historical outcome.
  Otherwise reuses owned no-overwrite creation or atomic replacement.

The shared addition `persistence::replace_file_atomic_owned` selects an existing
protocol's staging identity; it changes neither platform adaptation nor algorithms.
`discard_owned_creation_staging` also removes the same explicitly owned temporary
name used by replacement; despite its existing name, it grants no business authority.

## Runtime, evidence and service safety

One Process-owned Journal evidence slot is allocated before a guarded persistence
instruction. Its borrowed pointer exists only during that trusted invocation;
immutable IR stores no native handle. Business authoritative effects remain in
the existing separate effect vector. Ordinary closure failure after completed
persistence/projection reports Applied with an unresolved Ticket. Fatal closure
retains Applied, Journal observations and the original exception context. Native
cleanup only releases claims/handles; it never closes durable work.

Save/Create reuse Move's exclusive Backend-originated execution barrier, rotating
selection, one outstanding attempt, existing workers and one-second polling.
Discovery precedes ordinary Catalog initialization. Inactive or uncertain work
restricts ordinary service; completing one Ticket cannot release another Open
responsibility. Per-object payload failures retain the service restriction while
independent valid Tickets/envelopes still receive bounded continuation attempts.
Reconciliation restores eligible service after authoritative and Catalog completion. Retries follow the existing Backend Serve lifetime and resume
at next startup, without an additional thread, registry or scheduler.

Normal execution and continuation durably retire redundant envelopes before closing
their association, so whole-Ticket reclamation cannot resurrect completed work.
Interruption during retirement leaves the Open Ticket, with exact intended
authoritative bytes available for revalidation; a mismatching/missing representation
never substitutes for lost protected content. Startup also conservatively reconciles
closed-envelope aliases. Journal History is never pruned. Production maintenance
scheduling and invocation remain deferred.

## RC mapping, assumptions and limits

Save implements protection and continuation paths for
`obligation.mutation.save.replacement-preparation`, `replacement-retention`,
`completion` and `completion.after-interruption`. Create addresses
`obligation.mutation.create.recovery-preparation`, `preservation`, `completion`,
`completion.after-interruption` and `identity-integrity`. Both retain the existing
weak atomic publication/replacement guarantees and enforce
`rc.recovery.authoritative-boundaries` and `rc.recovery.completion.discharge` by
preserving conflicts rather than inventing discharge permission. Successful durable
publication fulfills the authoritative completion duty; Catalog reconciliation and
explicit closure resolve the remaining protected context. Ordinary failure,
external invalidation or missing confirmation never implies discharge.

These claims are implementation mappings, not changes to the normative Catalog's
status or proof of every admissible history. They depend on its applicable storage,
external-loss, progress and resource assumptions, Backend/root ownership and
exclusion of uncoordinated filesystem mutation during each operation. Arbitrary
corruption and destruction of all surviving context are not reconstructed from an
empty namespace. Windows directory durability is unsupported and production
protected Save/Create refuse; native Linux verification and hardware power-loss
verification remain open. Frontend draft/submission/confirmation responsibilities
remain separate cross-role work.

## Remaining native ownership and review gate

Repository still owns safe layout/locators, Entry encoding and compatibility,
identity/immutable-context checks, native persistence, authoritative scans,
validated continuation and projection callbacks. Typed mutation Instructions retain
Snapshot field application, execution-time mutation validation and
cohesive guarded persistence. EditLocks separately owns editing authorization. Composite IR retains business declaration/Ownership
composition and scoped protection; Recovery composition owns continuation ordering
and full Catalog reconciliation. Shared Persistence remains independent of Backend,
Journal and Command IR; shared I/O remains platform/byte-oriented.

REC-REPOSITORY-01 is resolved by D35: retain Repository, replace general dispatch
Orchestrators with typed instruction implementations, and explicitly own EditLocks.
REC-TERM-01 and REC-MAINT-NAME-01 are resolved by [lifecycle consolidation](lifecycle-maintenance.md). Vault remains deferred.

## Verification

Verification results are recorded in [development status](../../development/status.md#record-save-and-create-recovery).
The focused suite covers normal protection, conflicts, Revision refusal, large
payloads, owned/unowned stages, independent envelope discovery, repeated injected
continuation failures, partial/fatal closure, projection failure, real child-process
termination, mixed Move/Save/Create work, startup dispatch and automatic runtime
restriction/restoration. Fault injection and child-process interruption are distinct
from hardware power-loss evidence; standalone tests do not prove blanket RC satisfaction.

## Implementation files

This delivery changes 42 files (seven added), relative to the pre-task working
tree. Earlier uncommitted work is preserved. The complete native interfaces are in
`NormalRepository`, `EntryWriteResponsibility`, `RecoverySystem` and the shared
Persistence header; Command execution remains Backend-private.

- [docs/README.md](../../../docs/README.md)
- [docs/architecture/command-system.md](../../../docs/architecture/command-system.md)
- [docs/architecture/overview.md](../../../docs/architecture/overview.md)
- [docs/architecture/recovery/README.md](../../../docs/architecture/recovery/README.md)
- [docs/architecture/recovery/backend.md](../../../docs/architecture/recovery/backend.md)
- [docs/architecture/recovery/journal-implementation.md](../../../docs/architecture/recovery/journal-implementation.md)
- [docs/architecture/recovery/persistence.md](../../../docs/architecture/recovery/persistence.md)
- [docs/architecture/recovery/record-move.md](../../../docs/architecture/recovery/record-move.md)
- [docs/architecture/recovery/record-write.md](../../../docs/architecture/recovery/record-write.md) — added
- [docs/contracts/mutations.md](../../../docs/contracts/mutations.md)
- [docs/contracts/storage.md](../../../docs/contracts/storage.md)
- [docs/development/documentation-harness-plan.md](../../../docs/development/documentation-harness-plan.md)
- [docs/development/plans/domain-integration.md](../../../docs/development/plans/domain-integration.md)
- [docs/development/plans/recovery.md](../../../docs/development/plans/recovery.md)
- [docs/development/roadmap.md](../../../docs/development/roadmap.md)
- [docs/development/status.md](../../../docs/development/status.md)
- [lib/include/folio/persistence/persistence.hpp](../../../lib/include/folio/persistence/persistence.hpp)
- [lib/src/persistence/persistence.cpp](../../../lib/src/persistence/persistence.cpp)
- [server/CMakeLists.txt](../../../server/CMakeLists.txt)
- [server/include/codec/record_write_recovery.hpp](../../../server/include/codec/record_write_recovery.hpp) — added
- [server/include/execution/command.hpp](../../../server/include/execution/command.hpp)
- [server/include/execution/command_ir.hpp](../../../server/include/execution/command_ir.hpp)
- [server/include/execution/process.hpp](../../../server/include/execution/process.hpp)
- [server/include/operations/write_instructions.hpp](../../../server/include/operations/write_instructions.hpp)
- [server/include/operations/record_processes.hpp](../../../server/include/operations/record_processes.hpp)
- [server/include/operations/record_write_recovery.hpp](../../../server/include/operations/record_write_recovery.hpp) — added
- [server/include/recovery/system.hpp](../../../server/include/recovery/system.hpp)
- [server/include/storage/normal_repository.hpp](../../../server/include/storage/normal_repository.hpp)
- [server/src/codec/record_write_recovery.cpp](../../../server/src/codec/record_write_recovery.cpp) — added
- [server/src/execution/journal_instructions.cpp](../../../server/src/execution/journal_instructions.cpp)
- [server/src/operations/write_instructions.cpp](../../../server/src/operations/write_instructions.cpp)
- [server/src/operations/record_processes.cpp](../../../server/src/operations/record_processes.cpp)
- [server/src/operations/record_write_recovery.cpp](../../../server/src/operations/record_write_recovery.cpp) — added
- [server/src/recovery/system.cpp](../../../server/src/recovery/system.cpp)
- [server/src/runtime/backend_states.cpp](../../../server/src/runtime/backend_states.cpp)
- [server/src/storage/normal_repository.cpp](../../../server/src/storage/normal_repository.cpp)
- [tests/CMakeLists.txt](../../../tests/CMakeLists.txt)
- [tests/application/journal_execution_test.cpp](../../../tests/application/journal_execution_test.cpp)
- [tests/application/move_recovery_test.cpp](../../../tests/application/move_recovery_test.cpp)
- [tests/application/record_write_recovery_test.cpp](../../../tests/application/record_write_recovery_test.cpp) — added
- [tests/persistence/persistence_test.cpp](../../../tests/persistence/persistence_test.cpp)
- [tests/resource_limits/record_write_resource_limits_test.cpp](../../../tests/resource_limits/record_write_resource_limits_test.cpp) — added
