# Cross-platform I/O — Implemented

Shared `lib/io/` provides platform-independent abstractions over filesystem and
OS capabilities. It is byte-oriented and domain-independent. Useful conveniences
are permitted; an algorithm does not belong to I/O merely because it uses files.
[D32](../architecture/decisions.md#d32--io-capabilities-and-recovery-owned-persistence)
separates these capabilities from higher-level protocols.
[D34](../architecture/decisions.md#d34--neutral-persistence-and-backend-recovery-execution)
assigns those protocols to neutral shared [Persistence](../architecture/recovery/persistence.md).

## Files and interfaces

- [`filesystem.hpp`](../../lib/include/folio/io/filesystem.hpp) and
  [`filesystem.cpp`](../../lib/src/io/filesystem.cpp): bounded opaque `read_file`.
- [`handle.hpp`](../../lib/include/folio/io/handle.hpp) and
  [`handle.cpp`](../../lib/src/io/handle.cpp): move-only `FileHandle` access,
  exclusive creation, direct append access and explicit truncation, complete byte
  writes, explicit synchronization/close,
  directory-relative inspection and namespace operations, cooperating directory locks.
- `path.hpp/.cpp`: NUL checking, native component comparison, containment/overlap.

`FileHandle::directory`, `regular`, `appendable`, `create_file` and `child_directory` return a
handle or original normalized `std::error_code`. Other operations return an error
code (empty on success). Handles own native resources, with no persistent work
lifecycle. Destruction closes access and releases locks; it does not synchronize,
remove paths, resolve staging information or establish business completion.
Moved-from handles may only be destroyed or assigned. Native-handle access borrows
without transferring ownership, including for deterministic protocol fault tests.
Windows directory mutexes must be acquired/released on the same thread.

Single child names reject empty/NUL, absolute, dot and parent traversal. POSIX child
access uses descriptor-relative operations. No-follow directory/regular access
rejects the final symlink (Windows reparse target); callers supply ancestor
confinement and exclude external namespace replacement. Raw rename may replace a
destination; publication without replacement uses POSIX hard link or Windows move.
Neither implies a complete durability protocol. Windows publication preserves
`MOVEFILE_WRITE_THROUGH`. `FileHandle::sync` wraps POSIX `fsync` or Windows file
flush, with unsupported directory sync explicit. Directory locks use POSIX `flock`
or the existing Windows identity-keyed named mutex, with nonblocking contention.
These are advisory/cooperating capabilities, not protection against hostile writers.

Reads return owning `std::string` bytes without parsing or text conversion, capped
by the caller. Embedded NUL/arbitrary byte values survive. `ReadError` distinguishes
I/O and size-limit errors; confinement/symlink policy remains the caller's job.

## Atomic and durability contracts

Atomic create/replace, staged publication, pending-artifact refusal, safe path-based
durability barriers and durable lifecycle helpers now belong to shared
[`folio::persistence`](../architecture/recovery/persistence.md). There are no duplicate
I/O forwarding APIs. `FileHandle::sync` is the low-level synchronization capability;
Persistence's path-based `sync_regular_file`/`sync_directory` additionally enforce the
existing lifecycle path policy and return persistence-protocol diagnostics.

## Ownership and adapters

Config owns TOML/default/effective-path policy; Storage owns Entry filenames,
locators, discovery, authoritative data and Catalog consistency. They use I/O for
ordinary reads/inspection and Persistence for persistence protocols. Storage retains
distinct `StorageError` and `persistence::FileError` alternatives; the latter's cause
and publication/durability flags survive unchanged through callbacks and mutation
evidence. The Application/IPC contracts are unchanged. Journal publication is not
a business authoritative effect. [Error ownership](../architecture/recovery/persistence.md#errors-and-evidence)
details the migration.

Dependency direction is consumers → shared Persistence → I/O. Consumers
may also use I/O directly. I/O depends on neither Recovery nor runtime roles;
shared Persistence depends on neither Backend Journal nor business modules. Physical
placement in `folio_shared` does not turn Persistence protocols into I/O ownership.

## Explicit directory lifecycle capabilities

Low-level directory access, creation, rename, removal and synchronization live in
I/O. Recovery composes them into ancestor-link establishment, durable directory
transition and retryable durable removal. [Protocol ordering and platform limits](../architecture/recovery/persistence.md#persistence-protocols)
remain unchanged: existing Windows lifecycle helpers retain weaker metadata
semantics, explicit durable directory transition/removal remain unsupported, and
Journal acquisition remains unsupported there. No universal power-loss guarantee,
stronger macOS flush, network-filesystem guarantee or Entry repair is added.


`FileHandle::appendable` opens an existing no-follow regular file without creation;
POSIX writes use O_APPEND, Windows positions access at EOF under caller
serialization. `truncate(length)` changes file length without synchronization.
Callers supply coordination and decide whether truncation is legitimate; I/O does
not recognize incomplete Journal Frames or reclaim protected information.
