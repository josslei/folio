# Storage and persistence contract

**Status:** implemented Normal persistence, with planned Vault/Recovery extensions
marked in their sections. This is the owner for file layouts, Repository/Catalog
coordination, Index and Session Marker safety. The Application
[mutation contract](mutations.md) owns public outcomes and editing rules;
[Backend lifecycle](backend-lifecycle.md) owns runtime sequencing.
The [domain specification](../domain/records.md) owns evolving Record semantics;
[coverage/migration](../development/plans/domain-integration.md) separates those
requirements from the current formats and APIs below. Shared business Ownership
is independent of Directory membership and runtime/resource ownership.

## Target Command integration

The [Command System](../architecture/command-system.md#writers-catalog-and-maintenance)
replaces permanent global serialization with resource-specific protection, without
asserting Repository is thread-safe today. DF routes authoritative work through
scoped Reservations and retains one write worker as a temporary restriction.
Creation availability checks do not reserve UUIDs/paths; production parallel writers
must add protection for those dependencies before they are enabled.
Catalog publication must incorporate changes into synchronized current state or
validate/rebase candidates, never overwrite concurrent changes with stale roots.
Coordinated multi-change publication must not expose invalid intermediate Domain
states. Reservation/publication does not transact files or provide crash atomicity.

CatalogMaintenance retains construction/reconstruction; MetadataCatalog remains a
projection, not an executor. Repository persists data and reports matching evidence;
no content-execution hooks are permitted. With eventual parallel writers, new write
grants must obey Inconsistent restrictions and existing work needs safe boundaries.
These remain required design gates for production parallel writers.

The implemented Root field, physical terminology, ownership URI parsing and
relation candidate validation are in the
[DF Implementation Design](../development/plans/domain-foundation-design.md#7-minimum-persistence-and-semantic-grammar).
Revision evidence travels on Repository/Application result envelopes, not Core
Snapshot fields.

## Principles and Boundaries

Shared `folio::core::Result<T, E>` from `lib/include/folio/core/result.hpp` is
`std::variant<T, E>`. StorageResult and RepositoryMutationError retain distinct
Storage/Recovery persistence error alternatives; see [I/O ownership and adapters](io.md#ownership-and-adapters).
The public Application contracts do not expose these private Storage results.

- Folio uses independent file-based persistence; there is no database.
- Persisted Folio Entries are authoritative; the MetadataCatalog and its binary index are rebuildable projections.
- Entry reading is best-effort in both version directions; reading does not imply safe editing. Release, Entry, Index and IPC versions are independent. See [Entry compatibility](#entry-compatibility-and-version-domains).
- Storage, Vault, and future Git synchronization are separate concerns. Synchronization algorithms are outside this design phase.
- Startup supplies effective StoragePaths with `normal_root`, `vault_root` and
  ApplicationPaths for config/data/state/cache/logs/optional runtime explicitly. No storage paths are hard-coded or defaulted by the filesystem layer. The state root is separate from the data roots.

An Entry is an independently identifiable persistent Folio object. The four current Entry types are Log, Document, Todo, and Directory. All four are conceptually at the same level. Directory membership is a relationship between Entries, not a domain hierarchy. Directory is also an Entry. Record means specifically Log, Document, or Todo. Log, Document and Todo compose shared Record properties without inheriting from a common Entry base. The historical MessagePack `entries` key remains unchanged.

## Normal Data Formats and Layout

Normal Entries use `logs/`, `documents/`, and `todos/`. Logical Trash is planned, not implemented. Logs stay flat. Documents and Todos may be organized into one level of physical folders corresponding to their logical Directories. Directory is a first-class Entry alongside Log, Document, and Todo, with organizational behavior. Its stable UUID and UTF-8 logical display name are stored in `.folio-dir.toml`. Folio-managed physical Directory names are ASCII UUIDs (`<uuid>/`); renaming a Directory changes only its logical name and does not change its physical path.

Normal Logs and Documents are Markdown files with TOML front matter delimited by `+++`. Normal Todos and directory metadata are TOML. toml++ is pinned as a Git submodule under `thirdparty/` and is used by the in-memory TOML codec. Encoding and decoding produce/consume text and do not perform file I/O, encryption, or storage operations. New Entry documents emit `schema_version = 1`; reads validate a positive integer version and the supported field structure as described below.

### Entry compatibility and version domains

#### Pre-v1.0 refactor policy

All schema versions remain **1 before v1.0**, including Entry, Index, IPC and other
applicable schema/version domains; do not increment them for pre-release breaking
changes. These remain independent domains, distinct from the software release
version. Version 1 alone cannot certify compatibility between pre-release builds.
No existing Dataset needs preservation through the current DF breaking refactor,
so no migration implementation is required for it. Future ENTRY-COMPAT/ENTRY-MIG
obligations, unknown-field/write-protection safeguards and coverage approval gates
remain intact. Migration needs for later real data are evaluated at their design gates.

DF persistence uses Markdown with TOML front matter for Log/Document and TOML with
Notes/Checkboxes for TODO. The pre-release Memo→Document and Subtask→Checkbox
terminology transition is complete. Current APIs and formats below describe the
implemented schema version 1. [Ownership authority](../domain/ownership.md#ownership-authority)
defines the business source of ownership facts; Root uses explicit
`root_owned = true`.

**Approved policy; codec classification and Repository write protection implemented.**
Newer Folio should read older Entries, and older Folio should read newer Entries,
whenever their contents can be interpreted safely. Version numbers cannot bypass
field validation. This is best-effort compatibility, not proof that arbitrary
future schemas preserve the meaning of familiar fields.

| Classification | Validated document | Managed behavior |
| --- | --- | --- |
| Fully compatible | Required known fields and values validate; no unknown properties, regardless of version difference | Read, Catalog projection and writing |
| Compatible | Known fields validate, but additional properties are unrecognized | Read and Catalog projection; reject authoritative rewriting |
| Incompatible | Required fields missing, known field types/values invalid, or malformed framing/TOML/version | Reject typed loading; do not invent Catalog metadata |

Known optional omissions retain their existing defaults. Nested contexts, due
values and every Checkbox are included in the structural assessment. A matching
version does not authorize dropping extensions. `schema_version` remains a required
positive integer; unfamiliar positive numbers alone are not errors.

#### Current implementation and verification

The [Entry codec](../../server/src/storage/codec.cpp) decodes all known fields
and return `Result<core::Annotated<Snapshot, EntryCompatibility>, CodecError>`. There is no compatibility output
parameter on Entry decoders. The `.annotation` assessment records the source version and first unknown field path; it is private
Storage information, not a Core Snapshot property. Structural inspection compares
the source against metadata/TOML generated from the validated Snapshot; it does
not serialize the Record body or compare version numbers to establish writability.

All four decoders accept extensions for reading. Unknown fields are not preserved
in Snapshots or subsequent encoding. `NormalRepository` therefore assesses the
actual source document before Update, Move (including same-location requests),
and Directory Rename, rejecting extensions with `StorageErrorCode::WriteProtected`
before any authoritative write. Application maps this to `EntryWriteProtected`
and the existing `NotApplied` failure/evidence contract. Immediate Todo changes
reuse the same protected Update path. Create emits the current schema.
Fully compatible documents with another version can be replaced in the current
schema; this is an ordinary supported rewrite, not a Migration mechanism.

Legacy Directory metadata without `kind` still requires trusted Repository module
context. Legacy Todo `description` still cannot replace required `title` and
`notes`; no conversion rule is invented. The Entry codec treats Markdown bodies as
opaque text; the separate Semantic Parser may recognize supported Folio expressions
without changing Entry compatibility. A front-matter `content` extension does not
shadow the body and makes rewriting ineligible.

[Codec tests](../../tests/storage/codec_test.cpp) exercise version differences,
known-field failures and nested extensions. [Repository tests](../../tests/storage/normal_repository_test.cpp)
verify readable extensions cannot be rewritten and authoritative bytes remain
unchanged. [Application tests](../../tests/application/mutation_instructions_test.cpp)
cover `EntryWriteProtected`, NotApplied and IPC error encoding.
[Scan tests](../../tests/storage/catalog_rebuild_test.cpp) verify readable extended
Entries still supply validated Catalog metadata.

**Incompatible exceptions:** Folio manages only decodable Entries. Incompatible
files must remain untouched and their location/problem must be reported, rather
than fabricated into Catalog metadata or exposed through a new raw-read API.
Current Repository scan errors already carry the offending path and diagnostic;
malformed managed Entries still fail the scan, preserving existing candidate
publication guarantees. Continuing with omissions, incompatible Directory members
and user-facing diagnostic presentation are tracked below, not silently decided.

#### Backend-owned compatibility and Frontend presentation

`Located<Metadata>` carries a private `read_only` flag alongside the locator.
Authoritative scans populate it for Records and Directories; immutable Catalog
views retain it, and scoped/full reconciliation publishes it with the candidate.
The Index persists the flag. Older Index entries without an assessment are rejected
through existing cache validation/startup fallback, so restart rebuilds from Entry
files rather than silently treating unassessed data as writable. The Index remains
schema 1; its cache representation now requires `read_only` for every Entry.

Public Record Loads return `Annotated<Snapshot>` with an
`EntryReadOnly` warning when the captured Catalog assessment prohibits editing.
Core Snapshots remain unchanged. Frontends use the warning to disable editing;
Mutation requests contain no compatibility assertion. Typed mutation Instructions check
the current Backend-owned Catalog assessment before filesystem work. Standalone
Repository rewriting retains its source-document safeguard, using its existing
read rather than performing a separate compatibility read.

External editing is an exceptional out-of-session workflow, not supported
concurrency with an active Backend. Runtime external modification during a Backend
session remains severe unsupported misuse. Cached compatibility assumes Entry
files are not externally changed during that session. Successful explicit Refresh
can re-establish the projection after changes; it does not make concurrent external
editing safe. No per-request scan, filesystem watch or freshness probe is added. Historical binaries were not tested, and matching structure does
not prove unchanged semantics across arbitrary future formats. Partial-file
reading remains future Storage optimization work, not part of this change.

#### Independent version domains

| Version | Purpose and current source |
| --- | --- |
| Folio release | Software release identity; `project(Folio VERSION ...)` in [CMake](../../CMakeLists.txt). |
| Entry schema | Authoritative long-lived user data; Entry codec above. |
| Index schema | Rebuildable projection format; [Index codec](../../server/src/storage/index_codec.cpp). |
| IPC protocol | Runtime communication compatibility; [IPC protocol](ipc.md), currently version 1. |

Their compatibility responsibilities remain independent. The pre-v1.0 policy
above fixes schema versions at 1; it does not relax Index validation, IPC checks
or field compatibility safeguards, or constrain software release numbering.

#### Compatibility follow-up work

- **ENTRY-COMPAT-01 — Deferred Implementation:** complete Frontend read-only UI
  integration. Backend-owned Catalog assessment, Index persistence, Load warnings
  and pre-filesystem Mutation rejection are implemented. Consume `EntryReadOnly`
  to disable editing during Frontend integration; changing a local warning must
  never grant Backend write permission. Unknown-field preservation is not implemented.
- **ENTRY-COMPAT-02 — Not Guaranteed:** familiar field structures cannot prove
  unchanged semantics in arbitrary future versions. Current classification follows
  validated field compatibility; introduce specific additional decoders only when
  real schema evolution requires them and semantics are defined and tested.
- **ENTRY-COMPAT-04 — Open Design Decision:** scan publication after incompatible
  file exclusions, and handling members of an incompatible Directory. Existing
  scans fail on malformed managed Entries. Approve Catalog readiness/publication
  and diagnostic presentation before changing that behavior; no raw-reading API
  or silent partial success is authorized by compatible decoding.
- **ENTRY-MIG-01 — Deferred Implementation:** historical Entry Migration is
  required when compatible decoding cannot safely interpret historical data.
  Design before supporting such schema evolution, including the existing legacy
  Todo layout. Decide compatibility decoding versus persistent conversion,
  incompatible-field preservation, and conversion failure recovery. No conversion
  rule or automatic migration is approved here.
- **ENTRY-MIG-02 — Deferred Implementation:** Vault-aware Migration must account
  for protection and access prerequisites. Design with Vault format evolution and
  Migration; do not infer permission to decrypt or persist plaintext.
- **ENTRY-COMPAT-03 — Not Guaranteed:** arbitrary cross-version reading, editing
  every newer Entry with older Folio, and unknown-field round-trip preservation.
  Add specific guarantees only with implemented codecs/write safeguards and tests;
  additional compatibility paths become required when actual evolution needs them.

### Current v1 Codec Scope

The codec covers common values (`Id`, `Tag`, `Privacy`, `TimestampContext`, `DateContext`, and `DueDate`), Todo and Directory TOML snapshots, and Log and Document Markdown snapshots. It uses stable enum strings, UUID strings, UTC RFC 3339 timestamp strings, `YYYY-MM-DD` date strings, and omits absent optional fields. Log/Document front matter and Todo metadata may contain explicit `root_owned = true`; omitted Root ownership is valid only in a relationship established elsewhere. A due date is a `[due]` table whose `kind` is `Date` or `Datetime`; Todo Checkboxes preserve list order. Directory metadata contains `schema_version`, `id`, `kind` (`Document` or `Todo`), and its UTF-8 logical `name`. `DirectoryKind` is defined once in the public Core Directory header and is preserved by the Directory object, Snapshot, codec, and catalog projection. New encodings include `kind`; legacy version-1 metadata without it is accepted only with an explicit trusted Repository module context. An explicit kind that disagrees with that context is rejected; decoding never guesses a default. IDs, logical names, and schema version remain unchanged. Encoders construct toml++ tables and arrays directly, without parsing fixed TOML templates at runtime.

### Todo TOML v1

Todo snapshots contain separate UTF-8 `title` and `notes` strings. Both are required string fields in TOML and may be empty; notes may contain multiline text. The schema remains version 1, with `title` and `notes` replacing the former `description` field; no legacy-description fallback or migration is provided. Serialization preserves both strings. Core does not supply placeholder titles or reject empty titles; localized defaults and input guidance belong to frontends. Editing either field updates the modification context.

Only the Todo title and Tags are projected into metadata for text queries and sorting. Notes and Checkbox content remain exclusively in authoritative Entry data and are excluded from the catalog.

### Log and Document Markdown v1

Both front-matter schemas require a positive integer `schema_version`, `id`, `privacy`, `title`, `tags` (an ordered string array, possibly empty), `created`, and `modified`; `root_owned = true` is permitted for explicit Root ownership. Log additionally requires `log_date`; Document permits an optional `directory_id`. Time/date contexts preserve their value, timezone, and optional location using the common codecs. `content` occurs exclusively in the Markdown body. Unknown front-matter fields, including a `content` extension or extra fields inside contexts, are readable but make rewriting ineligible. Missing required fields, invalid known values, malformed TOML and invalid version representations produce recoverable codec errors.

The opening delimiter must be `+++` at byte zero, followed by LF or CRLF. The first subsequent line containing exactly `+++`, terminated by LF or CRLF, closes front matter. That entire delimiter line, including its line ending, is framing; the body begins immediately afterward. No blank separator line is inserted or removed. A closing delimiter without a line ending is invalid, including for empty content. LF and CRLF framing may be mixed; bare CR framing, a BOM, delimiter whitespace, and a preamble are not accepted.

Encoding emits LF framing and escapes metadata string newlines so that metadata cannot contain a standalone delimiter line. When writing front matter manually, a standalone `+++` line is reserved for framing, including within TOML multiline strings. All bytes after the closing line are opaque body content, including further `+++` lines, leading/trailing whitespace, mixed newline endings, and the absence of a final newline. Decoding never parses or normalizes Markdown. Snapshot serialization/restoration preserves identity and time contexts without generating IDs or consulting a clock.

New Normal Log, Document, and Todo Entries receive filenames `YYYY-MM-DD_HHMMSS_<uuid>.<ext>`, based on UTC creation time and ASCII characters only. Filenames do not change when a title or Log date changes. Existing entry basenames may differ from this convention without affecting identity or validity, provided they retain the module's formal extension: `.md` for Logs and Documents, `.toml` for Todos. Ordering among entries created in the same second is unspecified.

### Normal repository

The Normal repository stores only `Normal` privacy snapshots. Logs live directly in `normal_root/logs/`. Documents and Todos live directly in their module root or in a single `<directory-uuid>/` child. Each child has `.folio-dir.toml` metadata whose ID must match the physical UUID directory name. The UUID stored in an entry is its identity; a path or filename is only a locator and cannot establish that two files are the same entry. A filename whose UUID or timestamp differs from the stored values is valid and is preserved during updates and moves. The official entry scan reads `.md` files for Logs and Documents and `.toml` files for Todos; `.folio-dir.toml` is read separately as Directory metadata. Other extensions are outside this scan. Across Entry and Directory enumeration, parse only recognized formal Entry files and Directory metadata. Exclude reserved atomic temporary files; unrelated objects may produce nonfatal diagnostics. During discovery, two formal entry files with the same stored UUID are reported as an error even when discovery requested a different UUID. Atomic-write temporary files are outside the official entry scan, so their staged copy may contain the same UUID as the destination. Inspecting and resolving pending temporary files belongs to future Recovery workflows; the entry scan does not parse, delete, or repair them. Recovery artifacts will likewise remain separate from formal entries when their format and location are defined. The repository still validates module placement, Directory references, and safe paths. Directory display names never determine physical paths. The implemented Index is only a rebuildable lookup cache that projects stored metadata, locators and derived relations; entry files remain authoritative.

Record load, update, and move methods accept an optional `relative_path` supplied from Catalog metadata. Move places this optional source locator after the existing mutation callback parameter, preserving existing call sites. With no path, the repository discovers the entry by its stored UUID using the full formal-file scan. With a path, it validates the relative path and module layout, reads that exact file, and checks its stored UUID against the requested ID or Snapshot ID without a full scan. A missing target or a different stored UUID returns `StaleLocator`; an unsafe path, malformed document, or other filesystem failure retains its own error. The repository does not automatically fall back from a supplied path to discovery. The caller can request discovery and refresh its cache after a stale result. Supplied-path operations validate their target but do not detect duplicates elsewhere; explicit discovery and authoritative full reconstruction provide that global check. Directory load and rename directly read `<module>/<uuid>/.folio-dir.toml`, validating its internal UUID, DirectoryKind, and safe physical path. They do not scan unrelated Records or detect identities duplicated elsewhere. Directory paths remain fixed by kind and UUID under the single-level layout.

Creation accepts an optional `CreationCheck` after its mutation callback. Managed callers pass `coordinator.creation_check()` together with the matching typed creation callback. Repository validates/serializes the target, then invokes the creation check before creating folders or publishing data. The stored Coordinator creation check requires Ready status and checks `MetadataCatalog::contains_entry(id)` across all four typed maps without copying metadata or reading files. An occupied UUID returns `DuplicateId`; unavailable or inconsistent Catalog state returns `RecoveryRequired`. Neither case changes Catalog metadata or marks a Ready Coordinator Inconsistent: the ordinary failure notification is classified `BeforeAuthoritativeChange`.

A supplied creation check replaces the filesystem UUID uniqueness scan; a success mutation callback alone does not. Without a creation check, standalone creation preserves its existing `unique_id()`/`scan_for_id()` discovery cost and checks against on-disk Records and Directory UUID folders. Both paths retain atomic destination creation and targeted path, privacy, and Directory reference validation. A stale Catalog can miss an externally introduced duplicate at a different path; this is an accepted managed-path limitation, detected by explicit full scanning/reconstruction. Atomic creation still rejects an occupied destination even when its UUID is absent from Catalog.

The creation check only checks availability; it does not reserve IDs or provide synchronization. Managed Backend execution provides single-writer execution across the creation check, persistence, and Catalog update, use the same initialized Catalog/Repository root, supply both creation hooks, and supply known source locators for normal load/update/move. Callbacks remain separate by purpose: creation check authorizes UUID availability before mutation, while the existing single typed mutation callback handles saved metadata or classified failure afterward. A custom creation check must uphold this contract; an empty creation check intentionally selects standalone discovery. Repository never depends on a concrete Catalog.

An update atomically replaces the existing file found by its stored UUID and preserves its actual filename. A move serializes the entry with its new Directory ID and modification timestamp, atomically creates that payload at the destination using the same filename, then removes the source and syncs its parent on POSIX. If destination publication fails, the source remains; a post-publication failure may leave both paths, while a source removal sync failure leaves uncertain crash durability. Creation may first make the Normal root and module folder; a later failure can leave empty folders, and their directory entries are not separately synced. Directory creation may leave a UUID folder without valid metadata if its metadata write fails. These states require explicit reconciliation. [Record Move Recovery](../architecture/recovery/record-move.md) now protects production Moves and implements their validated continuation. Directory creation and general interrupted root/module/folder reconciliation remain deferred. The Repository capabilities do not implement a transaction or silently resolve partial states; their compound Move ordering is owned by the Composite Command.

## Directory Reconciliation

Directory is the logical grouping that Document and Todo may reference. Normal storage may represent that grouping with one physical folder level; Log has no Directory association. External filesystem changes are validated and reconciled. Storage must not silently overwrite data when it finds unexpected or conflicting filesystem state.

## Privacy and Vault

Privacy levels are `Normal`, `Protected`, and `Hidden`. Normal entries are plaintext. Protected and Hidden entries use the same Vault encryption mechanism. While locked, Protected entries appear as classified placeholders; Hidden entries do not appear. Both display normally when unlocked.

Protected Logs expose their Log date publicly. Protected Document and Todo entries expose existence only, not titles or other sensitive metadata. Public metadata must never disclose private titles, locations, timezones, tags, or logical directories. Privacy cannot be changed after persistent creation in the MVP.

**Planned, not implemented:** the earlier Storage direction proposes encrypted entries as independent binary files named `<uuid>.enc`, under flat `logs/`, `documents/`, `todos/`, and `trash/` directories. Vault Directory representation and locked visibility remain open; this candidate layout is not a finalized Directory contract. See the [Vault plan](../development/plans/vault.md). Encrypted files use a versioned authenticated-encryption envelope containing magic, format version, algorithm and key identifiers, nonce, and authenticated ciphertext. The decrypted payload has its own schema version.

The planned cryptography is libsodium XChaCha20-Poly1305, with a random master key protected by a password-derived Argon2id key. Exact parameters and key lifecycle remain to be designed. Do not treat a GitHub Private repository as end-to-end encryption.

## Indexes and In-Memory Metadata

Persisted Folio Entries, including Directory metadata, are the source of truth. The primary working index is a rebuildable, non-authoritative in-memory Metadata Catalog. Normal Storage and the future Vault share its logical metadata and query model; the catalog does not impose Normal filenames or physical Directory layouts. Its headers remain Backend-private under server/include/storage/ in folio_backend, with namespace `folio::core::storage`. Domain Snapshots contain no index-specific fields.

Canonical Core metadata is locator-free. Private Storage uses Located<Metadata> to pair each metadata value with its relative physical locator. Record metadata includes its type, privacy, common properties, projected Root ownership, and complete created/modified TimestampContexts. Directory has its own name/kind fields and remains first-class Entry metadata. Logs retain title, Tags, and complete Log DateContext; Documents retain title, Tags, and optional Directory ID; Todos retain title, Tags, status, priority, optional DueDate, and optional Directory ID. Directory metadata retains its UUID, UTF-8 logical name and module kind; its private Located wrapper supplies the relative locator. Body and Checkbox content are excluded. Snapshot conversion copies metadata without I/O, generating IDs, or consulting a clock.

The catalog provides explicit insert, update, and remove operations with separate typed containers sharing one UUID identity namespace across Log, Document, Todo, and Directory. Duplicate insertion across any of these types fails; a locator never establishes identity. Directory references must exist in the correct module. Queries return copies and never consult the filesystem. Module-root listing returns root Records in `RootListing::records` and Directories in `RootListing::directories`, while a Directory listing includes only Records with that Directory ID; child Directories are listed separately by module. Record search spans Directory memberships unless explicitly constrained; its results remain Log/Document/Todo metadata. Direct Ownership relation indexes support Owner, Children, Ancestors and Descendants queries; they are derived from declarations and explicit Root metadata. Queries support indexed fields and deterministic sorting with UUID tie-breaking. Text matching folds ASCII case only; non-ASCII UTF-8 bytes are preserved and compared exactly without Unicode normalization or locale-dependent folding.

The internal interface is server/include/storage/metadata_catalog.hpp. `RecordMetadata` is a `std::variant<LogMetadata, DocumentMetadata, TodoMetadata>`; `record_type()` derives the RecordType from its alternative, preventing inconsistent type/payload pairs. `metadata_from()` overloads extract metadata and ownership declarations from each Snapshot without retaining bodies. `MetadataCatalog` owns `insert_record`, `update_record`, `remove_record`, corresponding Directory mutations, validated bulk `replace_metadata()`, whole-tree Ownership validation, immutable view acquisition and Index bookkeeping. `MetadataCatalogView` owns `find_record`, `contains_entry` across all four types, Directory reads, Owner/Children/Ancestor/Descendant queries, `list_root`, `list_directory`, `list_directories`, and `query`. Explicit Entry updates preserve the registered type but can replace stale projected fields, including creation context and privacy. Updating locator and Directory ID together is the catalog's relocation operation. Occupied locators are reported as metadata conflicts rather than establishing identity. Referenced Directories cannot be removed or moved to another module.

`RecordQuery` combines optional type, privacy, Directory membership, text/tag substring, created/modified timestamp ranges, Log-date range, and Todo status, priority, due-presence, due-kind, and due-range constraints. Constraints combine with AND. An absent membership constraint searches every Directory; an engaged empty optional selects roots, and an ID selects that Directory. Ranges are inclusive. Todo-specific constraints exclude other Entry types, and Log-date bounds exclude non-Logs. Due bounds match only the same Date/Datetime alternative; calendar dates and absolute timestamps are not implicitly converted using a timezone. Sorting supports UUID, type, created/modified time, title, Log date, due date, status, priority, and privacy. String sorting uses exact byte order; absent/inapplicable values remain last in both directions, and UUID ties remain ascending. Ascending due sorting puts calendar dates before datetimes. Root/Directory listings sort by UUID.

The implementation keeps typed Immer persistent maps keyed by UUID strings, with
boxed Log, Document, Todo and Directory metadata. One UUID namespace spans all four
collections. A derived locator-to-UUID map validates locator uniqueness without
scanning all primary Records. Persistent sets index Log/Document/Todo roots and
Directory members; owner and direct-children maps project the validated Ownership
tree. Primary metadata remains membership truth; Directory objects never duplicate
member lists. Insert, update and removal validate and publish
primary/derived changes together in one private candidate. Bulk `replace_metadata()` validates
Directories before Records in an isolated candidate; there is no unchecked import.
Nonempty Directories cannot be removed or changed to another kind.

Lookup uses Immer's persistent hash-based containers rather than STL ordered maps;
this contract makes no ordered-map O(log n) guarantee. Directory listing resolves
indexed members instead of scanning every Record; returned UUID order is explicitly
sorted. Filtering inspects selected collections and sorts the combined matches,
with O(k log k) sort comparisons for k results plus field comparisons and copying.
A supplied type restricts inspected collections; otherwise results merge globally.
No query reads files or has implicit current-module/UI state. Retained immutable
views and coordinated publication are detailed under [Catalog read views](#catalog-read-views).

Successful mutations that change indexed metadata set `unpersisted()` until `mark_persisted()` explicitly acknowledges a persisted snapshot. This flag describes changes not yet persisted to the Index, independently of catalog readiness, metadata staleness, and Git synchronization. Failed validation and read-only queries leave the flag unchanged. No persistence, scanning, repository callbacks, concurrency, or cache scheduler is provided by the catalog itself. Repository mutation coordination applies saved metadata only after persistence succeeds; a subsequent projection failure preserves authoritative data and requires explicit reconciliation.

### Binary metadata codec

The private server/include/storage/index_codec.hpp interface exposes `index_codec::encode_index(const MetadataCatalog&)` and `index_codec::decode_index(std::string_view)`. Results are variants containing bytes/a fresh MetadataCatalog or an `IndexCodecError` with a code, logical field path, and diagnostic. Encoding reads a stable catalog snapshot through existing copy-returning query/list APIs; no new mutable export interface is needed. The codec performs no filesystem I/O and does not change Entry formats.

The codec uses the existing official msgpack-cxx submodule, pinned at `e1b8bc889d0c16714fc9236af4b954cbfa182be4` from `msgpack/msgpack-c`. Its CMake target is linked privately to folio_backend, with Boost, dependency tests, examples, and documentation disabled. MessagePack types do not appear in public Core headers or the codec interface.

The version-1 wire representation is a single MessagePack map, with string keys and these fields:

| Record | Required fields | Optional fields (omitted when absent) |
| --- | --- | --- |
| Top level | `directories` (array), `entries` (array), `schema_version` (integer 1) | None |
| Record common | `created`, `id`, `modified`, `ownership`, `privacy`, `relative_path`, `read_only`, `root_owned`, `tags`, `title`, `type` | Type-specific below |
| Log | Common fields, `log_date` | None |
| Document | Common fields | `directory_id` |
| Todo | Common fields, `priority`, `status` | `directory_id`, `due_date` |
| Directory | `id`, `kind`, `name`, `relative_path`, `read_only` | None |
| TimestampContext | `nanoseconds`, `seconds`, `timezone` | `location` |
| DateContext | `date`, `timezone` | `location` |
| DueDate | `kind`, `value` | None |

UUIDs are lowercase canonical RFC-variant UUIDv4 strings. `type` is `Log`, `Document`, or `Todo`; Directory `kind` is `Document` or `Todo`; `privacy` is `Normal`, `Protected`, or `Hidden`; `status` is `Pending` or `Completed`; and `priority` is `None`, `Low`, `Medium`, or `High`. Tags are ordered UTF-8 string arrays. Titles, Directory names, timezones, and locations retain their exact UTF-8 bytes, including an explicitly present empty location. Todo notes/Checkboxes and Log/Document body content are never encoded as metadata. The Index also persists derived direct Ownership relations and Root projection.

Timestamp `seconds` is a signed 64-bit integer counting whole Unix seconds rounded toward negative infinity; `nanoseconds` is an integer in `[0, 999999999]`. For example, half a second before the epoch is seconds -1 and nanoseconds 500000000. Decoding rejects overflow or precision that the platform's `system_clock` cannot represent. Calendar dates are exact `YYYY-MM-DD` strings with valid dates and years 0000–9999, matching the existing text codec range. DueDate uses `kind = Date` with a DateContext `value`, or `kind = Datetime` with a TimestampContext `value`. No implicit timezone conversion occurs. Relative locators use UTF-8 `/` separators; absolute paths, drive prefixes, backslashes, NUL, empty components, and `.`/`..` components are rejected. Locators do not establish identity or imply filesystem access.

Encoding sorts Entries and Directories independently by canonical UUID and writes map fields in a fixed deterministic order. Tag order remains significant. Equivalent primary metadata produces identical bytes regardless of insertion or query sorting order. Derived membership lists are absent. Optional values use absent keys rather than `nil`; a present optional field must have its declared type. Unknown fields may be ignored only within resource limits and when they do not conflict with a known representation. All maps, including unknown nested maps, require unique UTF-8 string keys; known fields belonging to a different record alternative are rejected.

Safety limits are 64 MiB of encoded input/output, 100,000 combined Entry and Directory records, 100,000 elements per array (including tags), 64 pairs per map, nesting depth 16, and 8,000,000 total MessagePack objects. Individual string/binary/extension payloads cannot exceed the overall byte limit. These are cache resource bounds, not new Entry text restrictions; long titles remain supported within the aggregate byte budget. A bounded structural preflight checks lengths, depth, and total objects before msgpack-cxx allocates its decoded object tree. The decoder also rejects truncation, invalid markers, unexpected trailing bytes, unsupported versions, invalid UTF-8 in metadata, wrong/missing field types, invalid enums/dates/UUIDs, duplicate identities, and catalog integrity failures. MessagePack and allocation exceptions become explicit codec errors. The derived locator registry validates collisions without an all-primary-record scan; bulk construction validates one isolated candidate before publication. No unchecked import path is used.

Decoding never receives a mutable live catalog. It collects typed metadata and invokes `MetadataCatalog::replace_metadata()` on a temporary catalog, validating Directory records before Record membership; wire ordering does not determine whether a Directory reference resolves. Missing or wrong-kind references, duplicate identities, and occupied locators fail rather than being repaired. The existing catalog has no unchecked import or independent reference-verification API. Reverse Directory membership and root membership sets are reconstructed from primary records and are not serialized. Only a completely validated catalog is returned, marked persisted. Encoding and failed decoding leave existing catalog contents and unpersisted state unchanged. Callers must check the result before replacing their current catalog; encoding alone does not acknowledge persistence or clear unpersisted state.

### Persistent cache policy and reconstruction

Persistent indexes are rebuildable projections, rather than authoritative databases. Their potentially expensive rebuild cost warrants persistent State storage instead of disposable Cache. The Normal index is `<application.state>/index/normal.msgpack`, outside authoritative roots, and must not be committed or pushed to Git. The persistence lifecycle is strict: attempt to load the persisted index at most once at application startup, use the in-memory catalog for the entire session, and normally save the complete index during orderly shutdown when necessary. Saving once is a caller policy, not an enforced attempt limit. There are no index disk reads or writes during ordinary application operations. The internal coordinator guards repeated startup loading but permits repeated save calls; Backend lifecycle wiring and Backend Check/Scoped/Full Refresh APIs are implemented. Automatic navigation-triggered Checks and TUI Refresh controls remain deferred. Missing, unsupported, or corrupted indexes must never modify authoritative Entries. Ordinary listing, filtering, and metadata search use the loaded catalog without parsing Entry files again.

External editing, renaming, replacement or deletion of Entry files is permitted
as an exceptional workflow while the Backend is not running. Concurrent external
modification during a Backend session or Repository operation is unsupported;
Folio's Reservations and filesystem locks do not coordinate arbitrary external
writers. Out-of-session changes and abnormal termination may leave the persisted
Index stale. Folio deliberately avoids routine detection overhead: a successfully
decoded Index is accepted without full authoritative verification, and ordinary
Catalog queries perform no filesystem I/O. Explicit Full Refresh attempts
validated authoritative reconstruction when needed, but cannot repair arbitrary
invalid files or partial mutations. Known-locator reads still validate Entry
identity and report stale locators for explicit caller-directed discovery.
Check/Refresh can detect or reconcile changes that have already occurred; this
is not a guarantee of safe concurrent external editing.

**Implemented Backend contract / deferred UI:** navigation triggers a separate
generic Consistency Check after Browse/display. Normal counts direct filesystem entries without
classifying formal Entry files; Root overhead is 0 and user Directory overhead is
1 for `.folio-dir.toml`. The [4.3b plan](../development/plans/catalog-refresh.md)
owns count formulas, heuristic limitations, reservations, explicit Refresh and
scoped reconciliation. No watchers or periodic scans are introduced. Abandoned-session
detection uses the implemented Session Marker.

The Normal index is deliberately local-only: placing it under application.state rather than normal_root keeps this rebuildable cache out of the data tree synchronized to the Git remote. Its metadata is complete plaintext. Entry locators inside the index remain relative to the associated repository's data root, not to the index file's location.

### Catalog-centric persistence coordination

`MetadataCatalog` is the central in-memory metadata projection, with primary records, derived reverse membership, queries, and unpersisted state. Persisted Folio Entries remain authoritative, including Directory metadata files. The catalog performs no file I/O. `IndexCodec` independently converts primary metadata to/from MessagePack; decoding constructs a temporary complete catalog before publication and reconstructs membership from primary records.

The intended architecture is catalog-centric:

```text
                 Folio-managed operations
                           |
                           v
                    NormalRepository
                           |
                 Authoritative Entries
                           |
                   Successful write
                           |
                           v
                   MetadataCatalog
                  /        |         \
                 v         v          v
              Queries   IndexCodec   Rebuild(metadata)
                           |
                           v
                   CatalogCoordinator
                   |-- Startup load
                   |-- Explicit full Refresh
                   |-- Shutdown save
                   `-- Catalog consistency status
                           |
                           v
                   CatalogMaintenance
                   IndexCodec + Marker
                   Filesystem byte I/O
                           |
                           v
             state_root/index/normal.msgpack
```

This is a responsibility diagram, not a literal call sequence: the coordinator sequences maintenance and active Catalog changes; Backend CatalogMaintenance invokes IndexCodec and filesystem byte I/O. `Rebuild(metadata)` means reconstructing the catalog's derived structures from primary metadata, without filesystem I/O. Explicit full rebuild delegates authoritative reading to NormalRepository; Caller-supplied Repository callbacks apply saved metadata to the active Catalog. The coordinator tracks availability and known inconsistency separately from Index persistence state.

The Application owner owns MetadataCatalog, CatalogCoordinator, and NormalRepository as separate components. The internal `CatalogCoordinator(StoragePaths, MetadataCatalog&)` borrows that active Catalog and coordinates explicit startup loading and orderly shutdown saving. The Catalog must outlive the coordinator and use of its callbacks; declare the Catalog before the coordinator in the owning object. Its CatalogMaintenance member combines configured paths, IndexCodec, byte-oriented I/O and shared Persistence protocols. It does not write authoritative Entries, implement serialization, or perform filesystem discovery. `CatalogMaintenance::prepare_initialization()` owns Index/fallback selection and returns an isolated candidate. `CatalogCoordinator::initialize()` sequences that preparation with durable session establishment and publication. `shutdown_save()` and `finish_session()` enforce readiness and ordering while Maintenance performs Index encoding/writing/sync and Marker removal. `CatalogCoordinator::refresh_all()` coordinates Maintenance reconstruction with safe publication. Coordinator performs no filesystem or codec work. Independent operations need not go through Coordinator; use it when callers would otherwise need to enforce a complex cross-module contract. The owner accesses its Catalog directly, without a coordinator forwarding accessor; `status()` reports Unloaded, Ready, Unavailable, or Inconsistent. Inconsistent blocks Index persistence until a successful full Refresh establishes a complete reconciled Catalog. The coordinator is non-copyable and non-movable so session guards and self-capturing callbacks cannot be duplicated or invalidated. No I/O occurs in its constructor or destructor. Backend Application wiring is implemented; automatic TUI maintenance integration remains deferred.

`initialize()` reports an `InitializationOutcome`. Without a previous Session Marker, an absent `index_error` means the persisted Index was adopted; a present error records the missing, corrupt, unsupported-schema, or resource-limit reason that led to a successful authoritative rebuild. Excluded-object diagnostics from rebuilding are returned separately. Path and I/O errors do not trigger fallback. If reconstruction fails, its contextual error is returned and no incomplete candidate is published. Startup initialization shares the existing load-attempt guard, so it cannot reload an already initialized or explicitly rebuilt Catalog. A failed initialization remains distinguishable from an empty successful reconstruction by its result and Unavailable status.

A **full authoritative rebuild** replaces all primary metadata and reconstructs all derived membership. `refresh_all()` requests exactly this operation; it is not a partial refresh or a correction of a few Entries. **Targeted metadata corrections** instead use explicit record updates, such as correcting a discovered locator; they do not invoke a full rebuild. Both kinds of successful changes become unpersisted, which says nothing about whether authoritative Entry data was saved. Full Refresh failure preserves the previous Catalog, availability, and unpersisted state. A successful full Refresh is unpersisted even for empty or equivalent data, because it does not acknowledge the on-disk Index snapshot. No automatic refresh, repair, directory-navigation scan, or immediate Index save occurs.

The Normal index location is centralized as `<state_root>/index/normal.msgpack`, outside `normal_root`, `vault_root`, and `cache_root`. Locators in metadata remain relative to the repository data root. Root validation resolves configured roots and rejects overlaps; cache-path checks reject symbolic links at the index directory or target and non-regular destinations. A configured root may resolve through a symlink if it remains safely separate. The existing requirement to exclude concurrent external filesystem mutation still applies.

The coordinator permits at most one explicit startup load attempt, including a failed attempt. Shutdown saving has no attempt guard: a repeated call can skip a persisted catalog or retry a failed save. Startup reads the bounded payload through the filesystem byte reader and decodes it before assigning the complete persisted Catalog into the borrowed instance; the owner's Catalog object identity is preserved. Missing, corrupt, unsupported-schema, resource-limit, invalid-path, and I/O outcomes remain distinct. A failed load never establishes a valid catalog, and ordinary mutations cannot turn that failure into permission to overwrite the index. A successful explicit authoritative rebuild establishes Ready and leaves the Catalog unpersisted. It also prevents a later startup load from overwriting the rebuilt Catalog.

Shutdown skips I/O for an unchanged, successfully restored catalog. Otherwise it encodes the complete ready catalog before creating parents and invokes one existing atomic create or replace operation. Only complete persistence success acknowledges the catalog as persisted. Failed encoding, writing, syncing, or cleanup preserves unpersisted state and diagnostic context, including whether publication occurred. Repeated startup loading returns an explicit error without further index I/O. Saving leaves readiness unchanged: after success a repeated call skips the now-persisted catalog, while a failed save can be retried. Saving before a valid catalog is available returns an error without consuming a save allowance or preventing startup loading. Post-publication errors still require reconciliation according to the existing atomic-write contract before retrying.

Shared `lib/include/folio/io/filesystem.hpp` declares `folio::io::read_file(path, max_bytes)`; `lib/include/folio/persistence/persistence.hpp` declares Persistence-owned atomic create/replace protocols. The caller supplies the byte limit and confinement/symlink policy. I/O has no Index, Catalog, Entry or Vault concepts. Reads own opaque bytes in `std::string`, preserving embedded nulls; create/replace accept byte spans with string-view adapters. See the [I/O contract](io.md) for publication, durability and errors. CatalogMaintenance uses these shared operations without an independent binary-I/O module.

```text
startup -> one initialize() attempt -> filesystem reader -> IndexCodec
            valid Index -> adopt persisted Catalog, Ready; no authoritative scan
            missing/corrupt/unsupported/over-limit Index -> full authoritative rebuild
              success -> Ready, unpersisted; no immediate Index write
              failure -> Unavailable; no partial Catalog adoption
            path/I/O failure -> report error; no fallback scan
runtime -> in-memory Catalog queries and updates
        -> explicit full Refresh -> authoritative rebuild; no Index I/O
shutdown -> ready Catalog -> encode -> atomic create/replace -> mark persisted
                         unchanged restored Catalog -> skip I/O
```

Parent creation is a separate mutation: a later failure can leave empty state/index directories, and newly created ancestors have no stronger crash-durability guarantees than existing primitives. A post-publication failure can leave a visible new index with uncertain durability; no rollback is attempted. **TODO:** address parent creation and partial states with the future transaction/recovery design.

### Authoritative mutations and cached locators

NormalRepository is the mutation interface. Log, Document, and Todo create/update operations accept an optional per-call `MutationResultCallback<LogMetadata>`, `MutationResultCallback<DocumentMetadata>`, or `MutationResultCallback<TodoMetadata>`; Directory create/rename accepts `MutationResultCallback<DirectoryMetadata>`. `MutationNotification<Metadata>` is a variant of `reference_wrapper<const Metadata>` and `reference_wrapper<const RepositoryMutationError>`. Both payloads borrow existing objects without copying metadata, errors, or Snapshots. No callback is retained; payloads are valid only during invocation and must not be retained or used to re-enter Repository mutations.

```text
Caller -> NormalRepository validates and persists Entry/Directory
       -> project saved state + actual locator
       -> one typed callback(saved metadata)
       -> insert/update Catalog and membership; changes become unpersisted

Failure before callback invocation
       -> classify mutation failure
       -> same callback(failure)
       -> Coordinator marks Inconsistent if authoritative state may differ
```

Move's [Composite Command](../development/plans/domain-foundation-design.md#meaningful-composite-existing-record-move)
orders destination publication, source removal and Catalog synchronization under
one Reservation. Repository exposes native publication receipts and guarded removal/
synchronization capabilities; the coarse `move_document`/`move_todo` APIs are removed.
Successful publication/removal defer the success callback until synchronization;
each failed capability invokes its failure callback. No callback is retained between
calls. Scope abandonment notifies the same Coordinator before releasing protection.

Repository uses its existing Snapshot directly for projection; ordinary create/update do not return a complete Snapshot. Move publication receipts privately retain the saved Snapshot until synchronization, without copying it into public results. Empty callbacks skip projection and notifications entirely and provide no Catalog consistency guarantee. Metadata excludes Entry bodies, Todo notes, and Checkbox content. Directory metadata locators name the physical folder, not `.folio-dir.toml`. A successful no-op move still notifies the callback with authoritative metadata, allowing a stale record to be corrected. Identical Catalog updates preserve the current unpersisted state.

Ordinary Repository mutation results are `Result<std::monostate, RepositoryMutationError>`; Move destination publication returns `Result<PublishedRecord, RepositoryMutationError>`. Successful operations return `std::monostate`; mutation failures contain a `MutationFailureStage` and the original `RepositoryError` (`StorageError` or Persistence `FileError`) as `cause`. Read, discovery, scan, filesystem, and Catalog APIs retain their existing error types. The three mutation failure stages are:

- `BeforeAuthoritativeChange`: validation or persistence failed before changing an Entry. Empty root/module bootstrap folders do not represent Entries.
- `AuthoritativeStateMayHaveChanged`: publication or another partial mutation occurred, or an unexpected writer exception prevents certifying non-publication. This includes an incomplete UUID Directory folder, atomic post-publication durability/cleanup errors, and partial moves.
- `CatalogSynchronizationFailed`: authoritative data is available but metadata projection or the post-persistence callback failed, including synchronization after a successful no-op move.

Persistence failure invokes the failure alternative of the same callback, without projecting success metadata. After successful persistence, a callback that returns a typed `PostPersistFailure` retains that diagnostic with `replacement_completed = true`, the saved path, and an explicit saved-data/reconciliation message. An unexpected callback/projection exception is an implementation defect: it raises a fatal invariant boundary carrying the same persistence evidence rather than fabricating an ordinary operation result. Atomic post-publication errors retain their original code, path, message, and system error. Classification does not replace those diagnostics. No rollback or automatic scan occurs.

Repository does not know CatalogCoordinator or own a Catalog. CatalogCoordinator borrows the owner-supplied Catalog and constructs and stores eight typed callbacks once in its constructor: explicit creation and update callbacks for Log, Document, Todo, and Directory metadata. Creation callbacks call Catalog insertion; update callbacks call Catalog update and also serve moves and Directory renames. Each callback handles both notification alternatives: saved metadata applies a Catalog update, while a classified failure marks Inconsistent unless its stage is `BeforeAuthoritativeChange`. Catalog update errors/exceptions mark Inconsistent inside the Coordinator wrapper. Repository translates them into the classified mutation result while preserving saved data. No I/O occurs during callback construction.

The const-reference accessors are `log_creation_callback()`, `log_update_callback()`, `document_creation_callback()`, `document_update_callback()`, `todo_creation_callback()`, `todo_update_callback()`, `directory_creation_callback()`, and `directory_update_callback()`. Callers pass the corresponding stored callback directly to Repository. No callback is rebuilt or copied by these accessors or by Repository's callback parameter. Callbacks borrow the coordinator and update the same owner-supplied Catalog even after startup adoption or successful full Refresh; the coordinator must outlive their use and remains non-copyable/non-movable. Application-level callers still ensure the Catalog is Ready and matches the Repository's Normal root.

```cpp
MetadataCatalog catalog;
NormalRepository repository(paths.normal_root);
CatalogCoordinator coordinator(paths, catalog);
// Initialize before operations. Queries use catalog directly.
auto created = repository.create_document(
    snapshot, coordinator.document_creation_callback(), coordinator.creation_check());
auto result = repository.update_document(
    snapshot, relative_path, coordinator.document_update_callback());
// Handle result explicitly. Its error contains stage and the original cause.
```

For each operation with a nonempty callback, Repository invokes it at most once as saved metadata or a classified expected failure. Failure before invocation, including an exception during metadata projection, sends the failure alternative and then rethrows the unexpected implementation failure as fatal invariant evidence. If the callback returns an error while updating Catalog, the Coordinator wrapper marks Inconsistent immediately; Repository represents that expected `CatalogSynchronizationFailed`/`PostPersistFailure`. If the callback throws, it is not called recursively and the exception escapes as a fatal invariant carrying saved-data evidence. Errors or exceptions from failure notification cannot replace the original operation diagnostic. Failure handling changes neither Catalog metadata nor its unpersisted flag and performs no file I/O. Successful mutations never clear an existing inconsistency; `mark_needs_refresh()` remains private.

typed mutation Instructions supplies the matching Coordinator callback for each managed mutation and handles the returned result for reporting. There is no separate result-forwarding method, failure callback, or public consistency setter. Standalone Repository operations can omit callbacks, but do not synchronize Catalog automatically. An arbitrary callback must handle both alternatives and is responsible for its own side effects and consistency handling.

Repository uses an explicit result boundary for expected mutation failures and a separate fatal invariant boundary for unexpected exceptions. There is no destructor-based notification. Unexpected exceptions escape as `InvariantError` with the latest mutation stage/evidence attached; they are not translated into ordinary operational errors. `StorageError::replacement_completed` still means destination publication occurred, independently of crash durability or complete operation success; it is not expanded to describe an incomplete Directory folder. The mutation failure stage provides that Repository-level distinction. A failed move may leave two authoritative paths, or only the destination with uncertain source-removal durability. A partial move with duplicate UUIDs or an incomplete Directory may prevent full Refresh until a future recovery workflow or explicit external reconciliation resolves the authoritative conflict. Returning or notifying an error never rolls back files, runs Refresh, or accesses the persistent Index.

Inconsistent is separate from unpersisted: it blocks Index saving even if the old Catalog is marked persisted. Successful full Refresh restores Ready and leaves the reconciled Catalog
unpersisted. Failed Refresh preserves the previous Catalog contents, retained views
and unpersisted flag, but established authoritative divergence may mark Coordinator
Inconsistent; failure to inspect alone does not establish divergence. Targeted corrections do not automatically clear a previously flagged global inconsistency. Typed mutation Instructions own callback selection and Application error/result mapping; Repository retains persistence sequencing. Ordinary Catalog updates perform no filesystem I/O.

```text
Caller -> Repository(UUID, optional relative locator)
  locator supplied -> read exact file -> validate stored UUID
    match -> return Entry
    missing / different UUID -> StaleLocator -> caller decides discovery
  no locator -> explicit UUID discovery -> Entry + actual locator
                                        -> caller updates Catalog locator
```

No automatic discovery fallback is introduced. Unsafe paths, malformed documents, and other filesystem failures retain their own errors. Manual Refresh scans authoritative files, rather than reloading or immediately saving the persistent index. Application-level targeted correction policy remains deferred; generic Checks and explicit Scoped/Full Refresh are implemented. Unexpected termination may leave a stale projection or partially applied
authoritative changes. Entry files remain authoritative, subject to the documented
publication and durability limits; neither their authority nor detected Catalog
inconsistency establishes recoverability. Refresh reconstructs a projection from
valid authoritative data and does not guarantee repair of interrupted mutations.
Recoverability conditions remain part of the Recovery System design.

### Vault index synchronization policy

Vault has a different synchronization policy. Its planned complete encrypted private index and minimal plaintext public index are both intended to synchronize with Vault data to the Git remote. Synchronizing the private index avoids decrypting and parsing every Vault Entry merely to reconstruct metadata on another device; after unlocking, Folio can decrypt the private index instead. The public index must be available before Vault decryption so Folio can expose the permitted metadata while locked. It contains Entry UUID, type, safe relative locator, visibility/privacy, and a Log date only for Protected Logs; it must not disclose private titles, tags, timezones, locations, or logical Directories. Both Vault indexes remain auxiliary projections of authoritative Entry data. Their exact physical paths, encryption implementation, synchronization consistency handling, and rebuilding remain future work; the shared catalog does not enforce a locked-Vault visibility policy.

### Authoritative catalog reconstruction and future verification

`NormalRepository::scan()` returns `Result<NormalRepositoryScanResult, StorageError>` containing separate typed deques `logs`, `documents`, `todos`, and `directories` with actual relative locators, plus `ExcludedObject` path/message diagnostics. Each file is decoded into a temporary Snapshot and immediately projected through `metadata_from`; bodies, Todo notes, and Checkbox content are not retained in the scan result. Results are sorted by relative path for deterministic scanning. It reuses the existing codecs and repository loading checks, including Normal privacy, module placement, Directory identity/kind, and logical versus physical membership. Enumeration recognizes `.md` Logs/Documents and `.toml` Todos, reads `.folio-dir.toml` separately, and excludes reserved atomic temporary files. Existing Entry filenames need not match their stored UUID or creation timestamp. Unrelated objects may produce nonfatal diagnostics; they are never parsed as Entries. Enumeration does not repair, delete, or write any file. Unrecognized module-root folders are inspected only for immediate formal-file or Directory-metadata evidence: such evidence is an ambiguous unsupported layout and fails; otherwise a diagnostic is returned without recursive traversal. Subfolders inside a recognized user Directory are rejected. Directory metadata at a module root is rejected as misplaced.

Malformed recognized files, unsupported schemas, duplicate internal Entry or Directory UUIDs, missing Directory metadata/references, mismatched membership, unexpected nested Directories, unsafe managed symlinks, and filesystem failures prevent a complete successful result. No partial authoritative result is adopted. Missing module folders represent empty modules because repository creation bootstraps them lazily. An absent Normal root likewise represents empty storage; an invalid existing root is an error. Callers must exclude concurrent external filesystem changes during enumeration, as for other repository operations; enumeration is not a multi-file transaction.

`MetadataCatalog::replace_metadata` accepts complete typed primary Entry and Directory metadata, validates a temporary candidate using existing insertion and whole-tree Ownership rules, and adopts it only on success. Directories are inserted before Records, so input ordering cannot create unresolved references. Root, Directory membership and direct Ownership relation indexes are reconstructed rather than supplied as independent authority. Invalid Ownership rejects the whole candidate. Intrinsic replacement does not change Coordinator status; Maintenance reports established authoritative divergence to Coordinator. Failure preserves the active Catalog and its unpersisted state. Successful reconstruction sets `unpersisted()` even for an empty result, because authoritative reconstruction does not acknowledge a persisted Index snapshot. Normal queries and ordinary mutations do not invoke this operation or filesystem enumeration.

CatalogMaintenance::reconstruct_full() requests complete scan metadata from NormalRepository. Maintenance validates configured roots before scanning. It reserves exact capacities for the separate typed Catalog rebuild input vectors, then moves records from each typed deque into its corresponding vector in one pass. Entry types remain separate throughout bulk rebuilding. Deques avoid relocating previously collected records during append; the conversion requires temporary container storage but does not deep-copy metadata strings. Full scans are reserved for unavailable Indexes or explicitly requested Refresh; normal CRUD, queries, and navigation do not invoke them. Successful candidate preparation alone does not change coordinator readiness. Initialization or Full Refresh requests publication through Coordinator, establishing Ready only after the session boundary succeeds. Scan or Catalog validation failure preserves the active Catalog and its unpersisted flag; established authoritative divergence may mark Coordinator Inconsistent. Diagnostics are returned to the caller. Rebuilding neither reloads nor immediately saves the persistent Index. Backend Application wiring is implemented; targeted correction policy and automatic TUI navigation Checks remain deferred. Full reconstruction is separate from ordinary Repository-to-Catalog mutation coordination.

```text
Explicit full Refresh request
  -> CatalogMaintenance::refresh_full(coordinator)
       (also reached through Coordinator::refresh_all lifecycle adapter)
  -> CatalogMaintenance::reconstruct_full()
  -> NormalRepository::scan() -> typed metadata deques + diagnostics
  -> exactly reserved vectors, moving metadata
  -> MetadataCatalog::replace_metadata(logs, documents, todos, directories)
  -> CatalogCoordinator::publish_full_refresh(candidate)
       establish durable session if needed
       adopt validated state + Ready under publication mutex
       candidate remains unpersisted
  failure -> retain previous Catalog contents, views and unpersisted flag
             established authoritative divergence may mark Inconsistent
```

This path performs no Index I/O. Opening an Entry at a known locator remains a direct Repository operation; identity validation and `StaleLocator` handling follow the repository contract above. Public Consistency Check and unified Scoped/Full Refresh use the same CatalogMaintenance module; see [4.3b design and follow-ups](../development/plans/catalog-refresh.md#traceable-follow-ups). Checks do not promise full verification or constant-time enumeration.

## Write Safety, Transactions, and Trash

### Current single-file writes

The shared Persistence module exposes separate `create_file_atomic` and `replace_file_atomic` operations used by Storage. Both write opaque bytes, so Normal repositories can pass encoded plaintext and a future Vault repository can pass an already encrypted binary envelope through the same API. The atomic writer does not parse, encode, or encrypt the payload. Create never overwrites an existing path; replace requires an existing regular file. Callers must exclude external filesystem mutation during an operation. Folio writers acquire exclusive access to the parent directory (an advisory directory lock on POSIX, a named mutex keyed by directory identity on Windows); contention returns an error. Each operation owns at most one temporary pathname. A pending temporary file for the same destination returns `RecoveryRequired` before another is created and is left untouched, so retries do not accumulate multiple temporary files for an entry.

Temporary files are siblings named `.<destination-filename>.tmp-<random-uuid>`, for example `.2026-10-24_093015_47183823-2574-4bfd-b411-99ed177d3e43.md.tmp-550e8400-e29b-41d4-a716-446655440000`. The suffix uses a freshly generated UUIDv4. These names are staging artifacts and must not be treated as entry filenames.

On POSIX, the writer syncs the completed temporary file and then the parent directory before publication. Replace renames the temporary file over the destination and syncs the parent directory again. Rename consumes the temporary name; a later sync failure does not undo the rename. Create instead links the temporary file to the destination without overwriting, syncs the directory, removes the temporary link, and syncs the directory again. This creates only one temporary pathname.

Under the default Cleanup policy, a failed write, file sync, or publication attempt triggers removal of the operation's temporary file before returning. If the staging directory sync fails, the writer removes the temp and attempts to sync that removal; the destination is unchanged. If the publication directory sync fails after create, the writer removes the temporary link and attempts to sync that removal. A failed publication sync after replace leaves the new destination with no temporary name because rename consumed it. Cleanup can also fail, in which case a temporary file may remain and requires recovery. Crashes can leave temporary files as well. Journal Open explicitly selects Preserve-on-failure staging so possibly established intent survives until Journal-owned reconciliation; this does not change default Entry/configuration behavior.

`persistence::FileError::replacement_completed` is true after either create or replace publishes, even if a later sync or cleanup fails. A publication sync failure reports uncertain crash durability, not a rollback. Callers must reconcile such failures before further writes; [Move Recovery](../architecture/recovery/record-move.md) now provides its operation-specific validated reconciliation; [Save/Create Recovery](../architecture/recovery/record-write.md) adds its protected-envelope and owned-stage protocol; general Entry reconciliation remains deferred. Failed cleanup sync after create means publication was synced but temporary-link removal was not confirmed durable. These checks do not guarantee recovery from arbitrary filesystem or hardware failures.

### Planned transactions

Use the existing atomic operations for individual-file writes with their documented
preconditions and durability limits. The [Recovery System](../architecture/recovery/README.md)
is contract-driven and system-wide; Repository supplies authoritative persistence,
not the complete Recovery architecture. RC-based design will establish what
information and mechanisms each operation requires.

**Provisional retained requirement:** for future cross-Normal/Vault operations,
both sides durably prepare required recovery information before dependent data
modification. This awaits review under the
[Reliability Contract Model](../architecture/recovery/reliability-contracts.md); it is not a
finalized RC. Necessity, applicability conditions and precise semantics remain open.

**Prior mechanism proposals, subject to reconsideration:** expand every batch into
a complete plan, use separate Normal/Vault journals with a shared transaction ID,
and record completed sub-operations. The rationale was to retain correlated intent
and progress on both sides before an interruption could leave partial application,
so later reconciliation would not lose the relationship between effects. That
rationale is retained without selecting universal complete planning, a journal
layout, transaction identity scheme or recovery policy. No durable Batch engine is
implemented.

Required durable recovery information belongs in persistent State, outside Cache,
and is distinct from any future Audit Log. Any applicable journal must respect
that boundary. Trash remains one logical feature with separate Normal/Vault
physical storage; Vault Trash and Vault-sensitive recovery information remain encrypted.

## Core Model Implications

### Primary Entry Models

Log, Document, Todo, and Directory are Folio's four first-class Entry models. Each owns its own identity and domain data. Log, Document and Todo compose common Record properties. Directory currently has an ID, kind, and name, without body content, privacy, or timestamps. Privacy levels are `Normal`, `Protected`, and `Hidden`; ordinary post-creation privacy mutation is not exposed. A future shared Tag rename/delete operation would need to update Log, Document and Todo references; it is not implemented.

### Organization and Embedded Data

Directory is an organizational Entry with an explicit Document or Todo kind, referenced optionally by Document/Todo Entries of that module. It has no Log association, parent pointer, or parent ID; nested Directories are not supported. Filesystem layout and `.folio-dir.toml` handling belong to storage code. Checkboxes are part of Todo and are not independently indexed or persisted.

### Snapshot, Restore, and Codec Support

Typed in-memory snapshots and static restore factories are available for Log, Document, Todo, and Directory. Snapshots preserve IDs and stored state and do not contain schema versions or Revision tokens. The in-memory v1 codecs map common value types plus Todo and Directory snapshots to TOML, and Log and Document snapshots to Markdown with TOML front matter; they do not perform file I/O or encryption. All four domain classes remain independent; Records compose common properties without a common Entry base class. Storage, Vault, and sync behavior must not be placed in TUI components.

## Git Boundaries

Use one Git repository with separate Normal and Vault branches checked out through Git worktrees. Vault history compaction and cross-device semantic merge belong to a later Sync subsystem; this phase does not specify or implement those algorithms.

## Current Core and Storage boundaries

Public headers under lib/include/folio/core/ describe the in-memory models. Current
boundaries and limitations are:

- `types.hpp` now defines `Privacy { Normal, Protected, Hidden }`, matching the design.
- `Document` and `Todo` store optional Directory IDs; `Log` has no Directory field. Directory remains an in-memory logical model with no filesystem access or physical path mapping in Core; its v1 TOML metadata codec is in-memory only.
- Time data is represented by `TimestampContext` and `DateContext`; the in-memory codec serializes them as RFC 3339 UTC timestamp strings and `YYYY-MM-DD` date strings, with timezone and optional location stored separately.
- `Log`, `Document`, `Todo`, and `Directory` expose typed in-memory snapshots, static restore factories, and v1 in-memory codecs. Log, Document and Todo compose `RecordProperties`; Privacy remains immutable after construction.
- The private Storage subsystem in folio_backend provides Repository path/layout validation, Normal Entry naming and persistence, reusing shared Persistence atomic persistence protocols. Storage declarations live under server/include/storage/ with implementations in server/src/storage/, outside the public Core API. It does not load configuration, create Vault storage, or provide journals, migrations, or automated filesystem reconciliation. Binary index encoding and explicit Catalog lifecycle persistence are available internally. Its in-memory Metadata Catalog is a separate projection; explicit full rebuild is coordinated through CatalogMaintenance/NormalRepository, with ordinary mutation coordination supported by optional metadata callbacks on Repository operations. `Checkbox` values are embedded in `Todo`.
- `Tag` is a value type shared by Log, Document and Todo, but there is no tag rename/delete operation that updates those references.
- `DateContext` includes a calendar date, timezone, and optional location; `TimestampContext` includes an absolute timestamp, timezone, and optional location. Privacy rules for these fields in indexes and public metadata remain defined by the Vault/index design.

## Open and deferred persistence decisions

Normal Storage milestones are implemented. These remaining decisions concern
future public integration, reconciliation, migration and Vault/Recovery work; they
are not prerequisites retroactively blocking existing formats:

- Explicit authoritative enumeration, atomic in-memory Catalog reconstruction, and Backend Scoped/Full Refresh are available. Startup initialization with authoritative fallback and Backend lifecycle wiring are implemented. Targeted correction policy, automatic TUI navigation Checks and user-facing Refresh controls remain deferred.
- Entry compatibility and Migration follow-ups are tracked in [ENTRY-COMPAT / ENTRY-MIG](#compatibility-follow-up-work); do not infer safe editing from successful decoding.
- Future Vault directory representation and any new locator rules; current Normal layout and safe-relative-locator checks are implemented.
- How invalid or duplicate Directory metadata is reconciled during filesystem scanning.
- Recovery information representation (including whether and how to journal), sub-operation states, recovery decision rules, and platform-specific durability guarantees for atomic replacement; see the [Recovery System](../architecture/recovery/README.md).
- What conditions trigger consistency checks and how callers observe/resolve the explicit recovery state.
- The complete public-index visibility vocabulary and rules for each privacy level, including Hidden entries and locked/unlocked views.
- Supported Migration source schemas and conversion policy remain open under ENTRY-MIG-01.

The exact cryptographic parameters, master-key lifecycle, Vault history handling, and cross-device merge remain deferred designs; they are not assumptions of the implemented Normal Storage contract.

## Catalog-centric flows — Implemented internal capabilities

```text
Backend owner / standalone internal caller
    → NormalRepository: validate and persist authoritative Entry
    → typed MutationResultCallback: saved metadata + actual locator
    → MetadataCatalog: explicit insert/update + derived membership
    → unpersisted = true

Catalog query → memory only
CatalogCoordinator → CatalogMaintenance → IndexCodec / I/O → application.state/index/normal.msgpack
Full Refresh → CatalogMaintenance → Repository.scan → typed metadata
             → MetadataCatalog.replace_metadata → Coordinator publication
```

The owner must supply matching callbacks; standalone Repository use does not synchronize Catalog. Managed creation additionally supplies `creation_check()` to check all four Catalog identity maps before publication. It reserves no ID; DF enforces a temporary one-writer dispatch restriction through RequestCoordinator. Without that check, standalone creation retains global on-disk uniqueness discovery. Omitted Record locators intentionally request UUID discovery. Known locator operations never silently rediscover after StaleLocator. Directory load/rename use kind/UUID-derived paths directly.

Publication followed by failure is not rollback. Typed failure notifications distinguish BeforeAuthoritativeChange, AuthoritativeStateMayHaveChanged, and CatalogSynchronizationFailed. Coordinator callbacks mark Inconsistent for the latter two; original diagnostics survive. No automatic scan, rollback, or Index I/O follows. Optional/custom callbacks cannot certify consistency by themselves.

`unpersisted` means projected metadata differs from its last acknowledged Index snapshot, not that Entries are unsaved. Inserts, changed updates/relocations, removals, and successful full rebuilds set it. Identical updates and queries do not. `CatalogStatus::Inconsistent` independently blocks Index saving. Full Refresh succeeds atomically and restores Ready; failed Refresh preserves contents and persistence state; established authoritative divergence may mark Inconsistent.

Current initialize checks the durable State Session Marker first. A previous Marker bypasses Index loading and forces authoritative rebuilding. Without a Marker it attempts the Index once; missing/corrupt/unsupported/over-limit caches trigger reconstruction, while other I/O/path failures are reported. Valid Index startup performs no authoritative verification. Rebuild never immediately saves. shutdown_save acknowledges persistence only after successful atomic writing; repeated calls/retries are permitted. Once at orderly shutdown is caller policy, with explicit error handling, not destructor work or a once-only guard.

Current MessagePack schema is version 1. Its historical `entries` array contains Records, and `directories` contains Directory metadata; terminology alignment does not rename wire keys or require a schema bump. It stores primary typed metadata, including Root status and parsed ownership declarations; decoding reconstructs and validates derived relation projections. It does not store Markdown bodies, Todo notes, or Checkbox content. Decoding validates a temporary Catalog and returns it marked persisted. Encoding is read-only and does not acknowledge a successful disk save. Detailed field representations and resource limits remain in [Storage's binary metadata codec section](#binary-metadata-codec).

Snapshot-to-metadata coverage guards in [metadata tests](../../tests/storage/metadata_catalog_test.cpp) intentionally require explicit user approval before changing their field classifications. A requested model change alone is not permission to weaken the guards.

## Performance and future boundaries

**Implemented:** ordinary supplied-locator operations avoid global discovery; queries are memory-only; full scan detects malformed formal data and duplicate UUIDs across all four types. Tests cover these contracts in [Storage tests](../../tests/storage). Atomic writes can leave partial multi-file operations requiring reconciliation.

**Decided/Planned:** full scans are reserved for startup fallback, previous Session Marker recovery, and explicit Full Refresh. Explicit targeted discovery and standalone creation discovery remain deliberate API choices. Approved navigation-triggered Checks count direct entries without classifying them; equal counts are a heuristic, never proof. See the [4.3b design](../development/plans/catalog-refresh.md#consistency-check-and-navigation). No watchers, hashes, or periodic verification are required for uncommon external edits.

**Implemented:** Backend owns Catalog, Coordinator and Repository instances; Frontends use the public connection API over IPC. Storage stays private. State Index placement, Session Marker, ownership and Backend lifecycle integration are implemented. Browser query access and invalidation are implemented; CLI operations, Record editing, maintenance controls and bounded reconnection remain deferred. Follow the [current status](../development/status.md) and [roadmap](../development/roadmap.md), not speculative APIs.
## Effective storage paths — Implemented

Internal `StoragePaths` separates configurable `normal_root` and `vault_root` from an `ApplicationPaths application` value containing `config`, `data`, `state`, `cache`, `logs`, and optional `runtime`. Internal callers supply these effective absolute paths; tests inject temporary locations. Application bootstrap resolves platform defaults and loads validated optional configuration overrides. See [Configuration](configuration.md) for the implemented Phase 4.1c contract; tests inject temporary paths.

`validate_storage_paths()` creates nothing, checks required absolute paths and existing directory types, and resolves existing filesystem aliases for overlap checks. Normal and Vault must be disjoint from each other and application support directories. Data may be their strict ancestor, allowing the default authoritative roots beneath Data. Application categories may share a location or nest beneath a common parent; this permits native platform layouts without prescribing one. Path validation does not establish ownership, permissions, or a secure IPC location; the implemented ownership/IPC setup establishes its own access and endpoint constraints. Cache and runtime must not be used to store durable recovery data.

The Normal Index uses `<application.state>/index/normal.msgpack`. Former Cache indexes are ignored, without reading, migrating, or deleting them. Missing Index triggers authoritative rebuilding; saving occurs only on an explicit shutdown save when required, never immediately after rebuilding. Index parents are created only during save. Durable Session Marker is implemented in Phase 3.4.3 and Backend lifecycle in 4.1b. Platform resolution and Configuration loading are implemented through 4.1c. Missing configuration is atomically created from the factory template; existing files are not automatically rewritten.

## Session lifecycle — Implemented internal support

The centralized Marker location is `<application.state>/session.marker`, a regular
file whose presence alone is significant; no payload schema or PID check exists.
It must be outside Cache and Runtime (shared durable application parents remain
valid). State and Marker symlinks/unsafe file types are rejected. Startup does
not delete or replace a previous Marker. A validated candidate Catalog is adopted
only after Marker establishment succeeds. `InitializationOutcome` distinguishes
previous-session recovery from a rejected Index through
`previous_session_incomplete` and `index_error` respectively.

The Backend acquires an exclusive OS lock **before** `initialize()`,
accepts work only after success, stops admissions and finishes accepted work, then calls
`finish_session()` with explicit error handling/retry before releasing the lock.
OS ownership and its integration with Catalog startup/finalization and Backend connections are implemented. See the [lifecycle call flow](backend-lifecycle.md#backend-lifecycle-call-flow--implemented).

`finish_session()` calls retryable `shutdown_save()` when necessary, checks that
a regular persisted Index exists, synchronizes the Index and its parent links,
and only then removes the Marker and synchronizes State. An unchanged Index is
not rewritten. Missing Index during an otherwise clean session prevents successful
finalization: retain the Marker and use explicit Refresh/retry or report failure.
`shutdown_save()` alone leaves the Marker in place; it is a lower-level save
checkpoint, not a clean-session certificate. No destructor saves or removes it.

Successful finalization sets `CatalogStatus::Stopped`; no more authoritative
operations are allowed. Failed saving or Inconsistent/Unavailable Catalog state
cannot authorize cleanup. If unlink succeeds but its directory sync fails, the
Index is already safe; return the original error, disable managed work, and allow
a cleanup retry (which syncs State even if the Marker is now absent). Alternatively,
a successful explicit Refresh reestablishes the Marker before restoring Ready.
A failed Refresh preserves previous Catalog contents, retained views and the
unpersisted flag; established authoritative divergence may mark Coordinator
Inconsistent. It does not certify a clean session or clear an existing
inconsistency. Runtime Refresh and CRUD do not rewrite the Marker or access the
Index, except for the Marker reestablishment required above.

### Durability scope

POSIX helpers use no-follow path checks, file fsync and parent-directory fsync.
New directory links, including Cache/State ancestors, are synced before lifecycle
success; existing links are synced again on retry. Index publication reuses
the existing atomic primitives. Presence-only Marker creation uses exclusive
empty-file creation and file/parent sync, avoiding staged payloads or orphan
temporary files; sync failure retains the published Marker conservatively. These are filesystem-contract guarantees, not universal
power-loss guarantees: macOS uses fsync, not F_FULLFSYNC, and device caches and
filesystem support still matter ([Apple fsync documentation](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man2/fsync.2.html)).

Windows uses Unicode paths, file flushing and the existing atomic publication
primitive. File contents use [FlushFileBuffers](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-flushfilebuffers);
publication uses [MoveFileExW](https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-movefileexw)
with WRITE_THROUGH. Directory creation and DeleteFileW cleanup have no explicit
parent-directory flush in this implementation, so Windows power-loss ordering is
weaker than the POSIX contract. Process-abandonment recovery remains supported.
Windows/Linux execution and actual power-loss tests require platform validation.
The Marker does not repair partially completed authoritative multi-file operations;
scan conflicts remain errors for later Recovery design.


## Catalog read views

MetadataCatalog stores an immutable state containing all typed metadata maps and
membership indexes. Immer persistent maps/sets share unchanged structure; boxed
metadata shares strings, tags and locators across versions. Each successful change
builds a private candidate and publishes all affected indexes together. Invalid
candidates and exceptions retain the previous state; identical updates do not publish.

`read_view()` retains a state independently of the Catalog lifetime. Lookup, listing
and query methods belong to the view; MetadataCatalog exposes mutation, view
acquisition and Index bookkeeping rather than duplicate read wrappers. Queries and
listings return owned results; UUID listing order and query sorting remain explicit.
Root Browse and Index encoding use one view across their related reads. Index schema
and Repository/Coordinator callbacks are unchanged. Index-dirty bookkeeping remains
Catalog-owned and separate from retained views.

One Mutation worker owns ordinary Catalog writes. Maintenance excludes Mutations
while capturing/reconciling state. Concurrent capture uses
`CatalogCoordinator::read_state()`, which synchronizes readiness and immutable-root
capture with managed callbacks and maintenance publication under one short mutex.
Startup and Index finalization require drained execution; explicit Refresh can
coexist with immutable Access, without background Index saving. Old views are
valid metadata snapshots, not proof that their filesystem locators remain current.
Long readers retain old structural branches until their views are released.

### How a metadata change is published

Example: change Document X's title from `Old` to `New`. These diagrams describe
in-memory Catalog publication, not authoritative-file persistence.

**1. Current state.** Catalog and an existing MetadataCatalogView retain the same
immutable State A.

```text
Catalog.state_ --+
                 +--> State A --> Document map --> Box X: "Old"
Existing view ---+
```

**2. Private candidate.** `change()` constructs State B by copying the small
persistent-container root handles. It does not copy all metadata or map nodes.
B is not yet visible through the Catalog or its existing views.

```text
Catalog.state_ --> State A -+
                            |
                            +--> Shared Document map --> Box X: "Old"
                            |
Private candidate State B --+
```

**3. Change only the candidate.** The operation-specific helper validates the
metadata, then updates B's persistent containers. Immer copies the affected map
paths and creates a new metadata box for X; unrelated branches/values remain
shared. A's maps and values are untouched.

```text
State A --> Map root A --> Box X: "Old"
                 |
                 +----+
                      |
                      +--> Shared unchanged branches / values
                      |
                 +----+
                 |
State B --> Map root B --> Box X: "New"
```

If membership changes, the corresponding membership indexes are also updated in
B before publication. All affected indexes belong to the same candidate state.

**4. Publish or discard.** A successful, non-identical change replaces the
Catalog's state pointer with B and marks the Index projection dirty. Existing
views retain A; views acquired afterward retain B.

```text
Existing view ------> State A --> X: "Old"

Catalog.state_ --+
                 +--> State B --> X: "New"
New view --------+
```

On validation failure or an exception, B is discarded and Catalog continues to
retain A. An identical update also leaves the current state and dirty flag
unchanged. No rollback of A is needed: A was never modified. Shared ownership
releases old states and their unshared data after their last owners disappear.

## Application maintenance publication

[Consistency Check and Refresh](../development/plans/catalog-refresh.md) are
implemented through private `CatalogMaintenance` and `CatalogCoordinator`. NormalRepository exposes scoped
scanning and raw direct-entry counts. Reconciliation builds a separate complete
candidate; the Coordinator publication mutex protects adoption/status capture,
not filesystem scanning. Refresh excludes Mutations while immutable Access views
remain valid. Scoped publication retains global readiness; Full rebuild may
restore Ready. Neither maintenance operation repairs Entry files or certifies an
uncertain authoritative Mutation, and Refresh does not itself persist the Index
or clear the Session Marker.

### Catalog construction and locator uniqueness

Catalog state maintains a derived locator-to-UUID lookup alongside its primary and
membership indices. Insert, update and removal maintain it within the same private
candidate/publication boundary. UUID and locator uniqueness are both validated;
ordinary writes do not scan all existing Records for locator collisions.
Index decoding and full reconstruction use the bulk `MetadataCatalog::replace_metadata()`
path: one isolated State is populated and validated before replacing the destination.
Failures preserve the previous Catalog and its retained immutable views. The locator
lookup is reconstructed in memory and adds no persisted Index fields.

## Ownership projection and maintenance boundary

The [ownership specification](../domain/ownership.md#ownership-authority) owns
business authority and structural invariants. DF implements Ownership projection
while Catalog remains derived: index direct
Owner/Child relations to support Owner, Children, Ancestors and Descendants queries.
Traversal-derived information need not be fully materialized. Preserve immutable
views and coordinated publication; future ordinary Refs/Backlinks may reuse suitable
relation indexing without prematurely requiring a general graph engine.

Catalog owns in-memory validation/construction of its projection, not file loading,
Folio parsing, Build/Rebuild workflows or maintenance orchestration. The shared
Semantic Parser recognizes declarations; Repository reads authoritative files;
CatalogMaintenance handles applicable construction and maintenance workflows; and
CatalogCoordinator manages session/readiness and safe publication. Shared Ownership
validation is reused across maintenance and operations.
The existing `MetadataCatalog::replace_metadata()` is an in-memory bulk-construction primitive,
not repository discovery or the owner of reconstruction orchestration.
`CatalogMaintenance::reconstruct_full()` returns an isolated validated candidate;
`prepare_initialization()` selects Index loading or authoritative fallback.
`refresh_full()` orchestrates reconstruction, divergence reporting and publication.
Coordinator's `refresh_all()` is a lifecycle-facing compatibility adapter to that
workflow; its publication methods alone synchronize active adoption and readiness.
Candidate preparation never establishes a session or publishes active state.

`CatalogStatus::Inconsistent` continues to mean possible disagreement between
authoritative data and its projection, including persistence completing without
successful Catalog synchronization. An isolated Domain Ownership validation error
or rejection of an in-memory candidate does not itself change Coordinator status.
`replace_metadata()` rejects invalid Ownership atomically; candidate preparation
neither publishes data nor changes readiness. With no usable startup candidate,
initialization fails without establishing a writable Ready session.

During Full Refresh, Maintenance forwards authoritative scan/validation failures
to `CatalogCoordinator::authoritative_divergence()`. For an active Ready session,
classified divergence evidence, including `InvalidMetadata` from an invalid
authoritative Ownership tree, marks the existing Inconsistent status. This does
not require publishing the rejected candidate: previous Catalog contents,
retained views and the unpersisted flag survive. Failure to inspect alone, such
as an unclassified I/O error, does not establish divergence or independently
change status. No additional local/global inconsistency state is introduced.

Inconsistent blocks new ordinary write grants and Index saving. A retained valid
view does not certify agreement with current authoritative files or continuing
write safety. Successful Full Refresh can restore Ready after valid authoritative
reconstruction; neither dropping invalid Records nor promoting them to Root is a
permitted repair. Other authoritative-data failures require handling in their
concrete operation, Recovery or sync design.

### Structured Ownership diagnostics

Reconstruction retains bounded structural Ownership issues with the Record UUID,
optional target, Body/Notes field and applicable byte range. Maintenance preserves
this context in Application results and IPC. The validator and result/wire boundary
retain at most 128 structural diagnostics; an invalid candidate remains rejected.
These values contain no Entry bodies or physical locators. Parser syntax diagnostics
continue to use the separate source-aware `ContentDiagnostic`.

## Record Move protected continuation

[Move Recovery](../architecture/recovery/record-move.md) adds `describe_move` and
`continue_move_destination` alongside the granular native capabilities. Continuation
validates exact persisted identity/placement/content/Revision/Ownership context and
independent durability before constructing a new Repository-bound receipt. Its
private assessment scan can omit only an independently validated redundant source;
ordinary scans still reject duplicate identities. The business Composite owns
Journal protection, source-removal/projection ordering and legitimate closure;
Repository does not become a workflow engine. Unassociated staging remains protected.
