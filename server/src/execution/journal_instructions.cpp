#include "execution/journal_instructions.hpp"
#include "recovery/system.hpp"
#include <stdexcept>

namespace folio::application::internal {
namespace {
template <class T>
constexpr bool journal_instruction =
    std::is_same_v<T, OpenJournalTicket> || std::is_same_v<T, AccessJournalTicket> ||
    std::is_same_v<T, ReadJournalHistory> || std::is_same_v<T, AppendJournalInformation> ||
    std::is_same_v<T, CloseJournalTicket> || std::is_same_v<T, DiscoverRecoveryTicket>;
ApplicationError ordinary(const recovery::JournalError& error) {
  auto category = ErrorCategory::FilesystemFailure;
  auto reason = ErrorReason::IoFailure;
  switch (error.code) {
  case recovery::JournalErrorCode::InvalidArgument:
    category = ErrorCategory::InvalidRequest;
    reason = ErrorReason::InvalidData;
    break;
  case recovery::JournalErrorCode::Busy:
    category = ErrorCategory::TargetUnavailable;
    reason = ErrorReason::LockConflict;
    break;
  case recovery::JournalErrorCode::NotFound:
    category = ErrorCategory::TargetUnavailable;
    reason = ErrorReason::NotFound;
    break;
  case recovery::JournalErrorCode::Closed:
    category = ErrorCategory::InvalidRequest;
    reason = ErrorReason::InvalidMutation;
    break;
  case recovery::JournalErrorCode::Unsupported:
    category = ErrorCategory::TargetUnavailable;
    reason = ErrorReason::NotImplemented;
    break;
  case recovery::JournalErrorCode::LimitExceeded:
    reason = ErrorReason::ResourceLimit;
    break;
  case recovery::JournalErrorCode::Corrupt:
  case recovery::JournalErrorCode::Incomplete:
    reason = ErrorReason::InvalidData;
    break;
  case recovery::JournalErrorCode::Io:
    break;
  }
  return {
      category, reason, "Journal operation failed; persistence evidence retained internally", {}};
}
} // namespace
bool JournalInstructions::accepts(const Command& command) {
  return std::visit(
      [](const auto& value) { return journal_instruction<std::decay_t<decltype(value)>>; },
      command);
}
bool JournalInstructions::requires_business_contract(const Command& command) {
  const auto* open = std::get_if<OpenJournalTicket>(&command);
  return open && recovery::RecoverySystem::requires_open_validation(open->dispatch_key);
}
recovery::Evidence JournalInstructions::initial_evidence(const Command& command) {
  return std::visit(
      [](const auto& value) -> recovery::Evidence {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, AccessJournalTicket>)
          return {value.identity, {}, recovery::Persistence::Unknown};
        else if constexpr (std::is_same_v<T, ReadJournalHistory> ||
                           std::is_same_v<T, AppendJournalInformation> ||
                           std::is_same_v<T, CloseJournalTicket>)
          return {value.ticket.identity(), {}, recovery::Persistence::Unknown};
        else
          return {{}, {}, recovery::Persistence::Unknown};
      },
      command);
}
core::Result<CommandValue, ApplicationError>
JournalInstructions::execute(const Command& command, JournalEffect& effect, bool business_guarded) {
  auto fail =
      [&](const recovery::JournalError& error) -> core::Result<CommandValue, ApplicationError> {
    if (auto* system = recovery::RecoverySystem::current()) system->require_discovery();
    effect.evidence = error.evidence;
    effect.error = error;
    return ordinary(error);
  };
  auto finish =
      [&]<class T>(
          recovery::JournalResult<T> result) -> core::Result<CommandValue, ApplicationError> {
    if (auto* error = std::get_if<recovery::JournalError>(&result)) return fail(*error);
    effect.evidence.persistence = recovery::Persistence::Durable;
    if constexpr (std::is_same_v<T, recovery::Ticket>) {
      auto ticket = std::get<T>(std::move(result));
      effect.evidence.ticket_id = ticket.identity();
      std::shared_ptr<void> active;
      if (std::holds_alternative<OpenJournalTicket>(command))
        active = recovery::RecoverySystem::instance().claim(ticket.identity());
      return CommandValue{RuntimeTicket{std::move(ticket), std::move(active)}};
    } else {
      return CommandValue{std::get<T>(std::move(result))};
    }
  };
  try {
    return std::visit(
        [&](const auto& value) -> core::Result<CommandValue, ApplicationError> {
          using T = std::decay_t<decltype(value)>;
          if constexpr (std::is_same_v<T, DiscoverRecoveryTicket>) {
            auto& system = recovery::RecoverySystem::instance();
            auto discovered = system.discover_ticket();
            if (auto* error = std::get_if<recovery::JournalError>(&discovered)) return fail(*error);
            auto ticket = std::get<std::optional<recovery::Ticket>>(std::move(discovered));
            if (!ticket) return CommandValue{std::optional<RuntimeTicket>{}};
            effect.evidence.persistence = recovery::Persistence::Durable;
            effect.evidence.ticket_id = ticket->identity();
            auto active = system.claim(ticket->identity(), true);
            return CommandValue{
                std::optional{RuntimeTicket{std::move(*ticket), std::move(active)}}};
          } else if constexpr (std::is_same_v<T, OpenJournalTicket> ||
                               std::is_same_v<T, AccessJournalTicket>) {
            auto* system = recovery::RecoverySystem::current();
            if (!system)
              return fail({recovery::JournalErrorCode::Unsupported,
                           "Recovery System is unavailable",
                           effect.evidence,
                           {}});
            if constexpr (std::is_same_v<T, OpenJournalTicket>) {
              if (recovery::RecoverySystem::requires_open_validation(value.dispatch_key) &&
                  !business_guarded)
                return ApplicationError{
                    ErrorCategory::InvalidRequest,
                    ErrorReason::InvalidReservation,
                    "Reserved business Ticket requires its validated Instruction contract",
                    {}};
              return finish(system->journal().open(value.dispatch_key, value.information));
            } else
              return finish(system->journal().access(value.identity));
          } else if constexpr (std::is_same_v<T, ReadJournalHistory>) {
            return finish(value.ticket.ticket_->history());
          } else if constexpr (std::is_same_v<T, AppendJournalInformation>) {
            return finish(value.ticket.ticket_->append(value.information));
          } else if constexpr (std::is_same_v<T, CloseJournalTicket>) {
            auto result = value.ticket.ticket_->close();
            if (std::holds_alternative<std::monostate>(result)) {
              effect.evidence.persistence = recovery::Persistence::Durable;
              if (auto* system = recovery::RecoverySystem::current())
                system->resolved(value.ticket.identity());
            }
            return finish(std::move(result));
          } else {
            throw std::logic_error("Not a Journal instruction");
          }
        },
        command);
  } catch (const recovery::JournalFatal& fatal) {
    if (auto* system = recovery::RecoverySystem::current()) system->require_discovery();
    effect.evidence = fatal.evidence;
    throw; // Retain wrapper and original cause; never convert fatal to Result.
  } catch (...) {
    if (auto* system = recovery::RecoverySystem::current()) system->require_discovery();
    throw;
  }
}
} // namespace folio::application::internal
