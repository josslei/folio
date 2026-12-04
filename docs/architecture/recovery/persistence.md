# Shared persistence protocols

**Status:** implemented neutral shared Persistence under
[D34](../decisions.md#d34--neutral-persistence-and-backend-recovery-execution).
D34 supersedes only D32's assignment of generic protocols to Recovery; D32's
I/O/protocol separation remains. Persistence is a native module, with no runtime
System, interpreter, Journal or Backend dependency. The RC Catalog and D31 remain unchanged.
This document owns the shared protocols; [I/O](../../contracts/io.md) owns platform
capabilities, and [Journal implementation](journal-implementation.md) owns its
higher-level history, uncertainty and reclamation policies.

## Ownership and placement

[`lib/include/folio/persistence/persistence.hpp`](../../../lib/include/folio/persistence/persistence.hpp)
and [`lib/src/persistence/persistence.cpp`](../../../lib/src/persistence/persistence.cpp)
implement `folio::persistence` basic persistence. Actual shared consumers are Config
and Logging; Backend consumers include Repository, Catalog/Index, Session Marker,
root establishment and standalone Journal. Shared placement enables cross-role
use without depending on Backend-private implementation. It introduces no Persistence runtime or general Operation Layer.

```text
Config / Logging / Backend consumers ──→ shared Persistence ──→ I/O
Backend Journal ───────────────────────→ shared Persistence
Backend Journal ─────────────────────────────────────────────────────→ I/O
```

Basic protocols never establish a Ticket. I/O never depends on Persistence or Recovery. Journal
consumes protocols and primitives; future Journal-backed protocols may compose
both above this foundation, with no recursive Journal persistence. All remain in
existing role targets; no additional runtime manager, execution abstraction or
mandatory route for ordinary filesystem access is introduced.

## Capability classification

| Existing capability | Responsibility / resulting owner |
| --- | --- |
| bounded `read_file`, path predicates | Generic byte/filesystem capabilities / I/O |
| native open/create, write loops, link/rename/unlink/rmdir, fsync/flush, reparse/no-follow adaptation | Platform adaptation / `io::FileHandle` and I/O namespace functions |
| native handle release, directory flock/named mutex lifetime | Runtime resource management / I/O; choosing when to lock stays with the caller |
| `internal::write_file_atomic`, `create_file_atomic`, `replace_file_atomic` | Staging/publication/durability orchestration / shared Persistence |
| temporary UUID names, `TemporaryFile`, `check_pending_temporary` | Staging allocation, invocation-owned cleanup and conservative interrupted-write policy / shared Persistence |
| `create_directories_durable` | No-follow ancestor traversal plus creation and ordered link synchronization / shared Persistence |
| `create_empty_file_durable` | Exclusive presence publication, retention on failed sync and required synchronization / shared Persistence |
| `sync_regular_file`, `sync_directory` | Safe path-based persistence barriers with protocol error mapping / shared Persistence; raw handle sync remains I/O |
| `remove_file_durable`, `remove_empty_directory_durable` | Validated removal, parent sync, retry evidence / shared Persistence |
| `move_directory_durable` | Absent-target policy, rename and both parent barriers / shared Persistence |
| FileError publication/durability conclusions | Persistence evidence interpretation / shared Persistence |
| Repository locators, reserved-name scan omission, compound Move evidence, Catalog callbacks | Domain/projection semantics / existing Backend owners |
| Backend root and State ownership locks | Existing role-specific lifecycle ownership; file safety, owner/link checks and lifetime stay Backend-private |
| Journal histories, validated Open staging aliases and append-tail reconciliation | Backend-private Recovery; not a general Entry artifact resolution policy |

The extraction composes I/O handles rather than relocating platform syscall blocks
into Persistence. The protocol source has no Windows/POSIX headers or syscall code.
Existing role-specific ownership/IPC mechanisms have not been broadly refactored.

## Actual interfaces

All path-based functions return `std::variant<std::monostate, FileError>`:

- `create_file_atomic(path, bytes)` and `replace_file_atomic(path, bytes)`;
  byte spans and zero-copy string-view overloads.
- `create_directories_durable(path)`, `create_empty_file_durable(path)`.
- `sync_regular_file(path)`, `sync_directory(path)`.
- `remove_file_durable(path)`, `remove_empty_directory_durable(path)`.
- `move_directory_durable(source, destination)`.

Names, argument semantics, file formats and successful/failure results are preserved;
namespace/header ownership moves from D32 `folio::recovery` to `folio::persistence`. No permanent
compatibility aliases remain. Private atomic callback and thread-local lifecycle/
atomic test hooks now live under `lib/src/persistence/internal/`. They override
synchronization in protocol tests, not production behavior.

`create_file_atomic_owned` and `replace_file_atomic_owned` use the same protocols
with a caller-persisted exclusive staging UUID. Neither interprets business intent
nor depends on Journal. `discard_owned_creation_staging` removes only the exact
associated staging name (also usable for replacement stages), after its caller
has established ownership and independent protection. `create_file_atomic_locked`
can preserve staging on failure; Save/Create's self-contained envelope uses this
policy because a complete durable envelope can already carry responsibility before
Journal association. Unknown artifacts remain conservative refusals.

## Persistence protocols

Atomic creation requires an absent destination; replacement requires an existing
regular file. Both refuse destination symlinks and lock the parent directory for
cooperating writers. The existing `.<filename>.tmp-<random-uuid>` convention remains.
Any matching pending artifact conservatively returns RecoveryRequired before a new
staging file is created, without interpreting, deleting or publishing the artifact.
Unrelated temporary names do not block the destination. The scan remains as before;
this refactor adds no global scan or unbounded retry.

POSIX ordering remains exclusive staging → write → file sync → explicit close →
staged namespace sync → hard-link creation / rename replacement → publication
namespace sync → create-link cleanup and cleanup sync. Each invocation owns at
most one temporary path. Runtime cleanup attempts removal of only that path;
crashes or cleanup failures can retain information. Failed publication sync does
not roll back the destination. Prior protected information is not discarded merely
to make a retry structurally valid. Windows retains exclusive staging, file flush,
explicit close and MoveFileExW publication with existing replacement flags and
WRITE_THROUGH; it does not gain POSIX parent-directory durability.

Lifecycle paths must be canonical absolute paths with no symlink components, under
caller-excluded external mutation. Directory establishment synchronizes every
ancestor link on POSIX, including existing links for safe retry. Presence-only
exclusive files remain published on sync failure. Regular removal validates type,
unlinks, then syncs parent even on absence; a failed parent sync is retryable.
Directory transition checks absent destination under caller-exclusive coordination,
renames, then syncs destination/source parents without rollback. This is not a
hostile-writer-safe compare-and-swap. Empty directory removal also syncs parent on
absence. No destructive reclamation policy is added to these generic protocols.

Existing Windows directory establishment/removal of files retain their weaker
metadata behavior; explicit directory sync/move/empty removal fail as unsupported
durability. Journal remains disabled there. POSIX uses fsync, without adding macOS
F_FULLFSYNC, universal hardware/power-loss, network filesystem or hostile-writer
claims. Native verification is recorded separately from platform code coverage.

## Errors and evidence

I/O handles return `std::error_code` primitive facts and supply no publication or
whole-protocol durability conclusions. `io::ReadError` remains read-specific.
`persistence::FileError` retains the existing aggregate layout and meanings:
InvalidPath, IoError, DurabilityFailure, RecoveryRequired; path, message and original
system diagnostic; `replacement_completed` for publication/removal; and
`durability_confirmed` for required destination synchronization completed before a
later cleanup failure. Neither an error code nor false publication evidence proves
absence after an independent interrupted attempt. True publication alone is not
durability. Cleanup failures preserve the original established facts.

Existing Repository filesystem error adapters also use this type to preserve their
result alternatives, without changing domain errors, mutation status or evidence.
Journal retains it as a distinct cause under JournalError, separate from its own
Ticket/sequence evidence. Unexpected exceptions still propagate as fatal; staged
runtime ownership cleanup and locks unwind. JournalFatal evidence behavior remains
unchanged. No universal Error Framework, business effect, Process state or IPC
change is introduced.

## Consumer migration and remaining work

Config still creates only a missing factory configuration atomically. Logging still
uses durable directory/presence establishment without controlling lifecycle or
logging payloads. Repository still owns authoritative-data validation, compound
Move, callbacks and inconsistency; atomic persistence is delegated to Persistence.
CatalogMaintenance keeps Index and Session Marker policy and finalization order.
RepositoryOwnership uses shared Persistence for directory establishment and retains
its own role-specific locks/listener. Journal uses Persistence for atomic Ticket
establishment under its existing root lease, path-based synchronization and durable
whole-file removal; I/O supplies bounded reads, append/truncate and native handles.
[D33 single-file storage](journal-implementation.md) preserves the public Handle
semantics while replacing the provisional physical layout and reconciliation.

General Entry artifact inspection/reconciliation remains open: detecting reserved
names is complementary to business-authorized resolution, not duplicated Recovery
logic. Do not apply Journal's immutable matching-event cleanup to mutable Entry
replacement. See [REC-IO-01 and storage redesign](../../development/plans/recovery.md#remaining-r1-design-work)
and the updated [source investigation](../../development/reports/journal-io-investigation.md).
No Journal-backed business operations, dispatch, Vault or new automatic cleanup is implemented.
Journal Execution/lifecycle integration is documented in [Backend Recovery](backend.md).


### Publication under an existing lease

`create_file_atomic_locked(path, bytes, locked_parent)` reuses the same atomic
no-overwrite algorithm without reacquiring a second directory lock. The caller
must retain the exclusive lock of that exact parent for the whole call. Ordinary
create/replace still acquire their own locks; behavior and evidence are unchanged.
This supports Journal root ownership without recursion or duplicate protocols.

## Caller-associated creation staging

[Move Recovery](record-move.md#staging-and-interrupted-journal-establishment) reuses
the existing create protocol through `create_file_atomic_owned(path, bytes, Id)`.
The caller persists a fresh staging association before publication and excludes
conflicting writes. `check_no_pending_staging` exposes conservative inspection;
`discard_owned_creation_staging` removes only the explicit associated regular stage
and confirms parent durability, including absence after interruption. The caller
must establish ownership and independent preservation first. Other stages continue
blocking writes. These primitives neither authorize Entry repair nor interpret
content, and remain independent of Backend, Journal and Command IR.

Borrowed-parent atomic create additionally accepts `StagingFailurePolicy::Preserve`.
The default Cleanup behavior is unchanged. Preserve retains allocated stage bytes
on ordinary/fatal failure before confirmed publication, even when a synchronization
outcome is uncertain. Journal Open uses this because staged context may already
activate a durable responsibility. After canonical publication durability, redundant
staging still receives explicit normal cleanup. Persistence does not decide whether
retained contents can be published or discarded; the owner must reconcile them.
