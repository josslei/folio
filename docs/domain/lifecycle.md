# Business lifecycle and retention

This document owns the distinction between Cancel, Delete, Trash and Archive.
[Ownership](ownership.md) owns Composition and extraction. Persistence, failure
outcomes and execution remain owned by the existing
[Storage](../contracts/storage.md), [Mutation](../contracts/mutations.md) and
[Recovery](../development/plans/recovery.md) material. Coverage and remaining
retention/representation decisions live in the [integration plan](../development/plans/domain-integration.md)
and [decision register](../development/plans/domain-decisions.md#lifecycle-and-compound-consistency).

## Cancel

Cancel is a business operation, not deletion and not associated with Trash.
It preserves meaningful historical information in the relevant Owner/context.
Removal from active business scope differs from removal of authoritative stored
data. Cancellation does not imply physical removal of the Record file. Exact
post-cancellation persistence/addressability is a separate lifecycle decision.
Event cancellation uses these semantics; supported operations and transitions
remain Type-specific.

## Delete and Trash

Delete is the removal operation associated with Trash. It removes the original
ownership representation under the target semantics. Trash temporarily retains
deleted data and can be cleared automatically or manually. Detailed retention,
cleanup, Restore and reference behavior require their own rules.

The vocabulary is Cancel and Delete; do not reintroduce Erase as a third
user-facing operation. Delete cannot simply be renamed Cancel, and Catalog removal
or reconstruction from a Snapshot is not user deletion or restoration.

## Ownership removal and extraction

Strong Ownership means Owner removal must account for descendants. Extract Subtree
can preserve selected subtrees by transferring them to Root without changing
identity, internal relationships, physical placement or applicable Privacy.
Exact cascade, retention and previous-Owner representation effects remain in the
shared decision register. Content representation edits also require the
[Semantic Editing](content.md#semantic-editing) policy; ordinary text removal must
not silently establish automatic cascade deletion.

## Archive

Archive is a separate future lifecycle concept. Archive and Trash can both retain
data outside its original active scope; Trash differs through temporary retention
and eventual cleanup. This observation does not select a shared implementation
module, Archive behavior, descendant effects or visibility policy.

## Compound consistency boundary

Coordinated Owner/child updates, propagation, cascade deletion and extraction
require compound consistency and recovery design. Existing shared Persistence single-file persistence,
Mutation Evidence, sequential execution, Session Markers and Catalog reconciliation
are distinct foundations. They do not establish durable Journals, multi-Record
transactions, persistent receipts or crash-atomic compound operations.

Reuse the existing Access/Mutation, Repository/Coordinator, IPC and lifecycle
boundaries. Two-sided durable preparation before dependent authoritative changes
for coordinated Normal/Vault operations is retained provisionally, pending review
under the [Reliability Contract Model](../architecture/recovery/reliability-contracts.md).
Its necessity, applicability and precise semantics remain open; it is not a
finalized RC. Do not expose private plaintext in recovery state. Journal mechanisms
remain proposals under the [Recovery System](../architecture/recovery/README.md); they
are not user-facing Action History, and rebuilding an Index cannot repair arbitrary
authoritative partial mutations.
