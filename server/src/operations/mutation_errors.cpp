#include "operations/mutation_errors.hpp"
#include <folio/logging/logging.hpp>
namespace folio::application::internal {
namespace storage = core::storage;
ApplicationError mutation_error(ErrorReason reason, const char* message, ErrorCategory category) {
  return {category, reason, message, {ErrorAction::Dismiss}};
}

ApplicationError repository_problem(const storage::RepositoryError& error) {
  if (const auto* cause = std::get_if<storage::StorageError>(&error)) {
    auto result = [&] {
      switch (cause->code) {
      case storage::StorageErrorCode::WriteProtected:
        return mutation_error(
            ErrorReason::EntryWriteProtected,
            "Entry is readable but contains information this Folio cannot preserve",
            ErrorCategory::AuthoritativeDataProblem);
      case storage::StorageErrorCode::PostPersistFailure:
        return mutation_error(
            ErrorReason::CatalogSynchronizationFailed,
            "Authoritative operation completed but Catalog synchronization failed",
            ErrorCategory::ApplicationUnavailable);
      case storage::StorageErrorCode::StaleLocator:
        return mutation_error(ErrorReason::StaleLocation, "Entry location is stale",
                              ErrorCategory::AuthoritativeDataProblem);
      case storage::StorageErrorCode::DuplicateId:
        return mutation_error(ErrorReason::IdentityConflict, "Entry identity conflict",
                              ErrorCategory::AuthoritativeDataProblem);
      case storage::StorageErrorCode::CatalogUnavailable:
        return mutation_error(ErrorReason::MetadataUnavailable, "Catalog is unavailable",
                              ErrorCategory::ApplicationUnavailable);
      case storage::StorageErrorCode::OperationFailure:
        return mutation_error(ErrorReason::UnexpectedFailure, "Unexpected Repository failure",
                              ErrorCategory::InternalFailure);
      default:
        return mutation_error(ErrorReason::InvalidData,
                              "Entry state or supplied fields are invalid",
                              ErrorCategory::AuthoritativeDataProblem);
      }
    }();
    result.content_diagnostic = cause->content_diagnostic;
    result.ownership_diagnostics = cause->ownership_diagnostics;
    return result;
  }
  const auto& cause = std::get<persistence::FileError>(error);
  if (cause.code == persistence::FileErrorCode::InvalidPath)
    return mutation_error(ErrorReason::UnsafePath, "Entry path or layout is invalid",
                          ErrorCategory::AuthoritativeDataProblem);
  if (cause.system_error == std::errc::permission_denied ||
      cause.system_error == std::errc::operation_not_permitted)
    return mutation_error(ErrorReason::AccessDenied, "Filesystem access was denied",
                          ErrorCategory::FilesystemFailure);
  return mutation_error(ErrorReason::IoFailure, "Authoritative filesystem operation failed",
                        ErrorCategory::FilesystemFailure);
}

namespace {
StepObservation observation(storage::PersistenceObservation value) {
  switch (value) {
  case storage::PersistenceObservation::NotAttempted:
    return StepObservation::NotAttempted;
  case storage::PersistenceObservation::NotCompleted:
    return StepObservation::NotCompleted;
  case storage::PersistenceObservation::Published:
    return StepObservation::Published;
  case storage::PersistenceObservation::DurabilityConfirmed:
    return StepObservation::DurabilityConfirmed;
  case storage::PersistenceObservation::Unknown:
    return StepObservation::Unknown;
  }
  return StepObservation::Unknown;
}

MutationFailure mutation_problem(const storage::RepositoryMutationError& error,
                                 MutationEvidence evidence, bool move) {
  const auto& facts = error.evidence;
  evidence.steps =
      move
          ? std::vector<MutationStepEvidence>{{MutationStep::CreateDestination,
                                               observation(facts.destination)},
                                              {MutationStep::RemoveSource,
                                               observation(facts.source_removal)}}
          : std::vector<MutationStepEvidence>{{MutationStep::WriteEntry, observation(facts.write)}};
  auto status = AuthoritativeChangeStatus::NotApplied;
  bool durable = false;
  for (const auto& step : evidence.steps) {
    if (step.observation == StepObservation::Published ||
        step.observation == StepObservation::Unknown) {
      status = AuthoritativeChangeStatus::Unknown;
      break;
    }
    durable |= step.observation == StepObservation::DurabilityConfirmed;
  }
  if (status != AuthoritativeChangeStatus::Unknown && durable) {
    status = move && facts.source_removal != storage::PersistenceObservation::DurabilityConfirmed
                 ? AuthoritativeChangeStatus::PartiallyApplied
                 : AuthoritativeChangeStatus::Applied;
  }
  try {
    SPDLOG_ERROR("Normal mutation failed (stage={}, authoritative_status={})",
                 static_cast<int>(error.stage), static_cast<int>(status));
  } catch (...) {
  }
  return {repository_problem(error.cause), status, std::move(evidence)};
}

} // namespace
MutationFailure repository_mutation_failure(const storage::RepositoryMutationError& error,
                                            MutationEvidence evidence, bool move) {
  return mutation_problem(error, std::move(evidence), move);
}
} // namespace folio::application::internal
