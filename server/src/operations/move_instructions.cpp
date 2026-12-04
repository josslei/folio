#include "operations/move_instructions.hpp"
#include "operations/mutation_errors.hpp"
namespace folio::application::internal {
namespace storage = core::storage;
core::Result<std::filesystem::path, ApplicationError>
validate_move(const PublishRecordDestination& instruction, storage::NormalRepository& repository,
              storage::CatalogCoordinator& coordinator) {
  const auto view = coordinator.read_state().view;
  if (coordinator.status() != storage::CatalogStatus::Ready)
    return mutation_error(ErrorReason::MetadataUnavailable, "Mutation requires a Ready Catalog",
                          ErrorCategory::ApplicationUnavailable);
  const auto metadata = view.find_record(instruction.id);
  if (!metadata)
    return mutation_error(view.contains_entry(instruction.id) ? ErrorReason::WrongRecordType
                                                              : ErrorReason::NotFound,
                          "Requested Record is unavailable", ErrorCategory::TargetUnavailable);
  if (std::visit([](const auto& value) { return value.read_only; }, *metadata))
    return mutation_error(ErrorReason::EntryWriteProtected, "Entry is read-only",
                          ErrorCategory::AuthoritativeDataProblem);
  if (storage::record_type(*metadata) != instruction.type ||
      instruction.type == core::RecordType::Log)
    return mutation_error(ErrorReason::WrongRecordType, "Wrong Record type");
  if (instruction.destination) {
    const auto target = view.find_directory(*instruction.destination);
    if (!target)
      return mutation_error(ErrorReason::NotFound, "Target Directory not found",
                            ErrorCategory::TargetUnavailable);
    if (target->metadata.kind != (instruction.type == core::RecordType::Document
                                      ? core::DirectoryKind::Document
                                      : core::DirectoryKind::Todo))
      return mutation_error(ErrorReason::WrongRecordType, "Target Directory has the wrong kind");
  }
  const auto locator = std::visit([](const auto& value) { return value.relative_path; }, *metadata);
  auto execute =
      [&]<class Snapshot>(auto&& loaded) -> core::Result<std::filesystem::path, ApplicationError> {
    if (auto* error = std::get_if<storage::StorageError>(&loaded))
      return repository_problem(*error);
    if (auto* error = std::get_if<persistence::FileError>(&loaded))
      return repository_problem(*error);
    auto snapshot = std::get<Snapshot>(std::move(loaded));
    if (snapshot.directory_id != instruction.source)
      return mutation_error(ErrorReason::DependenciesChanged, "Move source placement changed");
    if (!storage::metadata_matches(storage::metadata_from(snapshot, locator), *metadata))
      return mutation_error(ErrorReason::InvalidData,
                            "Authoritative metadata disagrees with Catalog",
                            ErrorCategory::AuthoritativeDataProblem);
    // Preserve the existing candidate validation, including modified context even for a no-op.
    snapshot.common.modified = instruction.modified;
    if (std::holds_alternative<storage::StorageError>(
            storage::validate_metadata(storage::metadata_from(snapshot, locator))))
      return mutation_error(ErrorReason::InvalidMutation, "Invalid Record fields or context");
    return locator;
  };
  Revision revision{};
  if (instruction.type == core::RecordType::Document) {
    auto loaded = repository.load_document(instruction.id, locator, &revision);
    if (std::holds_alternative<core::Document::Snapshot>(loaded) &&
        revision != instruction.inspected_revision)
      return mutation_error(ErrorReason::RevisionConflict, "Record changed since its Move base");
    return execute.template operator()<core::Document::Snapshot>(loaded);
  }
  auto loaded = repository.load_todo(instruction.id, locator, &revision);
  if (std::holds_alternative<core::Todo::Snapshot>(loaded) &&
      revision != instruction.inspected_revision)
    return mutation_error(ErrorReason::RevisionConflict, "Record changed since its Move base");
  return execute.template operator()<core::Todo::Snapshot>(loaded);
}
core::Result<storage::NormalRepository::PublishedRecord, ApplicationError>
publish_move(const PublishRecordDestination& instruction,
             const storage::MutationResultCallback<storage::DocumentMetadata>& document_failure,
             const storage::MutationResultCallback<storage::TodoMetadata>& todo_failure,
             std::optional<storage::RepositoryMutationError>* persistence_failure,
             const storage::NormalRepository::MoveInformation* protection,
             storage::NormalRepository& repository, storage::CatalogCoordinator& coordinator) {
  auto checked = validate_move(instruction, repository, coordinator);
  if (auto* error = std::get_if<ApplicationError>(&checked)) return *error;
  const auto locator = std::get<std::filesystem::path>(checked);
  auto result = instruction.type == core::RecordType::Document
                    ? repository.publish_document_destination(
                          instruction.id, instruction.destination, instruction.modified,
                          document_failure, locator, protection)
                    : repository.publish_todo_destination(instruction.id, instruction.destination,
                                                          instruction.modified, todo_failure,
                                                          locator, protection);
  if (auto* error = std::get_if<storage::RepositoryMutationError>(&result)) {
    *persistence_failure = *error;
    return repository_problem(error->cause);
  }
  return std::get<storage::NormalRepository::PublishedRecord>(std::move(result));
}
core::Result<std::optional<storage::NormalRepository::MoveInformation>, ApplicationError>
inspect_move(const PublishRecordDestination& instruction, std::optional<Revision> expected,
             storage::NormalRepository& repository, storage::CatalogCoordinator& coordinator) {
  auto checked = validate_move(instruction, repository, coordinator);
  if (auto* error = std::get_if<ApplicationError>(&checked)) return *error;
  if (expected && *expected != instruction.inspected_revision)
    return mutation_error(ErrorReason::RevisionConflict, "Record changed since its Move base");
  if (instruction.source == instruction.destination)
    return std::optional<storage::NormalRepository::MoveInformation>{};
  const auto view = coordinator.read_state().view;
  const auto owner_id = view.owner(instruction.id);
  const auto owner = owner_id ? view.find_record(*owner_id) : std::nullopt;
  if (owner_id && !owner)
    return mutation_error(ErrorReason::OwnershipInvalid, "Move owner is unavailable");
  auto described = repository.describe_move(
      instruction.type, instruction.id, instruction.destination, instruction.modified,
      std::get<std::filesystem::path>(checked), expected, owner);
  if (auto* error = std::get_if<storage::StorageError>(&described))
    return repository_problem(*error);
  if (auto* error = std::get_if<persistence::FileError>(&described))
    return repository_problem(*error);
  auto information = std::get<storage::NormalRepository::MoveInformation>(std::move(described));
  if (information.source_revision != instruction.inspected_revision)
    return mutation_error(ErrorReason::RevisionConflict,
                          "Record changed while describing its Move base");
  information.owner = coordinator.read_state().view.owner(instruction.id);
  return std::optional{std::move(information)};
}

} // namespace folio::application::internal
