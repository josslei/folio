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
class AccessOrchestrator;
class MutationOrchestrator;
/// Trusted instruction metadata and handlers. Composite authoring receives these
/// only through ProcessEnvironment's checked execution methods.
std::shared_ptr<const InstructionContracts>
make_instruction_contracts(AccessOrchestrator& access, MutationOrchestrator& mutations,
                           core::storage::NormalRepository& repository,
                           core::storage::CatalogCoordinator& coordinator);
/// Builds the structured IR for one decoded public Command. The resulting
/// immutable program is the authoritative business composition; it is executed
/// by the generic Command interpreter through trusted Instruction Contracts.
CommandProgram<OperationResponse> make_command(CommandSubmission submission);
} // namespace folio::application::internal
