# Backend Directory Create and Rename Recovery

This document owns the implemented Directory protocols following D35. The
[normative Catalog](catalog/README.md), its mathematical model and D31–D35 are
unchanged. Implementation choices below do not add a normative eventual-completion
contract, a Directory modification timestamp, or a new execution abstraction.

## Create: protected logical identity and metadata

The existing `simple_program(CreateDirectoryRequest)` is a Composite Command with
checked scoped execution. Its trusted typed Instruction retains readiness, Edit
Lock, allocated-identity, kind and metadata validation under the existing Entry,
Placement and WriterPermit Reservation. There are no content declarations or
Record Ownership semantics to compose for a Directory. The cohesive native
`NormalRepository::create_directory` remains useful independently of Command IR;
production execution supplies its required `WriteProtection` callback. Checked
execution refuses missing Process-owned protection/evidence and unavailable
Recovery/directory durability. Standalone native callers retain their explicit
caller-owned protection policy.

Before protection, Repository encodes the exact Directory Snapshot, checks shared
Record/Directory UUID availability and confirms that its new staging allocation
is absent. The chosen implementation activation representation is the complete
self-contained durable envelope, before any physical folder creation. It retains
identity, kind, exact metadata bytes, intended Revision and artifact allocation.
Ancestor bootstrap is therefore retryable from information outside Normal storage.
A failed or uncertain envelope publication remains conservatively discoverable;
no authoritative publication follows failed protection. The existing business
namespace ownership and exclusion of uncoordinated writers are necessary evidence,
not an assumption that an empty folder grants authorization.

The normal ordering is:

```text
trusted validation and shared UUID check
protect exact metadata envelope; associate Directory Create Ticket; runtime claim
confirm Normal/module ancestors
establish Ticket-owned staging folder under Normal root
publish and synchronize its metadata; synchronize staging folder
move complete staging folder to absent <module>/<uuid>; synchronize both parents
matching CatalogCoordinator directory_creation_callback
retire redundant envelope durably; explicitly close Ticket
release runtime claim and native handle (no implicit durable closure)
```

Logical Directory publication is the complete-folder rename, not metadata
publication inside staging. Staging-only failures report NotApplied, even when the
staged file is durable. A final folder publication with unconfirmed synchronization
reports Unknown/Published. Confirmed publication followed by projection or closure
failure retains Applied. Original ordinary/fatal causes, cumulative Process effects
and separate Journal evidence remain intact.

## Representation and shared capabilities

The Backend `record_write_recovery` Codec now supports a strictly validated
`directory = true` context for Create. Its stable key is
`folio.normal.directory-create.v1`. Existing Record context bytes and keys are
unchanged. `WriteInformation::directory` selects Directory Create and disallows a
base Revision or owner; Document/Todo type selects the module. The locator must be
exactly `<module>/<uuid>/.folio-dir.toml`. Exact metadata is fingerprinted in the
`directory` Revision domain. There are no invented timestamps, counters or
historical receipts.

`EntryWriteResponsibility`, `ContinueEntryWrite`,
`reconcile_entry_write_payloads`, `read_entry_write_payload`,
`retire_entry_write_payload` and `read_intended_entry` replace the former
Record-only internal names because the envelope and association protocol now has
actual Entry reuse. Record-specific native continuation remains
`continue_record_write`; Directory uses `continue_directory_create`. Neither
Journal nor shared Persistence interprets Directory business information.

The existing dataset-isolated `<dataset-key>.payloads/<artifact>.payload` envelope
retains exact bytes independently of Journal limits, including large valid display
names. Context remains below 64 KiB. Existing envelope integrity/version rules,
8192-object discovery bound, Journal limits and memory-proportional processing
remain. Directory staging is `<normal-root>/.directory-create-<artifact>` on the
same filesystem as its destination for complete-folder rename. A separately mounted
module can cause a cross-device rename refusal; protected context is retained and
service remains restricted rather than falling back to an unprotected multi-step
copy. Such split-mount layouts have not been verified. It is outside formal modules and is never a
logical Directory or scanned as authoritative membership. Existing root diagnostics
remain unchanged; no scan silently accepts invalid UUID folders. Staging is
consumed on successful publication, with no persistent marker added to Directory
metadata or member folders.

## Continuation, conflict and artifact handling

Discovery uses the existing independent envelope reconciliation, including complete
unpublished envelope stages and missing Journal association. Automatic dispatch,
exclusive runtime claims, the Backend-originated Recovery Composite, bounded
rotating attempts and existing lifecycle polling are reused. No business caller
invokes dispatch, and no Directory scheduler or handler registry is added.

`ContinueEntryWrite` checks the claimed Ticket's exact Open context before reading
and reconfirming its protected bytes. Directory continuation then:

- Validates kind, identity, canonical path, compatibility, intended exact-byte
  Revision and existing metadata rules; checks other formal identities/modules. Existing display-name
  semantics remain; no new global name-uniqueness rule is introduced.
- Refuses bare canonical UUID folders, symlinks, conflicting metadata or duplicate
  identities. Matching metadata is not a historical receipt; required file,
  folder and ancestor durability is independently confirmed now.
- Uses only the staging allocation recorded by the protected context, which was
  absent at authorization. An interrupted empty owned stage can be continued.
  Its only permitted children are exact metadata and the exact owned atomic stage.
  Foreign objects, unrelated stages, unsupported/corrupt metadata and simultaneous
  canonical/staging folders are retained and block continuation.
- Discards only the explicitly owned metadata stage after reconfirming independent
  envelope protection, durably synchronizes that removal, and retries no-overwrite
  metadata publication. No general authoritative Entry artifact resolver is added.
- Publishes the complete Directory to an absent UUID path and confirms both parent
  namespaces. Repeated interruption never requires another identity.

After native completion, the Recovery Composite performs full Catalog Refresh and
required-success Ticket closure. Envelope retirement precedes closure, preventing
completed work from being resurrected after Ticket reclamation. If interrupted
after retirement, exact intended authoritative metadata is revalidated and synced
instead. Conflicting subsequent modifications are retained; equality is never
reported as proof of an earlier outcome, nor is conflict an automatic discharge.

Discovery/continuation precede ordinary Catalog initialization. Incomplete staging
requires no valid Catalog. Unexplained canonical partial objects remain blocking
rather than being ignored to make reconstruction succeed. An unresolved Directory
Ticket or corrupt envelope keeps the existing conservative service restriction;
independent Move/Save/Create work still receives bounded attempts. Completing one
responsibility cannot release another. Eligible service returns only after relevant
authoritative/projection work and discovery are resolved. Finalization preserves
unresolved durable work.

## Rename: existing replacement semantics

Rename continues changing only the logical display name at the fixed UUID path;
membership is untouched. Its trusted Instruction repeats required exact Revision,
Edit Lock authorization, Catalog consistency/locator and compatibility checks under
its final Reservation. Repository loads writable metadata, validates identity/kind,
encodes the intended Snapshot and uses existing atomic replacement with matching
Catalog update callbacks.

The selected normative Directory obligations do not establish a separate durable
Rename completion responsibility. Weak replacement safety already protects admissible
old/new metadata during supported interruption. Therefore Rename adds no envelope,
Ticket, replay, or automatic retry of a stale base. A successful replacement confirms
metadata/file and parent synchronization. Uncertain publication retains Unknown;
a later reconstruction observes valid current metadata without inventing a historical
result. Pending generic replacement stages remain conservative write refusals. A
partial/unowned stage is not adopted or deleted merely because it decodes or resembles
the intended name. A new normative Rename completion requirement would require a
separate reviewed contract; Record Save activation is not imported wholesale.

## RC mapping and qualified limits

Create implements the preservation and logical-completion criteria of
`obligation.mutation.directory.create.context-preservation` and
`obligation.mutation.directory.create.completion-integrity` at the explicit
implementation activation above. It preserves established shared UUID uniqueness,
identity/type/placement, authorization, Revision and Catalog contracts.
Rename preserves `obligation.mutation.semantics.directory-rename`, mandatory
Revision and applicable weak replacement safety. This is an implementation mapping,
not a change to Catalog approval/status or a blanket proof of every admissible history.
The Catalog's more general Directory activation/liveness review remains distinct
from this concrete implementation boundary.

Assumptions include conforming filesystem semantics, exclusive Backend/Recovery
namespace ownership, applicable storage/no-external-irreversible-loss conditions
and exclusion of uncoordinated changes during a native operation. Arbitrary
corruption, hostile namespace writers, destruction of all protected representations,
and ambiguous pre-activation envelope fragments remain unresolved rather than repaired.
Pre-protection invalid or conflicting objects are never silently deleted, adopted
or converted. Older provisional bare UUID folders without protected context still
require explicit resolution. No destructive conversion or compatibility migration is
performed.

macOS verification does not establish Linux/Windows runtime support or hardware
power-loss safety. Required directory durability remains unsupported on Windows;
protected production Create refuses there. Rename retains its existing platform
replacement limits without claiming new durability. Frontend submission/draft and
confirmation obligations remain cross-role work, not implemented here.

## Verification and remaining work

Focused tests in `record_write_recovery_test.cpp` cover protected Create, identity
retention, independent discovery, owned/foreign stages, canonical folder refusal,
repeated continuation, publication uncertainty, closure/projection failures, automatic
Bootstrap, mixed Record work and Rename Revision/replacement behavior. Child-process
exit tests are distinct from deterministic injected I/O/fatal failures and from
unverified hardware durability. The serialized resource suite verifies metadata
larger than Journal's whole-Ticket budget uses independent protection.

Actual validation results and changed-file inventory are recorded in
[development status](../../development/status.md#backend-directory-recovery).
Remaining Backend work is Recovery consolidation, outstanding maintenance
responsibilities, explicit resolution of ambiguous protected work and platform/RC
verification. Directory lifecycle operations, Frontend, Vault and new maintenance
scheduling are not part of this delivery. NormalRepository retains authoritative
layout, codecs/adapters, invariants, publication/continuation and callback ownership;
D35's retained Catalog/EditLocks and eliminated general Orchestrator boundaries hold.
