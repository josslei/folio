#pragma once
#include "storage/catalog_coordinator.hpp"
#include <folio/ipc/application_protocol.hpp>
namespace folio::application::internal {
// Application semantics over immutable Catalog captures and reserved authoritative reads.
template <class Request> struct AccessInstructionTraits;
template <> struct AccessInstructionTraits<QueryRecordsRequest> {
  using type = Annotated<std::vector<core::RecordMetadata>>;
};
template <> struct AccessInstructionTraits<ListDirectoriesRequest> {
  using type = Annotated<std::vector<core::DirectoryMetadata>>;
};
template <> struct AccessInstructionTraits<BrowseRequest> {
  using type = Annotated<BrowseResult>;
};
template <> struct AccessInstructionTraits<LoadDirectoryRequest> {
  using type = Annotated<core::Directory::Snapshot>;
};
template <> struct AccessInstructionTraits<LoadLogRequest> {
  using type = Annotated<core::Log::Snapshot>;
};
template <> struct AccessInstructionTraits<LoadDocumentRequest> {
  using type = Annotated<core::Document::Snapshot>;
};
template <> struct AccessInstructionTraits<LoadTodoRequest> {
  using type = Annotated<core::Todo::Snapshot>;
};
template <class Request> using AccessValue = typename AccessInstructionTraits<Request>::type;
core::Result<Annotated<std::vector<core::RecordMetadata>>, ApplicationError>
access_record(const QueryRecordsRequest& value, core::storage::NormalRepository& repository,
              const core::storage::CatalogCoordinator::ReadState& state);
core::Result<Annotated<std::vector<core::DirectoryMetadata>>, ApplicationError>
access_record(const ListDirectoriesRequest& value, core::storage::NormalRepository& repository,
              const core::storage::CatalogCoordinator::ReadState& state);
core::Result<Annotated<BrowseResult>, ApplicationError>
access_record(const BrowseRequest& value, core::storage::NormalRepository& repository,
              const core::storage::CatalogCoordinator::ReadState& state);
core::Result<Annotated<core::Directory::Snapshot>, ApplicationError>
access_record(const LoadDirectoryRequest& value, core::storage::NormalRepository& repository,
              const core::storage::CatalogCoordinator::ReadState& state);
core::Result<Annotated<core::Log::Snapshot>, ApplicationError>
access_record(const LoadLogRequest& value, core::storage::NormalRepository& repository,
              const core::storage::CatalogCoordinator::ReadState& state);
core::Result<Annotated<core::Document::Snapshot>, ApplicationError>
access_record(const LoadDocumentRequest& value, core::storage::NormalRepository& repository,
              const core::storage::CatalogCoordinator::ReadState& state);
core::Result<Annotated<core::Todo::Snapshot>, ApplicationError>
access_record(const LoadTodoRequest& value, core::storage::NormalRepository& repository,
              const core::storage::CatalogCoordinator::ReadState& state);
} // namespace folio::application::internal
