#include "operations/write_instructions.hpp"
#include "operations/mutation_errors.hpp"
#include "operations/record_write_recovery.hpp"
#include "runtime/invariant_error.hpp"
#include <algorithm>
namespace folio::application::internal {
namespace storage = core::storage;
namespace {
void apply(core::Log::Snapshot& snapshot, const LogEditableFields& fields) {
  snapshot.common.title = fields.title;
  snapshot.content = fields.content;
  snapshot.log_date = fields.log_date;
  snapshot.common.tags = fields.tags;
}
void apply(core::Document::Snapshot& snapshot, const DocumentEditableFields& fields) {
  snapshot.common.title = fields.title;
  snapshot.content = fields.content;
  snapshot.common.tags = fields.tags;
}
void apply(core::Todo::Snapshot& snapshot, const TodoEditableFields& fields) {
  snapshot.common.title = fields.title;
  snapshot.notes = fields.notes;
  snapshot.status = fields.status;
  snapshot.priority = fields.priority;
  snapshot.due_date = fields.due_date;
  snapshot.checkboxes = fields.checkboxes;
  snapshot.common.tags = fields.tags;
}

std::filesystem::path directory_path(const core::DirectoryMetadata& metadata) {
  return std::filesystem::path(metadata.kind == core::DirectoryKind::Document ? "documents"
                                                                              : "todos") /
         metadata.id.to_string();
}

DirectoryRef location(core::RecordType type, const std::optional<core::Id>& directory) {
  return directory ? DirectoryRef{*directory} : DirectoryRef{type};
}
template <class T>
NormalMutationResponse persist(const T& operation, MutationId mutation_id, const Session& session,
                               std::optional<core::Id> allocated_id, JournalEffect* journal,
                               AuthoritativeEffect* effect, storage::NormalRepository& repository,
                               storage::CatalogCoordinator& coordinator, EditLocks& edit_locks) {
  edit_locks.prune();
  const auto view = coordinator.read_state().view;
  constexpr bool create_log = std::is_same_v<T, CreateLogRequest>;
  constexpr bool create_document = std::is_same_v<T, CreateDocumentRequest>;
  constexpr bool create_todo = std::is_same_v<T, CreateTodoRequest>;
  constexpr bool create_directory = std::is_same_v<T, CreateDirectoryRequest>;
  constexpr bool create = create_log || create_document || create_todo || create_directory;
  constexpr bool update = std::is_same_v<T, UpdateLogRequest> ||
                          std::is_same_v<T, UpdateDocumentRequest> ||
                          std::is_same_v<T, UpdateTodoRequest>;
  constexpr bool directory = create_directory || std::is_same_v<T, RenameDirectoryRequest>;
  constexpr bool document = create_document || std::is_same_v<T, UpdateDocumentRequest>;
  constexpr bool todo = create_todo || std::is_same_v<T, UpdateTodoRequest> ||
                        std::is_same_v<T, SetTodoStatusRequest>;
  constexpr auto type = document ? core::RecordType::Document
                        : todo   ? core::RecordType::Todo
                                 : core::RecordType::Log;
  const auto id = [&] {
    if constexpr (create)
      return allocated_id ? *allocated_id : core::Id::generate();
    else
      return operation.id;
  }();
  MutationEvidence evidence{id, {}, {}, {}};
  evidence.steps = {{MutationStep::WriteEntry, StepObservation::NotAttempted}};
  auto reject = [&](ApplicationError error) -> NormalMutationResponse {
    return {mutation_id,
            MutationFailure{std::move(error), AuthoritativeChangeStatus::NotApplied, evidence}};
  };
  if (coordinator.status() != storage::CatalogStatus::Ready)
    return reject(mutation_error(ErrorReason::MetadataUnavailable,
                                 "Mutation requires a Ready Catalog",
                                 ErrorCategory::ApplicationUnavailable));
  Revision current_revision{};
  std::optional<storage::RecordMetadata> metadata;
  std::optional<storage::DirectoryMetadata> dir_metadata;
  std::filesystem::path locator;
  if constexpr (!create) {
    if constexpr (directory) {
      dir_metadata = view.find_directory(id);
      if (!dir_metadata)
        return reject(mutation_error(
            view.contains_entry(id) ? ErrorReason::WrongRecordType : ErrorReason::NotFound,
            "Requested Directory is unavailable", ErrorCategory::TargetUnavailable));
      if (dir_metadata->read_only)
        return reject(mutation_error(ErrorReason::EntryWriteProtected, "Entry is read-only",
                                     ErrorCategory::AuthoritativeDataProblem));
      if (dir_metadata->relative_path != directory_path(dir_metadata->metadata))
        return reject(mutation_error(ErrorReason::StaleLocation,
                                     "Directory location disagrees with Catalog",
                                     ErrorCategory::AuthoritativeDataProblem));
      auto current = repository.load_directory(dir_metadata->metadata.kind, id, &current_revision);
      if (auto* error = std::get_if<storage::StorageError>(&current))
        return reject(repository_problem(*error));
      if (auto* error = std::get_if<persistence::FileError>(&current))
        return reject(repository_problem(*error));
      if (std::get<core::Directory::Snapshot>(current).name != dir_metadata->metadata.name)
        return reject(mutation_error(ErrorReason::InvalidData,
                                     "Authoritative Directory disagrees with Catalog",
                                     ErrorCategory::AuthoritativeDataProblem));
    } else {
      metadata = view.find_record(id);
      if (!metadata)
        return reject(mutation_error(
            view.contains_entry(id) ? ErrorReason::WrongRecordType : ErrorReason::NotFound,
            "Requested Record is unavailable", ErrorCategory::TargetUnavailable));
      if (std::visit([](const auto& value) { return value.read_only; }, *metadata))
        return reject(mutation_error(ErrorReason::EntryWriteProtected, "Entry is read-only",
                                     ErrorCategory::AuthoritativeDataProblem));
      if (storage::record_type(*metadata) != type)
        return reject(mutation_error(ErrorReason::WrongRecordType, "Wrong Record type"));
      locator = std::visit([](const auto& value) { return value.relative_path; }, *metadata);
    }
  }
  if constexpr (update) {
    if (operation.editor) {
      if (!session)
        return reject(
            mutation_error(ErrorReason::EditLockRequired, "Editor Save needs a real session"));
      if (auto error = edit_locks.authorize(id, session, true)) return reject(*error);
    }
  }
  if constexpr (std::is_same_v<T, RenameDirectoryRequest>) {
    if (!operation.expected || *operation.expected != current_revision)
      return reject(mutation_error(ErrorReason::RevisionConflict,
                                   "Directory changed since its editing base"));
  }
  if constexpr (create_document || create_todo) {
    evidence.destination = location(type, operation.directory_id);
    if (operation.directory_id) {
      auto target = view.find_directory(*operation.directory_id);
      if (!target)
        return reject(mutation_error(ErrorReason::NotFound, "Target Directory not found",
                                     ErrorCategory::TargetUnavailable));
      if (target->metadata.kind !=
          (document ? core::DirectoryKind::Document : core::DirectoryKind::Todo))
        return reject(
            mutation_error(ErrorReason::WrongRecordType, "Target Directory has the wrong kind"));
    }
  }
  using Snapshot = std::conditional_t<
      directory, core::Directory::Snapshot,
      std::conditional_t<document, core::Document::Snapshot,
                         std::conditional_t<todo, core::Todo::Snapshot, core::Log::Snapshot>>>;
  std::optional<Snapshot> snapshot;
  bool content_changed = create;
  if constexpr (create_directory) {
    if (operation.kind != core::DirectoryKind::Document &&
        operation.kind != core::DirectoryKind::Todo)
      return reject(mutation_error(ErrorReason::InvalidMutation, "Invalid Directory kind"));
    snapshot.emplace(Snapshot{id, operation.kind, operation.name});
  } else if constexpr (create_log) {
    snapshot.emplace(Snapshot{id, operation.created, operation.modified, operation.fields.title,
                              operation.fields.content, operation.fields.log_date,
                              operation.fields.tags, core::Privacy::Normal});
  } else if constexpr (create_document) {
    snapshot.emplace(Snapshot{id, operation.created, operation.modified, operation.fields.title,
                              operation.fields.content, operation.fields.tags,
                              operation.directory_id, core::Privacy::Normal});
  } else if constexpr (create_todo) {
    snapshot.emplace(Snapshot{id, operation.created, operation.modified, operation.fields.title,
                              operation.fields.notes, operation.fields.status,
                              operation.fields.priority, operation.fields.due_date,
                              operation.directory_id, core::Privacy::Normal,
                              operation.fields.checkboxes, operation.fields.tags});
  } else if constexpr (!directory) {
    auto loaded = [&] {
      if constexpr (document)
        return repository.load_document(id, locator, &current_revision);
      else if constexpr (todo)
        return repository.load_todo(id, locator, &current_revision);
      else
        return repository.load_log(id, locator, &current_revision);
    }();
    if (auto* error = std::get_if<storage::StorageError>(&loaded))
      return reject(repository_problem(*error));
    if (auto* error = std::get_if<persistence::FileError>(&loaded))
      return reject(repository_problem(*error));
    if constexpr (update || std::is_same_v<T, SetTodoStatusRequest>) {
      if ((update && !operation.expected) ||
          (operation.expected && *operation.expected != current_revision))
        return reject(
            mutation_error(ErrorReason::RevisionConflict, "Record changed since its editing base"));
    }
    snapshot.emplace(std::get<Snapshot>(std::move(loaded)));
    if (!storage::metadata_matches(storage::metadata_from(*snapshot, locator), *metadata))
      return reject(mutation_error(ErrorReason::InvalidData,
                                   "Authoritative metadata disagrees with Catalog",
                                   ErrorCategory::AuthoritativeDataProblem));
    if constexpr (document || todo) {
      evidence.source = location(type, snapshot->directory_id);
    }
    if constexpr (update) {
      if constexpr (todo) {
        content_changed =
            snapshot->notes != operation.fields.notes ||
            snapshot->checkboxes.size() != operation.fields.checkboxes.size() ||
            !std::equal(snapshot->checkboxes.begin(), snapshot->checkboxes.end(),
                        operation.fields.checkboxes.begin(), [](const auto& a, const auto& b) {
                          return a.content == b.content && a.completed == b.completed;
                        });
      } else
        content_changed = snapshot->content != operation.fields.content;
      apply(*snapshot, operation.fields);
    }
    if constexpr (std::is_same_v<T, SetTodoStatusRequest>) snapshot->status = operation.status;
    snapshot->common.modified = operation.modified;
  }
  // The same validators used by Catalog insertion/update reject malformed
  // submitted metadata before persistence, without a second Catalog/database.
  if constexpr (directory) {
    const auto candidate = [&] {
      if constexpr (create_directory)
        return storage::DirectoryMetadata{
            core::DirectoryMetadata{id, snapshot->kind, snapshot->name},
            directory_path({id, snapshot->kind, snapshot->name})};
      else
        return storage::DirectoryMetadata{
            core::DirectoryMetadata{id, dir_metadata->metadata.kind, operation.name},
            dir_metadata->relative_path};
    }();
    if (auto checked = storage::validate_metadata(candidate);
        std::holds_alternative<storage::StorageError>(checked))
      return reject(mutation_error(ErrorReason::InvalidMutation, "Invalid Directory fields"));
  } else {
    auto candidate_path = locator;
    if constexpr (create) {
      auto name = storage::normal_record_filename(type, id, snapshot->common.created.timestamp);
      if (std::holds_alternative<storage::StorageError>(name))
        return reject(mutation_error(ErrorReason::InvalidMutation, "Invalid creation timestamp"));
      candidate_path = type == core::RecordType::Log ? "logs" : document ? "documents" : "todos";
      if constexpr (document || todo)
        if (snapshot->directory_id) candidate_path /= snapshot->directory_id->to_string();
      candidate_path /= std::get<std::string>(name);
    }
    const auto candidate = storage::metadata_from(*snapshot, candidate_path);
    if (auto checked =
            storage::validate_metadata(storage::metadata_from(*snapshot, candidate_path));
        std::holds_alternative<storage::StorageError>(checked))
      return reject(
          mutation_error(ErrorReason::InvalidMutation, "Invalid Record fields or context"));
  }
  std::optional<EntryWriteResponsibility> responsibility;
  storage::NormalRepository::WriteProtection protect;
  if constexpr (create_directory || (!directory && (create || update))) {
    if (journal) {
      responsibility.emplace(*journal);
      protect = [&](storage::NormalRepository::WriteInformation information,
                    std::string_view bytes) {
        if constexpr (update) {
          if (!information.base || *information.base != current_revision)
            return storage::StorageResult<core::Id>{
                storage::StorageError{storage::StorageErrorCode::IdentityMismatch,
                                      information.path,
                                      "Record changed before durable Save protection",
                                      {},
                                      false}};
        }
        information.owner = view.owner(id);
        if (information.owner) {
          auto owner = view.find_record(*information.owner);
          if (!owner)
            return storage::StorageResult<core::Id>{
                storage::StorageError{storage::StorageErrorCode::MetadataNotFound,
                                      {},
                                      "Protected owner is missing",
                                      {},
                                      false}};
          auto confirmed = repository.confirm_record_durability(*owner);
          if (auto* error = std::get_if<storage::StorageError>(&confirmed))
            return storage::StorageResult<core::Id>{*error};
          if (auto* error = std::get_if<persistence::FileError>(&confirmed))
            return storage::StorageResult<core::Id>{*error};
        }
        return responsibility->establish(std::move(information), bytes);
      };
    }
  }
  auto result = [&]() -> core::Result<std::monostate, storage::RepositoryMutationError> {
    if constexpr (create_directory)
      return repository.create_directory(operation.kind, *snapshot,
                                         coordinator.directory_creation_callback(),
                                         coordinator.creation_check(), protect);
    else if constexpr (std::is_same_v<T, RenameDirectoryRequest>)
      return repository.rename_directory(dir_metadata->metadata.kind, id, operation.name,
                                         coordinator.directory_update_callback());
    else if constexpr (create_log)
      return repository.create_log(*snapshot, coordinator.log_creation_callback(),
                                   coordinator.creation_check(), protect);
    else if constexpr (create_document)
      return repository.create_document(*snapshot, coordinator.document_creation_callback(),
                                        coordinator.creation_check(), protect);
    else if constexpr (create_todo)
      return repository.create_todo(*snapshot, coordinator.todo_creation_callback(),
                                    coordinator.creation_check(), protect);
    else if constexpr (document)
      return repository.update_document(
          *snapshot, locator,
          coordinator.update_callback<storage::DocumentMetadata>(content_changed), protect);
    else if constexpr (todo)
      return repository.update_todo(
          *snapshot, locator, coordinator.update_callback<storage::TodoMetadata>(content_changed),
          protect);
    else
      return repository.update_log(
          *snapshot, locator, coordinator.update_callback<storage::LogMetadata>(content_changed),
          protect);
  }();
  if (auto* error = std::get_if<storage::RepositoryMutationError>(&result))
    return {mutation_id, repository_mutation_failure(*error, evidence, false)};
  if (effect) {
    effect->status = AuthoritativeChangeStatus::Applied;
    effect->evidence.steps[0].observation = StepObservation::DurabilityConfirmed;
  }
  if (responsibility) {
    auto closed = responsibility->close();
    if (std::holds_alternative<recovery::JournalError>(closed)) {
      evidence.steps[0].observation = StepObservation::DurabilityConfirmed;
      return {
          mutation_id,
          MutationFailure{mutation_error(ErrorReason::IoFailure,
                                         "Record completed; Recovery Ticket closure is unresolved",
                                         ErrorCategory::FilesystemFailure),
                          AuthoritativeChangeStatus::Applied, evidence}};
    }
  }
  if constexpr (directory) {
    const auto saved = coordinator.read_state().view.find_directory(id);
    if (saved) return {mutation_id, MutationValue{saved->metadata}, saved->revision};
  } else {
    const auto saved = coordinator.read_state().view.find_record(id);
    if (saved)
      return std::visit(
          [&](const auto& value) -> NormalMutationResponse {
            return {mutation_id, MutationValue{value.metadata}, value.revision};
          },
          *saved);
  }
  // Matching Coordinator callbacks guarantee a Catalog result on success.
  // A breach is a service failure, never a fabricated NotApplied response.
  throw InvariantError("Successful mutation missing from Catalog");
}
} // namespace
NormalMutationResponse persist_entry(const CreateLogRequest& operation, MutationId mutation_id,
                                     const Session& session, std::optional<core::Id> allocated_id,
                                     JournalEffect* journal, AuthoritativeEffect* effect,
                                     core::storage::NormalRepository& repository,
                                     core::storage::CatalogCoordinator& coordinator,
                                     EditLocks& edit_locks) {
  return persist(operation, mutation_id, session, allocated_id, journal, effect, repository,
                 coordinator, edit_locks);
}
NormalMutationResponse persist_entry(const CreateDocumentRequest& operation, MutationId mutation_id,
                                     const Session& session, std::optional<core::Id> allocated_id,
                                     JournalEffect* journal, AuthoritativeEffect* effect,
                                     core::storage::NormalRepository& repository,
                                     core::storage::CatalogCoordinator& coordinator,
                                     EditLocks& edit_locks) {
  return persist(operation, mutation_id, session, allocated_id, journal, effect, repository,
                 coordinator, edit_locks);
}
NormalMutationResponse persist_entry(const CreateTodoRequest& operation, MutationId mutation_id,
                                     const Session& session, std::optional<core::Id> allocated_id,
                                     JournalEffect* journal, AuthoritativeEffect* effect,
                                     core::storage::NormalRepository& repository,
                                     core::storage::CatalogCoordinator& coordinator,
                                     EditLocks& edit_locks) {
  return persist(operation, mutation_id, session, allocated_id, journal, effect, repository,
                 coordinator, edit_locks);
}
NormalMutationResponse persist_entry(const UpdateLogRequest& operation, MutationId mutation_id,
                                     const Session& session, std::optional<core::Id> allocated_id,
                                     JournalEffect* journal, AuthoritativeEffect* effect,
                                     core::storage::NormalRepository& repository,
                                     core::storage::CatalogCoordinator& coordinator,
                                     EditLocks& edit_locks) {
  return persist(operation, mutation_id, session, allocated_id, journal, effect, repository,
                 coordinator, edit_locks);
}
NormalMutationResponse persist_entry(const UpdateDocumentRequest& operation, MutationId mutation_id,
                                     const Session& session, std::optional<core::Id> allocated_id,
                                     JournalEffect* journal, AuthoritativeEffect* effect,
                                     core::storage::NormalRepository& repository,
                                     core::storage::CatalogCoordinator& coordinator,
                                     EditLocks& edit_locks) {
  return persist(operation, mutation_id, session, allocated_id, journal, effect, repository,
                 coordinator, edit_locks);
}
NormalMutationResponse persist_entry(const UpdateTodoRequest& operation, MutationId mutation_id,
                                     const Session& session, std::optional<core::Id> allocated_id,
                                     JournalEffect* journal, AuthoritativeEffect* effect,
                                     core::storage::NormalRepository& repository,
                                     core::storage::CatalogCoordinator& coordinator,
                                     EditLocks& edit_locks) {
  return persist(operation, mutation_id, session, allocated_id, journal, effect, repository,
                 coordinator, edit_locks);
}
NormalMutationResponse
persist_entry(const CreateDirectoryRequest& operation, MutationId mutation_id,
              const Session& session, std::optional<core::Id> allocated_id, JournalEffect* journal,
              AuthoritativeEffect* effect, core::storage::NormalRepository& repository,
              core::storage::CatalogCoordinator& coordinator, EditLocks& edit_locks) {
  return persist(operation, mutation_id, session, allocated_id, journal, effect, repository,
                 coordinator, edit_locks);
}
NormalMutationResponse
persist_entry(const RenameDirectoryRequest& operation, MutationId mutation_id,
              const Session& session, std::optional<core::Id> allocated_id, JournalEffect* journal,
              AuthoritativeEffect* effect, core::storage::NormalRepository& repository,
              core::storage::CatalogCoordinator& coordinator, EditLocks& edit_locks) {
  return persist(operation, mutation_id, session, allocated_id, journal, effect, repository,
                 coordinator, edit_locks);
}
NormalMutationResponse persist_entry(const SetTodoStatusRequest& operation, MutationId mutation_id,
                                     const Session& session, std::optional<core::Id> allocated_id,
                                     JournalEffect* journal, AuthoritativeEffect* effect,
                                     core::storage::NormalRepository& repository,
                                     core::storage::CatalogCoordinator& coordinator,
                                     EditLocks& edit_locks) {
  return persist(operation, mutation_id, session, allocated_id, journal, effect, repository,
                 coordinator, edit_locks);
}
} // namespace folio::application::internal
