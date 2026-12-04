#pragma once

#include "folio/core/directory.hpp"
#include "folio/core/log.hpp"
#include "folio/core/document.hpp"
#include "folio/core/todo.hpp"
#include "storage/common.hpp"
#include "storage/metadata_catalog.hpp"

#include <deque>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace folio::core::storage {

// A filesystem object excluded from the scan, with its relative path and reason.
// Reserved atomic temporary files are omitted without producing this report.
struct ExcludedObject {
  std::filesystem::path path;
  std::string message;
};
struct NormalRepositoryScanResult {
  std::deque<LogMetadata> logs;
  std::deque<DocumentMetadata> documents;
  std::deque<TodoMetadata> todos;
  std::deque<DirectoryMetadata> directories;
  std::vector<ExcludedObject> diagnostics;
};

// Mutation classification is independent of the underlying diagnostic. A failed
// operation may have published data without establishing crash durability.
enum class MutationFailureStage {
  BeforeAuthoritativeChange,
  AuthoritativeStateMayHaveChanged,
  CatalogSynchronizationFailed
};

enum class PersistenceObservation {
  NotAttempted,
  NotCompleted,
  Published,
  DurabilityConfirmed,
  Unknown
};
struct RepositoryMutationEvidence {
  PersistenceObservation write = PersistenceObservation::NotAttempted;
  PersistenceObservation destination = PersistenceObservation::NotAttempted;
  PersistenceObservation source_removal = PersistenceObservation::NotAttempted;
};
struct RepositoryMutationError {
  MutationFailureStage stage;
  RepositoryError cause;
  RepositoryMutationEvidence evidence;
};

// Borrowed payloads are valid only during synchronous invocation. Each ordinary
// mutation invokes a nonempty callback once: saved metadata or a classified failure.
// Move publication/removal notify failures only; synchronization notifies success.
// Projection errors notify failure; callback errors are never notified recursively.
template <class Metadata>
using MutationNotification = std::variant<std::reference_wrapper<const Metadata>,
                                          std::reference_wrapper<const RepositoryMutationError>>;

template <class Metadata>
using MutationResultCallback = std::function<::folio::core::Result<std::monostate, StorageError>(
    const MutationNotification<Metadata>&)>;

// Checks UUID availability before creation. A managed caller supplies a Catalog
// check_creation plus the matching mutation callback, under single-writer execution.
// Without check_creation, creation retains filesystem-wide standalone uniqueness checks.
using CreationCheck =
    std::function<::folio::core::Result<std::monostate, StorageError>(const core::Id&)>;

// Canonical Normal Record filename; existing locators may use other filenames.
[[nodiscard]] ::folio::core::Result<std::string, StorageError>
normal_record_filename(RecordType type, const core::Id& id, core::Timestamp created);

// Synchronous plaintext persistence. The root is supplied by the caller.
// Managed operations must supply the matching Coordinator callback. Repository
// stores no callback; an empty callback skips projection and consistency handling.
// Callbacks must not retain borrowed payloads or re-enter this Repository.
// Entry locators returned here are relative to normal_root. The caller must
// exclude external filesystem mutation during an operation, as required by
// the single-file atomic writer. Stored UUIDs are authoritative for entries;
// existing entry filenames may differ from generated canonical names, while
// Logs/Documents require .md and Todos require .toml. Generated atomic temporary
// names lack those extensions, and .folio-dir.toml is Directory metadata.
class NormalRepository {
public:
  explicit NormalRepository(std::filesystem::path normal_root);

  /// Business-owned continuation context. Payload bytes live independently of
  /// Journal Event limits. A base identifies Record Save; no base identifies Create.
  /// directory selects logical Directory Create, with type identifying its module.
  struct WriteInformation {
    core::Id id;
    RecordType type;
    std::filesystem::path path;
    std::optional<application::Revision> base;
    application::Revision intended;
    std::optional<core::Id> owner;
    core::Id artifact;
    bool directory = false;
  };
  /// Invoked only after native validation, before authoritative publication.
  /// Returns the durably associated staging identity, or refuses all effects.
  using WriteProtection =
      std::function<StorageResult<core::Id>(WriteInformation, std::string_view)>;
  /// Continue only a protected Directory Create; never adopt a bare UUID folder.
  /// Exclusive execution and original authorization are caller preconditions.
  /// The allocation must have been absent before durable protection, and bytes
  /// independently preserved/reconfirmed. No Catalog or Session is required;
  /// caller reconciles projection before explicitly closing the responsibility.
  [[nodiscard]] StorageResult<std::monostate>
  continue_directory_create(const WriteInformation& information, std::string_view bytes,
                            RepositoryMutationEvidence* observations = nullptr);
  /// Read only the exact intended authoritative Entry representation and confirm its
  /// file/namespace durability. Supports continuation after redundant payload
  /// retirement; never returns a mismatching base or grants publication authority.
  [[nodiscard]] StorageResult<std::string>
  read_intended_entry(const WriteInformation& information) const;
  /// Exclusive Recovery execution; validates the actual graph and exact base,
  /// retains conflicts, confirms durability and never relies on old runtime receipts.
  /// Caller supplies originally authorized context and independently synchronized
  /// protected payload bytes; discovery alone grants no mutation authority.
  [[nodiscard]] StorageResult<std::monostate>
  continue_record_write(const WriteInformation& information, std::string_view bytes,
                        RepositoryMutationEvidence* observations = nullptr);

  [[nodiscard]] ::folio::core::Result<std::monostate, RepositoryMutationError>
  create_log(const core::Log::Snapshot& snapshot,
             const MutationResultCallback<LogMetadata>& on_result = {},
             const CreationCheck& check_creation = {}, const WriteProtection& protection = {});
  [[nodiscard]] ::folio::core::Result<std::monostate, RepositoryMutationError>
  create_document(const core::Document::Snapshot& snapshot,
                  const MutationResultCallback<DocumentMetadata>& on_result = {},
                  const CreationCheck& check_creation = {}, const WriteProtection& protection = {});
  [[nodiscard]] ::folio::core::Result<std::monostate, RepositoryMutationError>
  create_todo(const core::Todo::Snapshot& snapshot,
              const MutationResultCallback<TodoMetadata>& on_result = {},
              const CreationCheck& check_creation = {}, const WriteProtection& protection = {});

  // A supplied locator is read directly, without discovery or fallback.
  // It must still contain the requested stored UUID.
  [[nodiscard]] StorageResult<core::Log::Snapshot>
  load_log(const core::Id& id, std::optional<std::filesystem::path> relative_path = std::nullopt,
           application::Revision* revision = nullptr) const;
  [[nodiscard]] StorageResult<core::Document::Snapshot>
  load_document(const core::Id& id,
                std::optional<std::filesystem::path> relative_path = std::nullopt,
                application::Revision* revision = nullptr) const;
  [[nodiscard]] StorageResult<core::Todo::Snapshot>
  load_todo(const core::Id& id, std::optional<std::filesystem::path> relative_path = std::nullopt,
            application::Revision* revision = nullptr) const;

  /// Replaces the complete serialized Snapshot at the current authoritative path.
  /// Reads and validates existing identity/membership first; changing membership
  /// requires Move. Readable unknown fields reject rewriting before persistence.
  /// A supplied stale locator never triggers fallback discovery.
  /// Use the matching Coordinator callback in managed Backend execution.
  [[nodiscard]] ::folio::core::Result<std::monostate, RepositoryMutationError>
  update_log(const core::Log::Snapshot& snapshot,
             std::optional<std::filesystem::path> relative_path = std::nullopt,
             const MutationResultCallback<LogMetadata>& on_result = {},
             const WriteProtection& protection = {});
  [[nodiscard]] ::folio::core::Result<std::monostate, RepositoryMutationError>
  update_document(const core::Document::Snapshot& snapshot,
                  std::optional<std::filesystem::path> relative_path = std::nullopt,
                  const MutationResultCallback<DocumentMetadata>& on_result = {},
                  const WriteProtection& protection = {});
  [[nodiscard]] ::folio::core::Result<std::monostate, RepositoryMutationError>
  update_todo(const core::Todo::Snapshot& snapshot,
              std::optional<std::filesystem::path> relative_path = std::nullopt,
              const MutationResultCallback<TodoMetadata>& on_result = {},
              const WriteProtection& protection = {});

  [[nodiscard]] ::folio::core::Result<std::monostate, RepositoryMutationError>
  create_directory(DirectoryKind kind, const core::Directory::Snapshot& snapshot,
                   const MutationResultCallback<DirectoryMetadata>& on_result = {},
                   const CreationCheck& check_creation = {},
                   const WriteProtection& protection = {});
  // Directory kind and UUID determine the path; validate only that metadata.
  // Global conflicts are detected by explicit discovery/full reconstruction.
  [[nodiscard]] StorageResult<core::Directory::Snapshot>
  load_directory(DirectoryKind kind, const core::Id& id,
                 application::Revision* revision = nullptr) const;
  /// Rejects readable metadata extensions before replacement to preserve unknown fields.
  [[nodiscard]] ::folio::core::Result<std::monostate, RepositoryMutationError>
  rename_directory(DirectoryKind kind, const core::Id& id, std::string name,
                   const MutationResultCallback<DirectoryMetadata>& on_result = {});

  /// Business-owned durable Move context. Describing it performs no publication
  /// and grants no authorization. Paths are relative; Revisions bind exact bytes.
  struct MoveInformation {
    core::Id id;
    RecordType type;
    std::optional<core::Id> source;
    std::optional<core::Id> destination;
    std::filesystem::path source_path;
    std::filesystem::path destination_path;
    application::Revision source_revision;
    application::Revision destination_revision;
    core::TimestampContext modified;
    std::optional<application::Revision> expected;
    core::Id staging_identity;
    std::optional<core::Id> owner; // Supplied by the business owner's validated Ownership view.
  };
  /// Requires the same protected, validated source as publication. No content is
  /// copied into the context. No-op contexts must not be established as Tickets.
  [[nodiscard]] StorageResult<MoveInformation>
  describe_move(RecordType type, const core::Id& id, std::optional<core::Id> destination,
                core::TimestampContext modified, const std::filesystem::path& locator,
                std::optional<application::Revision> expected = {},
                const std::optional<RecordMetadata>& owner = {}) const;
  /// Receipt of completed destination publication (or a same-location no-op).
  /// Shares progress across copies, contains no authorization, and performs no
  /// persistence on destruction. The Repository must outlive receipt use at a stable address.
  /// Keep the same execution protection until sync and serialize all receipt access.
  class PublishedRecord {
  public:
    struct State;
    RecordType type() const;
    const core::Id& id() const;
    std::optional<core::Id> source() const;
    std::optional<core::Id> destination() const;
    const RepositoryMutationEvidence& evidence() const;

  private:
    friend class NormalRepository;
    explicit PublishedRecord(std::shared_ptr<State> state) : state_(std::move(state)) {}
    std::shared_ptr<State> state_;
  };
  /// Validate/encode the current source and publish a durable destination without
  /// removing the source or publishing Catalog metadata. No-op preserves modified.
  /// Failure invokes the matching callback; success defers it to synchronization.
  [[nodiscard]] ::folio::core::Result<PublishedRecord, RepositoryMutationError>
  publish_document_destination(const core::Id& id, std::optional<core::Id> directory_id,
                               core::TimestampContext modified,
                               const MutationResultCallback<DocumentMetadata>& on_failure = {},
                               std::optional<std::filesystem::path> relative_path = std::nullopt,
                               const MoveInformation* protection = nullptr);
  [[nodiscard]] ::folio::core::Result<PublishedRecord, RepositoryMutationError>
  publish_todo_destination(const core::Id& id, std::optional<core::Id> directory_id,
                           core::TimestampContext modified,
                           const MutationResultCallback<TodoMetadata>& on_failure = {},
                           std::optional<std::filesystem::path> relative_path = std::nullopt,
                           const MoveInformation* protection = nullptr);
  /// Reconstruct a receipt from the persisted authorization base and validated
  /// current authoritative state, confirming durability before source removal.
  /// Caller excludes all authoritative mutation and keeps the complete Move
  /// Reservation. Does not rely on Catalog readiness or recreate missing sources.
  /// Other Open Move contexts may supply redundant pairs for isolated graph validation;
  /// each pair is independently checked against authoritative bytes before exclusion.
  /// Optional observations are updated in place, including before fatal escapes.
  /// Rejects unrelated duplicates/conflicts; discards only the persisted stage
  /// identity after independent preservation is established. No Catalog publication.
  [[nodiscard]] StorageResult<PublishedRecord>
  continue_move_destination(const MoveInformation& information,
                            RepositoryMutationEvidence* observations = nullptr,
                            std::span<const MoveInformation> outstanding_moves = {});
  /// Only accepts this Repository's unconsumed successful publication receipt.
  /// Rejects repeat removal, failed receipts and unsafe paths. Same-location is a no-op.
  [[nodiscard]] ::folio::core::Result<std::monostate, RepositoryMutationError>
  remove_published_source(const PublishedRecord& publication,
                          const MutationResultCallback<DocumentMetadata>& document_failure = {},
                          const MutationResultCallback<TodoMetadata>& todo_failure = {});
  /// After removal, project and notify once using the saved Snapshot and Revision.
  /// No callback is retained between calls. Failures preserve cumulative evidence.
  [[nodiscard]] ::folio::core::Result<std::monostate, RepositoryMutationError>
  synchronize_published_record(const PublishedRecord& publication,
                               const MutationResultCallback<DocumentMetadata>& document_result = {},
                               const MutationResultCallback<TodoMetadata>& todo_result = {});

  [[nodiscard]] StorageResult<std::filesystem::path> locate_record(RecordType type,
                                                                   const core::Id& id) const;
  [[nodiscard]] StorageResult<std::filesystem::path>
  locate_record(RecordType type, const std::filesystem::path& relative_path) const;

  // Collects authoritative metadata for a complete MetadataCatalog rebuild when
  // the Index is unavailable or an explicit Refresh is requested. Unlike UUID
  // discovery, this discovers Entries whose IDs are not yet known to the Catalog.
  // CatalogMaintenance converts the complete typed result for
  // MetadataCatalog::replace_metadata(); this method does not mutate the Catalog or
  // persist the Index. Do not call it for
  // ordinary CRUD, queries, or directory navigation.
  // Reads formal files and returns metadata with actual relative locators.
  // Absent type scans the entire Repository. A selected Directory includes its
  // metadata and immediate members; recursive controls Root member traversal.
  // Snapshots are projected per file; bodies are not retained in the result.
  // Missing roots/modules are empty. Unrelated objects produce diagnostics;
  // malformed managed content, duplicate identities, and unsafe paths fail.
  [[nodiscard]] StorageResult<NormalRepositoryScanResult>
  scan(std::optional<RecordType> type = {}, std::optional<core::Id> directory = {},
       bool recursive = true) const;
  /// Raw immediate entry count, with safe-path validation but no file classification.
  /// Missing module Roots count as empty; missing user Directories are errors.
  [[nodiscard]] StorageResult<std::size_t>
  count_entries(RecordType type, std::optional<core::Id> directory = {}) const;

public:
  /// Validate and confirm an existing ownership prerequisite without rewriting it.
  [[nodiscard]] StorageResult<std::monostate>
  confirm_record_durability(const RecordMetadata& expected) const;

private:
  /// Recovery-only isolated assessment omits the exact independently validated
  /// redundant source representations. Ordinary scans never use these exclusions.
  [[nodiscard]] StorageResult<NormalRepositoryScanResult>
  scan_impl(std::optional<RecordType> type, std::optional<core::Id> directory, bool recursive,
            std::span<const std::filesystem::path> validated_duplicates) const;
  /// Validate exact redundant Move pairs for an isolated Recovery graph. This never
  /// authorizes removal, confirms historical success or publishes a Catalog view.
  [[nodiscard]] std::vector<std::filesystem::path>
  validated_move_duplicates(std::span<const MoveInformation> information) const;
  std::filesystem::path root_;
};

} // namespace folio::core::storage
