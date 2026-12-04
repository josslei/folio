#pragma once
#include "storage/normal_repository.hpp"

// Test-only composition preserves standalone Repository coverage without a
// production coarse Move API. Production ordering belongs to Command IR.
namespace folio::core::storage {
template <class Metadata>
core::Result<std::monostate, RepositoryMutationError>
move_for_test(NormalRepository& repository, const core::Id& id, std::optional<core::Id> destination,
              core::TimestampContext modified, const MutationResultCallback<Metadata>& callback,
              std::optional<std::filesystem::path> locator) {
  auto result = [&] {
    if constexpr (std::is_same_v<Metadata, DocumentMetadata>)
      return repository.publish_document_destination(id, destination, modified, callback, locator);
    else
      return repository.publish_todo_destination(id, destination, modified, callback, locator);
  }();
  if (auto* error = std::get_if<RepositoryMutationError>(&result)) return *error;
  const auto& publication = std::get<NormalRepository::PublishedRecord>(result);
  MutationResultCallback<DocumentMetadata> document;
  MutationResultCallback<TodoMetadata> todo;
  if constexpr (std::is_same_v<Metadata, DocumentMetadata>)
    document = callback;
  else
    todo = callback;
  auto removed = repository.remove_published_source(publication, document, todo);
  if (auto* error = std::get_if<RepositoryMutationError>(&removed)) return *error;
  return repository.synchronize_published_record(publication, document, todo);
}
inline auto move_document(NormalRepository& repository, const core::Id& id,
                          std::optional<core::Id> destination, core::TimestampContext modified,
                          const MutationResultCallback<DocumentMetadata>& callback = {},
                          std::optional<std::filesystem::path> locator = {}) {
  return move_for_test(repository, id, destination, modified, callback, locator);
}
inline auto move_todo(NormalRepository& repository, const core::Id& id,
                      std::optional<core::Id> destination, core::TimestampContext modified,
                      const MutationResultCallback<TodoMetadata>& callback = {},
                      std::optional<std::filesystem::path> locator = {}) {
  return move_for_test(repository, id, destination, modified, callback, locator);
}
} // namespace folio::core::storage
