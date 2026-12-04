# Standalone Journal foundation

**Status:** REC-STORAGE-01 implemented as single-file Tickets. [D31](../decisions.md#d31--backend-recovery-r1-and-journal-abstraction),
[D32](../decisions.md#d32--io-capabilities-and-recovery-owned-persistence) and
[Journal semantics](journal.md) remain authoritative; the Reliability Contract
Catalog remains normative. Standalone verification does not establish business RC
satisfaction. [D33](../decisions.md#d33--single-file-journal-storage) records this
physical redesign, superseding the provisional directory/Event-file layout.

## Native API and ownership

Backend-private [`journal.hpp`](../../../server/include/recovery/journal.hpp) and
[`journal.cpp`](../../../server/src/recovery/journal.cpp) use `folio::recovery`.
The native Handle-based interface remains:

| Capability | API / successful value |
| --- | --- |
| Exclusive root ownership | `Journal::acquire(root)` / `Journal` |
| Durable establishment | `journal.open(dispatch_key, information)` / `Ticket` |
| Existing Ticket access | `journal.access(identity)` / `Ticket` |
| Complete ordered history | `ticket.history()` / `TicketHistory` |
| Durable extension | `ticket.append(information)` / `std::monostate` |
| Explicit durable closure | `ticket.close()` / `std::monostate` |
| Explicit interrupted establishment reconciliation | `journal.reconcile_open()` / `std::monostate` |
| Lightweight namespace observation | `journal.enumerate(limit)` / observations |
| Explicit bounded maintenance | `journal.maintain(ticket_limit, removal_budget)` / removed count |

Lifecycle provisioning and the Process-facing Ticket representation are defined in
[Backend Recovery](backend.md#runtime-instance-and-provisioning); the native API
remains independently usable and contains no Command IR dependency.

Results use existing variant-based `core::Result<T, JournalError>`, never void.
Journal and Ticket are move-only. Ticket is the runtime Ticket Handle; destruction
releases runtime ownership only, never closes, synchronizes or discharges work.
Shared private root state keeps the lease alive after Journal destruction while
handles remain. Moved-from objects may only be destroyed or assigned.

One nonblocking POSIX root-directory `flock` excludes cooperating owners, including
aliases. One mutex serializes all operations and maintenance. Callers supply a
canonical absolute dedicated root without symlink components, and exclude external
content/namespace changes throughout ownership. There are no parallel writers,
permanent native file handles for every Ticket, background workers or business
resource-management abstractions. Backend lifecycle provisioning and Command integration are described in [Backend Recovery](backend.md#runtime-instance-and-provisioning).

## Representation and Codec placement

```text
journal-root/
  <independent-canonical-uuid>.ticket
```

There is one file per Ticket, direct identity lookup, no persistent global index,
segments or global compaction. UUID allocation uses `core::Id::generate()` without
equating Ticket identity with Record, Entry, Mutation or Process identity. Open
uses atomic exclusive publication; collisions fail without replacing information.
Temporary files exist only during atomic Open, not ordinary append or Close.

The pure bounded Codec remains in
[`server/include/codec/journal.hpp`](../../../server/include/codec/journal.hpp) and
[`server/src/codec/journal.cpp`](../../../server/src/codec/journal.cpp).
Journal owns its format semantics. Business payloads remain opaque; no business
payload Codecs, second serialization framework or Storage dependency is added.

All integers are unsigned little endian. Selected format:

| Part | Fields, in order |
| --- | --- |
| Ticket header | `FJTK` (4 bytes), format version 2 (u32), canonical UUID text (36), dispatch-key length (u16), key (1–256 non-NUL bytes), BLAKE2b-256 of preceding header bytes (32) |
| Frame header | `FJEV` (4), sequence (u64), kind (u8), payload length (u32), BLAKE2b-256 of preceding 17 Frame-header bytes (32) |
| Frame body | Opaque payload, BLAKE2b-256 of complete Frame header and payload (32) |

Frame overhead is 81 bytes. Kind values are Open=0, Append=1, Close=2. Sequence
starts at zero and is contiguous; only the first Event is Open. Close has an empty
payload and must be final. The key and identity appear only in the Ticket header;
decoding reconstructs the existing `JournalEvent` API (key only on Open). Header
integrity protects Frame length before it is used to recognize a partial payload.
Hashes detect accidental damage, not hostile editing, deletion or authentication.

## Persistence and direct append

D34 preserves D32 layering: Backend Journal → shared Persistence +
I/O. I/O depends on neither Recovery nor Backend. Basic protocols never establish
another Ticket. No algorithm is moved back into I/O.

1. Acquire uses `create_directories_durable` for ancestor links, then retains the
   exclusive root lease.
2. Open encodes the complete header/Open Frame and uses Persistence's
   `create_file_atomic_locked`, borrowing that lease. It executes the existing
   exclusive staging, file sync, staging namespace sync, no-overwrite hard-link
   publication, publication sync and staging cleanup/sync protocol. Borrowing the
   lock avoids conflicting with the same root through a second descriptor. The
   caller must hold the exact parent-directory lock throughout this protocol.
3. Append and Close open the existing no-follow regular file for direct append,
   write just the new encoded Frame, synchronize the file using Persistence's
   `sync_regular_file`, and explicitly close runtime access. No separate staging,
   directory mutation, complete-file rewrite, prior-history read or per-Event
   permanent file is needed. Successful Result confirms the new Frame's durability.
4. Initial access and invalidated state read and validate one bounded file, reconcile
   only a recognizable short final Frame, synchronize the resulting file and root
   namespace, then publish runtime metadata. Complete visible Frames are adopted
   only after this confirmation. A complete visible Close alone is insufficient.

Shared I/O adds `FileHandle::appendable` (existing regular file, no-follow, no
creation), and `truncate(length)` (length change without synchronization). POSIX
uses `O_APPEND` and `ftruncate`; Windows uses explicit end positioning and
`SetEndOfFile` under caller serialization. These are capabilities, not tail policy.
`FileHandle` destruction supplies no durability. Recovery retains ownership of
publication and path-based synchronization protocols.

## Validated prefix and incomplete tails

A complete valid Frame is the minimum logical Event. An incomplete attempt has no
logical effect; it need not be completed, replayed or retained. Incomplete Close
leaves Open work. An unsuccessful append can nevertheless leave a complete Frame,
so callers must inspect evidence/history before repeating business intent. There
is no exactly-once or business deduplication guarantee.

The Codec checks Ticket magic, version, identity, key bounds and integrity, then
walks contiguous Frames. At EOF a short final Frame is recognizable only when:

- Its available magic/sequence bytes match the expected next Frame.
- Available kind and length fields satisfy lifecycle and payload bounds.
- Available Frame-header digest bytes match, once length is available.
- Available final digest bytes match, once the full payload is available.
- There is already a complete Open, and no preceding Close.

Only this short suffix is eligible for truncation to the last validated boundary.
A successful truncation must be followed by file synchronization before dependent
writes. If truncation or sync fails, metadata stays invalid. Repeating truncation
or reconstructing an already-truncated file preserves the same validated prefix.
No staged append, per-append sidecar, commit log or replay state machine is used.

Malformed or unsupported headers, unexpected magic/sequence/kind, invalid lengths,
checksum mismatches, invalid interior Frames, data after Close, unreadable files,
or incomplete Open return errors and remain untouched. No arbitrary suffix is
skipped to manufacture a valid history. A whole missing file is NotFound; an
existing incomplete/unreadable file is never reported as absent or Closed.

### Storage assumptions and ambiguity

Safe truncation relies on exclusive cooperating access, previously synchronized
prefix bytes remaining intact, and interrupted sequential append leaving only a
possibly short new suffix. Previously durable Frames must not be shortened or
rewritten by storage failure; namespace replacement and external edits invalidate
runtime knowledge and are outside the ownership contract. These assumptions are
necessary: bytes alone cannot distinguish a recognizable interrupted append from
an external truncation of an established Frame or corruption that mimics its
prefix. A short payload has no complete checksum with which to prove its content.
The protocol does not claim to make that distinction under arbitrary storage
corruption. If those storage assumptions cannot be provided, preserve the file
and do not use automatic truncation; a stronger protocol would need separate
requirements and approval. No such universal guarantee is asserted here.

A corrupted complete Frame, even at the end, is retained rather than called an
incomplete write. A valid but unconfirmed Frame is retained, synchronized and
incorporated. Whole-file/tail deletion by an external actor cannot be detected by
an independent ledger; no historical receipt service is provided.

## Runtime metadata, limits and completeness

The root state owns one metadata item per accessed Ticket: validity, lifecycle,
validated byte boundary and next sequence. All handles use this same item. No
payload histories or per-Ticket native handles remain cached. Successful Open and
append update it; failed/uncertain persistence, fatal exceptions, explicit history
validation and reclamation invalidate it. Independent Journal lifetimes reconstruct
it. Relevant namespace changes are serialized and invalidate before mutation.
External changes during ownership are prohibited, rather than detected on every
append. Ordinary successful append costs O(new payload) encoding/writing plus one
file sync, independent of accumulated Event count. History access intentionally
reads and validates the complete bounded Ticket.

Limits remain 1 MiB per payload, 4096 Events, 16 MiB total encoded file, and 4096
root objects. Append reserves both a Frame slot and 81 bytes for Close. Limits
reject work without dropping information. The root bound now describes Ticket
files, rather than Ticket directories; the Event bound remains useful for bounded
history API allocation. Enumeration reads no payloads and either returns all
observations within the supplied bound or an error. An observation is not a
validated history or proof of activation. Unknown root information blocks complete
enumeration and new establishment.

Interrupted Open can retain staging information. Access may durably remove only
recognized UUID-suffixed staging hard links to that exact validated published
Ticket, after file/root confirmation. Other staging information is retained and
blocks ordinary namespace operations. The explicit establishment-reconciliation
path below may publish complete valid stages or discard recognizable incomplete
prepublication prefixes; other artifacts remain protected. Reconciliation examines at most 8192 root names (active plus staging).
Supported Open establishment repair is now explicit through `reconcile_open`; see [production reconciliation](#production-establishment-reconciliation). Ambiguous/corrupt information remains blocking.

## Errors, evidence and fatal exceptions

`JournalError` separates cause (`FileError`/`ReadError`) from identity, optional
sequence and `NotPublished`, `Published`, `Durable`, `Unknown` evidence. Open retains
atomic-publication facts. Failure before opening the append target is NotPublished
for that attempt; failure during writes is Unknown because a complete Frame may
exist. Complete write with failed sync is Published, not Durable. Successful sync
followed by close failure retains Durable evidence. Reconciliation confirms facts
before publishing usable metadata. Inspection/removal uncertainty is conservative.

Unexpected persistence exceptions remain fatal. `JournalFatal` retains the original
`exception_ptr`, Ticket/sequence context and last established observation. It never
becomes an ordinary Result; invalid runtime knowledge cannot enable later writes.
Business authoritative effects, outstanding responsibility, ApplicationError,
AuthoritativeChangeStatus, Process evidence and IPC remain separate and unchanged.

## Reclamation

Only explicit maintenance reclaims. Business logic determines legitimate closure;
Journal checks complete durably confirmed Closed history. Whole-file unlink then
parent-directory sync is sufficient: interruption leaves either absence or the
intact Closed Ticket, never a partially deleted Open history. No retirement
namespace or per-Event removal is retained. Uncertain unlink invalidates surviving
handles; they must resolve actual presence before proceeding. Maintenance first
syncs the root as a retry barrier for a prior uncertain removal. Later absence does
not reconstruct an operation receipt or imply business success.

`ticket_limit` bounds examined Tickets; `removal_budget` bounds whole-file removals
(each Ticket is one object). Native defaults remain 16 and 4096. Production selects
16 examinations and four removals through [lifecycle maintenance](lifecycle-maintenance.md).
A runtime cursor rotates past Open Tickets; there is no Open-history pruning or compaction. A failed call can already have removed earlier Tickets; it is not an
all-or-nothing transaction. Stale handles return NotFound after reclamation.

## Compatibility and platform limits

The old directory/Event-file format was an unintegrated pre-release foundation.
No automatic migration or permanent old-format decoder is introduced. Existing
UUID directories and retired directories are recognized as Unsupported and remain
untouched; direct old-identity access likewise reports Unsupported. Unknown root
objects are retained. Anyone with protected old-format data must preserve it and
arrange explicit migration before reusing that root; this change authorizes no
destructive conversion. Format version 2 is independent of Entry, Index and IPC
version domains and deliberately rejects other Ticket versions.

POSIX directory fsync, hard-link publication and advisory root locking on a
cooperating local filesystem remain required. Windows acquisition remains
Unsupported before root modification; its I/O primitive implementations do not
supply Journal directory durability. Linux native verification remains pending.
macOS uses existing fsync, without a new F_FULLFSYNC guarantee. No claims cover
hostile namespaces, arbitrary corruption, network filesystems, hardware violating
flush guarantees or universal power-loss safety.

## Verification and remaining integration

[`journal_test.cpp`](../../../tests/recovery/journal_test.cpp) covers lifecycle,
ownership, multiple handles, frame integrity, every short append boundary,
reconciliation failures, complete unconfirmed Frames, interrupted Close, fatal
context, independent lifetimes, process interruption and reclamation. Deterministic
counts check zero prior-history reads and one write/sync per normal append.
Primitive append/truncate and borrowed-lock protocol tests remain distinct.

For N Events the old representation used N files plus one Ticket directory; the
new representation uses one file. Encoded cost changes from 93 bytes per Event
plus repeated Open key to 78 bytes plus key per Ticket and 81 bytes per Frame.
For 101 Events and a seven-byte key this is 8266 overhead bytes versus 9400, before
payloads and filesystem allocation/metadata overhead. Ordinary old append read,
decoded, re-encoded and synchronized the full history and staged another file;
new append processes only the new Frame. No timing benchmark or workload-wide
scalability claim follows from operation counts.

Executed results belong to [development status](../../development/status.md#journal-foundation).
Injected syscall failures and process exits are separate from hardware power-loss
verification. [Recovery integration gates](../../development/plans/recovery.md#remaining-r1-design-work)
remain open for broader workflows; [Move](record-move.md) and
[Save/Create](record-write.md) implement business continuation, readiness and dispatch. [Bounded automatic maintenance](lifecycle-maintenance.md) is implemented; broader public mutation/IPC
implications and Vault remain deferred.

## Production establishment reconciliation

[Record Move integration](record-move.md#staging-and-interrupted-journal-establishment)
adds explicit `reconcile_open`, invoked by Recovery discovery before enumeration.
It synchronizes the root, recognizes allocator-owned Open stages, confirms/publishes
a complete valid Open without replacement, cleans only validated aliases, and
durably discards recognizable incomplete prepublication prefixes with no valid Open.
Corrupt, unsupported, conflicting and unrecognized information remains protected
and blocking. The root scan is bounded to 8192 objects. Ordinary enumeration still
refuses unresolved artifacts; the native Journal remains independent of Command IR
and business payload semantics. This does not generalize append-tail reconciliation
to authoritative Entry files. Earlier statements describing incomplete Open
repair as deferred refer to the D33 foundation checkpoint, superseded by this path.

Open now selects Persistence's explicit Preserve-on-failure staging policy: complete
or uncertain staged context is not erased by generic runtime cleanup before canonical
publication durability. Existing non-Journal Persistence consumers retain their
original cleanup behavior. Reconciliation, rather than failed Open alone, determines
whether retained information establishes a valid Open or is a recognizable incomplete
prepublication prefix with no logical Event.

## Partial namespace observation

`Journal::observe_namespace()` provides named regular Ticket candidates plus explicit
namespace uncertainty, bounded by the existing Ticket and root-object limits. It does
not validate histories or establish absence. Recovery validates each accessed history
independently; anomalies continue restricting service and preventing reclamation. Strict
`enumerate()`, Open association and maintenance still refuse namespace anomalies. This
allows safe existing work to progress without interpreting, adopting or discarding unknown
establishment artifacts. See the [obligation audit](backend-verification.md).
