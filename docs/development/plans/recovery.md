# Recovery architecture

**Status: Decided/Planned.** Single-file atomic writing, mutation failure classification, and internal Session Marker lifecycle are Implemented; durable Journals, Trash, Recovery Service, and Frontend draft recovery remain planned. See [Storage](../../contracts/storage.md) for current durability and partial-failure behavior.

## Command Process boundary

The [Command System](../../architecture/command-system.md) does not create a durable
execution engine by itself. Business completion and multiple authoritative effects
are separate; preserve Unknown and evidence through handled failures and missing
confirmation. Reservations/coordinated Catalog publication do not provide crash
atomicity. DF supplies execution/result foundations; NR-Core/DO/VR define durable
preparation/reconciliation for concrete operations, including future composite Save.
No receipt, deduplication, automatic replay or rollback is inferred.

## Work Package scheduling

The [roadmap](../roadmap.md) distributes this design across NR-Core (authoritative
safety), NR-Lifecycle (Delete/Trash/Restore), NR-Draft (editing recovery alongside
NA), DO (expanded ownership compounds) and VR (Vault-aware extensions).
A generalized engine for every future operation is not an early-use prerequisite;
every exposed operation still needs guarantees matching its actual failure modes.
Design the needed increments at their gates; no exactly-once, safe automatic replay
or crash-atomic compound guarantee follows from sequential Mutation execution.

## Separate mechanisms

| Mechanism | Purpose | Planned delivery |
| --- | --- | --- |
| OS lock | One active authoritative owner; OS releases ownership after process death | Implemented with Backend lifecycle integration |
| Durable Session Marker | Previous session may have left stale Index | Implemented internally in Phase 3.4.3 |
| Recovery Journal | Durable intent/progress for compound operations | Normal Recovery foundation; extended for Vault |
| Frontend draft / pending request | Preserve user edits and uncertain acknowledged outcomes | NR-Draft co-designed with NA; Vault extension in VR |

None replaces Catalog synchronization or another mechanism. Marker/Journal/drafts belong in durable state, never independently clearable Cache. A lock file's existence alone proves neither a live owner nor a previous clean exit.

## Existing session-safety foundation

OS ownership and the durable Session Marker are implemented with Backend lifecycle
integration. They are distinct: locks provide live exclusivity, while a previous
Marker causes Catalog reconstruction. Neither provides per-mutation receipts or
repairs compound authoritative conflicts. The authoritative details are
[Storage session safety](../../contracts/storage.md#session-lifecycle--implemented-internal-support),
[platform durability limits](../../contracts/storage.md#durability-scope), and
[Backend sequencing](../../contracts/backend-lifecycle.md#backend-lifecycle-call-flow--implemented).
Future Recovery must preserve these contracts rather than redefine Marker cleanup.

## Normal Trash and compound recovery — Decided/Planned

NR-Lifecycle provides Trash/Restore with the NR-Core guarantees its operations
require before those workflows are exposed. NA Editor design/implementation and
NR-Draft recovery can proceed together; completion of all generalized Recovery is
not a prerequisite. Plan required compounds before execution, durably prepare their
intent/progress, and establish candidate/reconciliation contracts at the operation's
design gate. Single-file atomic writes do not automatically require a transaction Journal. Moves and Directory operations already expose partial completion; do not silently roll back or repair them.

Nonempty Directory deletion/restore semantics, Journal format, idempotency, interruption points, and user-resolution rules remain Open/Deferred. Recovery data must survive Cache cleanup. No current code implements Trash or permanent deletion.

## Frontend drafts and pending operations

Preserve three distinct states: unsubmitted local edits; submitted requests without acknowledged outcome; acknowledged authoritative persistence. Backend may publish and then disconnect before acknowledgment. Absence of acknowledgment is not failure.

Reconciliation should be largely automatic and safe: no blind mutation retries, duplicate creation, or silent overwrite. Prevent conflicts using Revision/dependency validation and execution Reservations, with exclusive editing as a separate default policy. DF implements exact-content Revision checks on affected existing writes and retains one temporary write worker. Preserve disconnected editing work while suspending unsupported Backend-dependent actions; reacquire applicable permissions and consult authoritative state after reconnect. Avoid user prompts for conflicts caused solely by internal failures where safe resolution is possible.

MutationId and confirmed-versus-unconfirmed result semantics are implemented; see the [Mutation contract](../../contracts/mutations.md#results-and-evidence). Separate Request IDs and the persistent Draft reconciliation algorithm remain open. DF implements exact-content Revision representation and stale-write rejection; advanced conflict presentation and dependency rules remain NA/NR-Draft work. Restoring a Draft to a buffer does not apply it to authoritative data; unpersisted content is not automatically conflict-free. Current-state equivalence does not prove that a particular Mutation executed. Durable drafts must remain writable while Backend is unavailable and live in the Recovery area, not Cache.

## Vault extension and security

Vault-related drafts must be encrypted before durable persistence. A Frontend may hold displayed/edited plaintext but must not possess Vault decryption keys. It must be able to encrypt recovery drafts without decryption capabilities. Mechanism, key distribution, and recovery decryption protocol are deliberately deferred; do not pick a cryptosystem here.

Vault-aware Recovery extends the Normal Journal architecture. Cross-storage operations follow: prepare Normal side → prepare Vault side → both durable → begin coordinated mutation. Do not put sensitive Vault plaintext in an unencrypted Journal. Vault lock state, encrypted candidates, and two-sided failure handling require later design with [Vault](vault.md).

## Entry Migration boundary

[ENTRY-MIG-01/02](../../contracts/storage.md#compatibility-follow-up-work) track
required historical and Vault-aware Migration. Persistent conversion will need
explicit data-preservation and failure-recovery rules; those rules are not yet
designed. Migration is distinct from rebuilding Catalog/Index, replaying an
unconfirmed Mutation, or restoring a Frontend Draft. Compatible reading may avoid
conversion, but does not establish safe editing or remove the Migration obligation
for incompatible historical data.

## Domain lifecycle and compound operations

[Lifecycle](../../domain/lifecycle.md) owns business vocabulary: Cancel is not
deletion or Trash; Delete is associated with temporary Trash retention and original
ownership-representation removal. Archive is separate and undesigned. This plan's
Trash/Restore work must respect those meanings rather than rename Delete to Cancel.

Owner/descendant deletion, Extract Subtree, ownership-representation updates,
relevant title/state propagation and low-priority URI path maintenance may reuse
future compound planning/recovery foundations. Current atomic I/O, Mutation Evidence,
scheduling, Session Markers and Catalog reconciliation do not implement those
compound guarantees. RequestCoordinator's sequential Mutation worker and single-Entry
reservation do not establish a multi-Record transaction or durable Batch engine.
Action History remains meaningful contextual facts, distinct from recovery intent.

Retention/Restore, partial application, traversal/reservation/publication boundaries,
recovery candidates and coordinated Normal/Vault work require later design.
Preserve two-sided durable preparation and encrypted recovery constraints. The
[domain register](domain-decisions.md#lifecycle-and-compound-consistency) owns the
remaining business decisions; no cascade/extraction implementation is authorized.
