#pragma once
#include "execution/command.hpp"
#include "storage/catalog_coordinator.hpp"
namespace folio::application::internal {
core::Result<std::filesystem::path, ApplicationError>
validate_move(const PublishRecordDestination&, core::storage::NormalRepository&,
              core::storage::CatalogCoordinator&);
core::Result<std::optional<core::storage::NormalRepository::MoveInformation>, ApplicationError>
inspect_move(const PublishRecordDestination&, std::optional<Revision>,
             core::storage::NormalRepository&, core::storage::CatalogCoordinator&);
core::Result<core::storage::NormalRepository::PublishedRecord, ApplicationError>
publish_move(const PublishRecordDestination&,
             const core::storage::MutationResultCallback<core::storage::DocumentMetadata>&,
             const core::storage::MutationResultCallback<core::storage::TodoMetadata>&,
             std::optional<core::storage::RepositoryMutationError>*,
             const core::storage::NormalRepository::MoveInformation*,
             core::storage::NormalRepository&, core::storage::CatalogCoordinator&);
} // namespace folio::application::internal
