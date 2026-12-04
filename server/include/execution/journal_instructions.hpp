#pragma once
#include "execution/command.hpp"

namespace folio::application::internal {
/// Trusted native adapter used by the existing Process instruction boundary.
/// Journal's root mutex coordinates handles/maintenance. Business-reserved Open
/// semantics additionally require the owner's guarded Instruction contract;
/// the native Journal remains independent of business authorization/Command IR.
struct JournalInstructions {
  static bool accepts(const Command& command);
  static bool requires_business_contract(const Command& command);
  static recovery::Evidence initial_evidence(const Command& command);
  static core::Result<CommandValue, ApplicationError>
  execute(const Command& command, JournalEffect& effect, bool business_guarded = false);
};
} // namespace folio::application::internal
