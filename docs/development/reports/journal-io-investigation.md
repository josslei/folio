# Journal foundation — existing I/O investigation

**Status:** source-grounded investigation for the next Recovery integration review,
updated 2026-12-03 after D34 (D32 separation and D33 storage retained). Retained while the ownership questions below remain active; approved
foundation choices belong to [Journal implementation](../../architecture/recovery/journal-implementation.md).
D32 established the capability/protocol separation, with D34 neutral ownership described in
[shared persistence](../../architecture/recovery/persistence.md); Entry resolution remains open. This report does not
change the RC Catalog or authorize subsequent integration.

## Existing sources and facts

| Source | Observed responsibility and behavior |
| --- | --- |
| [`filesystem.hpp`](../../../lib/include/folio/io/filesystem.hpp), [`filesystem.cpp`](../../../lib/src/io/filesystem.cpp) | Byte-oriented bounded reads stay here. `io/handle.hpp/.cpp` owns platform handles and namespace/sync/lock capabilities; shared Persistence now owns atomic/lifecycle protocols and FileError. I/O has no Recovery dependency. |
| `lib/src/persistence/persistence.cpp`: `internal::write_file_atomic` | POSIX cooperating directory `flock`, exclusive random staging file, file sync, staging-directory sync, hard-link creation or rename replacement, publication sync, temporary cleanup. Windows uses named directory mutex, exclusive staging, FlushFileBuffers and MoveFileExW; no equivalent portable parent-directory durability claim. |
| `lib/src/persistence/persistence.cpp`: `check_pending_temporary` | Recognizes a reserved destination temporary prefix; returns `RecoveryRequired` before attempting another write. It does not decode payloads, choose a winner, replay business operations or establish legitimate discard. Detection is already recovery-related conservative state handling in shared Persistence. |
| `lib/src/persistence/persistence.cpp`: `TemporaryFile` | Runtime cleanup attempts removal of this invocation's owned staging file; a crash or failed cleanup can leave bytes in the target's parent directory. No persistent registry, Journal dependency or general orphan scanner exists. |
| `lib/src/persistence/persistence.cpp`: `create_directories_durable`, `create_empty_file_durable`, `sync_regular_file`, `remove_file_durable` | POSIX no-follow lifecycle path checks, ancestor-link synchronization and safely retryable removal. Empty-file publication is retained after sync failure. Windows lifecycle APIs preserve their documented weaker metadata guarantees. |
| [`filesystem_test_hooks.hpp`](../../../lib/src/persistence/internal/filesystem_test_hooks.hpp), [`atomic_write.hpp`](../../../lib/src/persistence/internal/atomic_write.hpp) | Existing deterministic lifecycle thread-local sync override and direct atomic-write callback seam. Foundation adds a thread-local atomic sync override so production Journal calls can exercise the same boundaries; null defaults preserve production behavior. |
| [`normal_repository.cpp`](../../../server/src/storage/normal_repository.cpp): `scan`, `reserved_temp`, `visit_files` | Reserved regular temporary artifacts are intentionally omitted from authoritative discovery; symlinks at reserved paths are errors. Discovery does not repair or remove those artifacts. This is not a completed Recovery implementation. |
| `normal_repository.cpp`: Move persistence | Destination is protected before source removal; interruption can leave both versions. Per-step evidence survives failures. Single-file atomic replacement does not make compound Move atomic or recover it. |
| [`normal_repository.hpp`](../../../server/include/storage/normal_repository.hpp), [`common.hpp`](../../../server/include/storage/common.hpp) | Storage owns authoritative Entry semantics, locators, persistence stage and Repository evidence; Recovery FileError and StorageError remain distinct alternatives. Editing is load/codec/atomic replacement, not a separate general transactional editing API in I/O. |
| [`record_processes.cpp`](../../../server/src/operations/record_processes.cpp): `run_mutation`, `record_mutation_result` | Business mutation status/evidence is retained independently of ordinary Result propagation. `InvariantError` evidence is translated into the retained effect before rethrowing. Journal publication must not be fed into these business effects. |
| [`repository_ownership.cpp`](../../../server/src/runtime/repository_ownership.cpp) | Backend root/State ownership uses OS locks retained through finalization. It owns listener/session lifetime; it is unsuitable as a standalone Journal acquisition dependency. The Journal uses the same POSIX advisory-lock technique on its own dedicated root, without refactoring this owner. |
| [`index_codec.cpp`](../../../server/src/storage/index_codec.cpp), [`codec.cpp`](../../../server/src/storage/codec.cpp), shared IPC Codecs | Pure in-memory codecs with subsystem-owned representations and typed errors; physical placement follows actual owner/dependency scope. Journal serialization belongs to the new Backend `codec/` group, not Entry persistence or shared IPC. |

## D32 consumer and dependency inventory

| Consumer | Actual protocol use after migration |
| --- | --- |
| `lib/src/config/configuration.cpp`: `load_configuration` | Durable configuration parents and atomic missing-template creation; ordinary bounded reads remain I/O. Shared with both runtime roles. |
| `lib/src/logging/logging.cpp`: initialization helpers | Durable directory and exclusive presence creation; no Journal dependency or change to diagnostic lifecycle/privacy. |
| `server/src/storage/catalog_maintenance.cpp` | Index atomic create/replace and sync; Session Marker durable creation, re-sync and removal. Catalog validity and legitimate cleanup remain lifecycle-owned. |
| `server/src/storage/normal_repository.cpp` | Atomic Entry persistence and original per-step effects; reads, confinement, scanning and compound Move ownership remain unchanged. |
| `server/src/runtime/repository_ownership.cpp` | Shared durable directory establishment; Backend-specific lock safety/owner/link checks remain local. |
| `server/src/recovery/journal.cpp`: `acquire`, history/extension/maintenance | Persistence-owned atomic establishment under the retained root lock, synchronization and whole-file removal; I/O bounded reads, append/truncate and root `FileHandle` lock. D33 changes physical Journal storage, preserving public lifecycle semantics. |

[`io/handle.cpp`](../../../lib/src/io/handle.cpp) now implements native file/directory
access, byte writes, sync, namespace operations and cooperating directory locks.
[`recovery/persistence.cpp`](../../../lib/src/persistence/persistence.cpp) composes these
capabilities for the existing protocols and owns their test hooks and evidence.
Shared-only primitive and protocol test targets prove neither layer needs Backend
linkage. No Frontend-private dependency is added; Frontend Config/Logging reuse is
through the existing shared target. Existing IPC, business mutation and lifetime
interfaces retain their meanings.

## Persistence evidence and retained information

Shared Recovery protocols retain staging bytes in reserved files, publication in the actual namespace,
and failure facts in `FileError`. It does not persist a universal outcome receipt.
`replacement_completed` means publication/removal happened; it does not mean
required durability. `durability_confirmed` can remain true when only later
creation cleanup failed. Failed publication synchronization never rolls back the
published target. A caller must not infer absence from an error code.

Repository adds operation-specific stage/evidence and Catalog consistency callbacks;
Catalog/Index and Session Marker are separate lifecycle/projection mechanisms.
They do not preserve an arbitrary authorized operation's continuation context.
A missing runtime observation after a crash is not a historical outcome query.
Journal history adds persistent opaque work context and durable lifecycle, rather
than replacing these layers. Diagnostics are neither staging recovery data nor
Journal receipts. No payload logging has been added.

## Dependencies and reuse

Before the foundation: shared I/O has no dependency on Config, Storage, Application,
Core domain semantics or Recovery. Config and Storage consume I/O; operations use
Storage/Orchestrators under Execution/lifecycle constraints.

After D34 (D32 I/O separation preserved): Backend `recovery/journal` consumes shared Persistence, shared I/O and pure
Backend `codec/journal`; Codec consumes Core UUID/initialization utility and the
already pinned libsodium. There is no Command IR, Repository, Catalog, BackendContext,
IPC or business-handler dependency. All remain in the existing role targets.
Shared Persistence consumes I/O with no reverse dependency. Making basic persistence require Journal
would form a persistence recursion (Journal needs basic persistence) and, for shared protocols,
a forbidden dependency back into Backend-private code.

Reused unchanged mechanisms: bounded byte reads, atomic no-overwrite Ticket establishment,
ancestor durability, file synchronization, durable temporary-file removal, and
original FileError/ReadError evidence. No replacement persistence algorithm, journaled
filesystem abstraction or new serialization framework was introduced.

Foundation additions, now composed in shared Persistence over I/O capabilities:

- `sync_directory`: explicit POSIX directory durability barrier, with existing
  safe path validation and lifecycle sync injection.
- `move_directory_durable`: under caller-exclusive namespace access, require an
  absent destination, rename, then sync destination/source parents. Publication
  survives errors; no rollback or business recovery is inferred. The absent-target
  check is not a hostile-writer-safe compare-and-swap primitive.
- `remove_empty_directory_durable`: empty removal plus parent sync, retryable after
  a prior removal whose sync failed.
- `set_atomic_sync_for_testing`: private thread-local test seam, restored by tests.

The directory additions explicitly fail on Windows where required metadata
durability is unavailable. Existing APIs retain their prior Windows semantics.
D32 migrates consumers and composes these protocols over I/O handles, preserving
Repository algorithms and temporary policy. Raw synchronization remains I/O;
path-based safe barriers and durability conclusions live in shared Persistence.

## Complementary layers and open ownership questions

| Question or option | Consequence and recommendation |
| --- | --- |
| Keep staging/publication/cleanup and local pending-file refusal in I/O? | D32 separated protocols from I/O; D34 assigns neutral Persistence ownership. Basic Persistence does not depend on Journal; moving ownership therefore introduces neither duplication nor recursive persistence. |
| Expose a bounded generic temporary-artifact inventory/evidence capability? | Potential future reuse if Entry Recovery demonstrates need. It could describe filesystem facts while business/Recovery decides semantic resolution. Do not expose deletion-as-resolution or add it speculatively now. |
| Coordinate authoritative Entry orphan resolution through Recovery? | Potential future orchestration responsibility. Must combine actual Entry codecs, retained authoritative effects, authorization and operation context; the filename alone is insufficient. Current omission by Repository scans must be considered before readiness integration. No automatic repair has been added. |
| Reuse Journal's staging reconciliation for all Entry writes? | Not approved. Journal can remove a recognized Open staging hard link only after validating and synchronizing the published Ticket. Direct-append short-tail handling relies on its own stable-prefix contract. Mutable authoritative replacement has different version/discharge semantics. Applying identical heuristics could lose independent information. |
| Introduce Journal calls into low-level I/O? | Not recommended. Creates dependency recursion and role-boundary problems. Any future higher-level coordination should compose I/O and Recovery, keeping an independent bootstrap persistence path. |
| Unify RepositoryOwnership and Journal root leases? | No demonstrated need for a broad refactor. D34 provisions State/dataset-isolated roots and preserves distinct leases, draining and explicit handle-guarded finalization. Broader service-safety orchestration remains open. |
| Windows durability or stronger macOS guarantees? | Requires a separately reviewed platform protocol. Current Journal fails closed on Windows and reuses POSIX fsync; no stronger device-cache flush or universal power-loss claim. Linux/native filesystem verification remains required. |
| Incomplete initial directories or unpublished staged Events? | Retained and reported, blocking unsafe modification. Authorized reconciliation/repair remains future work; ordinary business callers are not asked to manage filenames, sequence numbers or temporary files. |

The next integration discussion should settle active-work ownership, startup/readiness
ordering (including Catalog dependencies), admissible recovery of Entry artifacts,
and workflow-specific evidence sufficiency. Process/fatal Journal evidence retention
is implemented by D34. These are not contradictions
with D31 and do not require another RC responsibility review. The capability/protocol separation is implemented; the remaining semantic
resolution and integration recommendations are deferred.
