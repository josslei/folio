#pragma once
#include "storage/catalog_coordinator.hpp"
#include <folio/ipc/application_protocol.hpp>
namespace folio::application::internal {
ApplicationError mutation_error(ErrorReason reason, const char* message,
                                ErrorCategory category = ErrorCategory::InvalidRequest);
ApplicationError repository_problem(const core::storage::RepositoryError& error);
MutationFailure repository_mutation_failure(const core::storage::RepositoryMutationError& error,
                                            MutationEvidence evidence, bool move);
} // namespace folio::application::internal
