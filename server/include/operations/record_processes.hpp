#pragma once

#include "execution/command.hpp"
#include "execution/process.hpp"
#include <functional>
#include <memory>

namespace folio::core::storage {
class CatalogCoordinator;
class MetadataCatalogView;
class NormalRepository;
} // namespace folio::core::storage
namespace folio::application::internal {
class EditLocks;
/// Trusted instruction metadata and handlers. Composite authoring receives these
/// only through ProcessEnvironment's checked execution methods.
std::shared_ptr<const InstructionContracts>
make_instruction_contracts(EditLocks& edit_locks, core::storage::NormalRepository& repository,
                           core::storage::CatalogCoordinator& coordinator);
/// Backend-originated, single-attempt business discovery/continuation. No Session,
/// retry loop or dispatcher call in business code; lifecycle schedules attempts.
CommandProgram<std::monostate> recovery_program();
/// Builds the structured IR for one decoded public Command. The resulting
/// immutable program is the authoritative business composition; it is executed
/// by the generic Command interpreter through trusted Instruction Contracts.
CommandProgram<OperationResponse> make_command(CommandSubmission submission);
} // namespace folio::application::internal
