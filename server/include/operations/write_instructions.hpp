#pragma once
#include "execution/command.hpp"
#include "operations/edit_locks.hpp"
#include "storage/catalog_coordinator.hpp"
namespace folio::application::internal {
// Trusted typed implementations; execution requires the Instruction's Reservation.
NormalMutationResponse persist_entry(const CreateLogRequest& operation, MutationId mutation_id,
                                     const Session& session, std::optional<core::Id> allocated_id,
                                     JournalEffect* journal, AuthoritativeEffect* effect,
                                     core::storage::NormalRepository& repository,
                                     core::storage::CatalogCoordinator& coordinator,
                                     EditLocks& edit_locks);
NormalMutationResponse persist_entry(const CreateDocumentRequest& operation, MutationId mutation_id,
                                     const Session& session, std::optional<core::Id> allocated_id,
                                     JournalEffect* journal, AuthoritativeEffect* effect,
                                     core::storage::NormalRepository& repository,
                                     core::storage::CatalogCoordinator& coordinator,
                                     EditLocks& edit_locks);
NormalMutationResponse persist_entry(const CreateTodoRequest& operation, MutationId mutation_id,
                                     const Session& session, std::optional<core::Id> allocated_id,
                                     JournalEffect* journal, AuthoritativeEffect* effect,
                                     core::storage::NormalRepository& repository,
                                     core::storage::CatalogCoordinator& coordinator,
                                     EditLocks& edit_locks);
NormalMutationResponse persist_entry(const UpdateLogRequest& operation, MutationId mutation_id,
                                     const Session& session, std::optional<core::Id> allocated_id,
                                     JournalEffect* journal, AuthoritativeEffect* effect,
                                     core::storage::NormalRepository& repository,
                                     core::storage::CatalogCoordinator& coordinator,
                                     EditLocks& edit_locks);
NormalMutationResponse persist_entry(const UpdateDocumentRequest& operation, MutationId mutation_id,
                                     const Session& session, std::optional<core::Id> allocated_id,
                                     JournalEffect* journal, AuthoritativeEffect* effect,
                                     core::storage::NormalRepository& repository,
                                     core::storage::CatalogCoordinator& coordinator,
                                     EditLocks& edit_locks);
NormalMutationResponse persist_entry(const UpdateTodoRequest& operation, MutationId mutation_id,
                                     const Session& session, std::optional<core::Id> allocated_id,
                                     JournalEffect* journal, AuthoritativeEffect* effect,
                                     core::storage::NormalRepository& repository,
                                     core::storage::CatalogCoordinator& coordinator,
                                     EditLocks& edit_locks);
NormalMutationResponse
persist_entry(const CreateDirectoryRequest& operation, MutationId mutation_id,
              const Session& session, std::optional<core::Id> allocated_id, JournalEffect* journal,
              AuthoritativeEffect* effect, core::storage::NormalRepository& repository,
              core::storage::CatalogCoordinator& coordinator, EditLocks& edit_locks);
NormalMutationResponse
persist_entry(const RenameDirectoryRequest& operation, MutationId mutation_id,
              const Session& session, std::optional<core::Id> allocated_id, JournalEffect* journal,
              AuthoritativeEffect* effect, core::storage::NormalRepository& repository,
              core::storage::CatalogCoordinator& coordinator, EditLocks& edit_locks);
NormalMutationResponse persist_entry(const SetTodoStatusRequest& operation, MutationId mutation_id,
                                     const Session& session, std::optional<core::Id> allocated_id,
                                     JournalEffect* journal, AuthoritativeEffect* effect,
                                     core::storage::NormalRepository& repository,
                                     core::storage::CatalogCoordinator& coordinator,
                                     EditLocks& edit_locks);
} // namespace folio::application::internal
