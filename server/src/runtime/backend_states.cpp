#include "operations/record_processes.hpp"
#include "runtime/invariant_error.hpp"
#include "runtime/backend_states.hpp"
#include "storage/catalog_maintenance.hpp"
#include "operations/edit_locks.hpp"
#include <folio/ipc/application_codec.hpp>
#include <folio/ipc/message_transport.hpp>
#include <folio/ipc/ipc.hpp>
#include <folio/config/configuration.hpp>
#include <folio/logging/logging.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <exception>
#include <type_traits>
#include <utility>

namespace folio::application::internal {
using Phase = BackendStateMachine::State;
namespace {
void observe_recovery_completion(recovery::RecoverySystem& system,
                                 const ProcessCompletion<std::monostate>& completion) {
  using Observation = recovery::RecoverySystem::AttemptObservation;
  auto observation = Observation::Completed;
  if (const auto* error = std::get_if<ApplicationError>(&completion.business)) {
    observation = Observation::Blocked;
    switch (error->reason) {
    case ErrorReason::IdentityConflict:
    case ErrorReason::RevisionConflict:
    case ErrorReason::StaleLocation:
    case ErrorReason::DependenciesChanged:
      observation = Observation::Conflict;
      break;
    case ErrorReason::InvalidData:
    case ErrorReason::UnsupportedVersion:
      observation = Observation::InvalidEvidence;
      break;
    case ErrorReason::IoFailure:
    case ErrorReason::BackendUnavailable:
    case ErrorReason::MetadataUnavailable:
      observation = Observation::Unavailable;
      break;
    default:
      break;
    }
  }
  for (const auto& effect : completion.journal_effects) {
    if (!effect.evidence.ticket_id.empty()) {
      system.observe_attempt(effect.evidence.ticket_id, observation);
      break;
    }
  }
}
} // namespace

BackendActionOutcome Bootstrap(BackendContext& context) {
  if (context.startup_paths) {
    auto validated = config::validate_effective_paths(*context.startup_paths);
    if (auto* error = std::get_if<config::ConfigurationError>(&validated)) {
      return record_backend_failure(context, {Phase::Bootstrap, *error});
    }
    context.paths = std::get<config::StoragePaths>(std::move(validated));
    auto defaults = config::configuration_defaults(context.paths->application);
    if (auto* error = std::get_if<config::ConfigurationError>(&defaults))
      return record_backend_failure(context, {Phase::Bootstrap, *error});
    context.runtime_limits.emplace(std::get<config::EffectiveConfig>(defaults));
  } else {
    auto resolved = config::load_configuration();
    if (auto* error = std::get_if<config::ConfigurationError>(&resolved)) {
      return record_backend_failure(context, {Phase::Bootstrap, *error});
    }
    auto effective = std::get<config::EffectiveConfig>(std::move(resolved));
    logging::set_level(effective.log_level);
    context.runtime_limits.emplace(effective);
    context.paths.emplace(std::move(effective.paths));
  }
  auto acquired = RepositoryOwnership::acquire(*context.paths);
  if (auto* error = std::get_if<ProcessError>(&acquired)) {
    if (error->code == ProcessErrorCode::AlreadyOwned) {
      context.exit_code = 4;
    }
    return record_backend_failure(context, {Phase::Bootstrap, *error});
  }
  context.ownership.emplace(std::get<RepositoryOwnership>(std::move(acquired)));
#ifndef _WIN32
  // Journal requires directory durability unavailable on Windows;
  // required protected production mutations fail before authoritative changes on Windows.
  auto recovery = recovery::RecoverySystem::initialize(*context.paths);
  if (auto* error = std::get_if<recovery::JournalError>(&recovery))
    return record_backend_failure(context, {Phase::Bootstrap, *error});
  context.recovery_system =
      std::get<std::unique_ptr<recovery::RecoverySystem>>(std::move(recovery));
#endif
  context.repository = std::make_unique<storage::NormalRepository>(context.paths->normal_root);
  context.coordinator =
      std::make_unique<storage::CatalogCoordinator>(*context.paths, context.catalog);
  bool recovery_pending = false;
  if (context.recovery_system) {
    auto discovered = context.recovery_system->discover_ticket();
    recovery_pending = std::holds_alternative<recovery::JournalError>(discovered) ||
                       context.recovery_system->restricted();
    if (auto* error = std::get_if<recovery::JournalError>(&discovered))
      context.recovery_discovery_error = *error;
  }
  if (recovery_pending) {
    // Discover/continue before ordinary Catalog construction: an interrupted Move
    // may legitimately have two representations of the same identity. One bounded
    // attempt runs on existing execution workers with no fabricated Session.
    EditLocks edit_locks;
    auto contracts =
        make_instruction_contracts(edit_locks, *context.repository, *context.coordinator);
    RequestCoordinator recovery_execution(
        context.runtime_limits->requests, 1,
        [&context](std::exception_ptr error) { context.fatal_errors.report(error); }, {}, {},
        contracts);
    RequestCoordinator::Plan plan;
    plan.purpose = RequestPurpose::Recovery;
    plan.refresh = true;
    auto attempted = recovery_execution.submit(
        plan, ExecutionContext{{}, MutationId::generate(), {}}, recovery_program(),
        [&context](ProcessCompletion<std::monostate> completion) -> RequestCoordinator::Result {
          observe_recovery_completion(*context.recovery_system, completion);
          context.recovery_completion =
              std::make_shared<ProcessCompletion<std::monostate>>(std::move(completion));
          return Message{MessageKind::Response, {}};
        });
    context.recovery_attempt = attempted;
    if (!attempted) throw InvariantError("Cannot admit initial Recovery attempt");
    recovery_execution.stop_admission();
    recovery_execution.drain();
    if (attempted->exception) std::rethrow_exception(attempted->exception);
    // Ordinary blockers keep service restricted. Serve automatically retries; no
    // unresolved Ticket is silently converted into failed startup or discharged.
    context.initialized = context.coordinator->status() == storage::CatalogStatus::Ready &&
                          !context.recovery_system->restricted();
    return BackendActionOutcome::Success;
  }
  auto result = context.coordinator->initialize();
  if (auto* error = std::get_if<storage::CoordinatorError>(&result)) {
    return record_backend_failure(context, {Phase::Bootstrap, *error});
  }
  const auto& outcome = std::get<storage::InitializationOutcome>(result);
  try {
    if (outcome.previous_session_incomplete)
      SPDLOG_WARN("Previous session incomplete; Catalog rebuilt from authoritative Entries");
    if (outcome.index_error)
      SPDLOG_WARN("Normal Index rejected; Catalog rebuilt (CoordinatorError code={})",
                  static_cast<int>(outcome.index_error->code));
    if (!outcome.diagnostics.empty())
      SPDLOG_WARN("Authoritative scan reported {} excluded filesystem objects",
                  outcome.diagnostics.size());
  } catch (...) {
    // Diagnostic failure cannot alter a successfully established session.
  }
  context.initialized = true;
  return BackendActionOutcome::Success;
}

BackendActionOutcome Serve(BackendContext& context) {
  context.edit_locks = std::make_unique<EditLocks>();
  auto instruction_contracts =
      make_instruction_contracts(*context.edit_locks, *context.repository, *context.coordinator);
  // Lifecycle thread assembles resources. Every public business request enters
  // the same checked Process runtime; editing control is bounded coordination work.
  context.request_coordinator = std::make_unique<RequestCoordinator>(
      context.runtime_limits->requests, context.runtime_limits->access_workers,
      [&context](std::exception_ptr error) { context.fatal_errors.report(error); },
      [&context](RequestPurpose purpose) {
        if (purpose == RequestPurpose::Recovery) return true;
        if (context.recovery_system && context.recovery_system->restricted()) return false;
        return purpose != RequestPurpose::Mutation ||
               context.coordinator->status() == core::storage::CatalogStatus::Ready;
      },
      [](CommandSubmission submission) { return make_command(std::move(submission)); },
      std::move(instruction_contracts),
      [&, last = std::weak_ptr<RequestCoordinator::Completion>{},
       next_maintenance =
           std::chrono::steady_clock::time_point{}](RequestCoordinator& execution) mutable {
        if (!context.recovery_system) return;
        context.recovery_system->refresh_restriction();
        const auto now = std::chrono::steady_clock::now();
        if (!context.recovery_system->restricted() &&
            context.coordinator->status() == storage::CatalogStatus::Ready &&
            now < next_maintenance)
          return;
        if (auto active = last.lock()) {
          std::lock_guard lock(active->mutex);
          if (active->stage != RequestCoordinator::ExecutionStage::Finished) return;
        }
        RequestCoordinator::Plan plan;
        plan.purpose = RequestPurpose::Recovery;
        plan.refresh = true; // existing writer progress barrier
        context.recovery_completion.reset();
        context.recovery_attempt = execution.submit(
            plan, ExecutionContext{{}, MutationId::generate(), {}}, recovery_program(),
            [&context](ProcessCompletion<std::monostate> completion) -> RequestCoordinator::Result {
              observe_recovery_completion(*context.recovery_system, completion);
              context.recovery_completion =
                  std::make_shared<ProcessCompletion<std::monostate>>(std::move(completion));
              return Message{MessageKind::Response, {}};
            });
        last = context.recovery_attempt;
        if (context.recovery_attempt) next_maintenance = now + std::chrono::seconds{30};
      });
  context.runtime = std::make_unique<IpcServer>(
      *context.request_coordinator, context.fatal_errors, *context.ownership, "",
      *context.runtime_limits, [&context] {
        return !context.recovery_system ||
               (!context.recovery_system->restricted() &&
                context.coordinator->status() == storage::CatalogStatus::Ready);
      });
  auto broadcast = [&context](const PushNotification& event) {
    if (context.runtime) context.runtime->publish(event);
  };
  if (context.recovery_system)
    context.recovery_system->set_restriction_observer([&context](bool restricted) noexcept {
      try {
        if (context.runtime)
          context.runtime->publish(PushNotification{AvailabilityChangeNotice{
              !restricted && context.coordinator->status() == storage::CatalogStatus::Ready
                  ? SharedAvailability::Ready
                  : SharedAvailability::Unavailable}});
      } catch (...) {
        context.fatal_errors.report(std::current_exception());
      }
    });
  context.edit_locks->set_lock_observer([broadcast, &context](const core::Id& id) {
    try {
      broadcast(PushNotification{EditLockChangeNotice{id}});
    } catch (...) {
      context.fatal_errors.report(std::current_exception());
    }
  });
  context.coordinator->maintenance().set_refresh_observer(
      [broadcast, &context](const RefreshScope& scope) {
        try {
          broadcast(PushNotification{CatalogChangeNotice{scope, true}});
        } catch (...) {
          context.fatal_errors.report(std::current_exception());
        }
      });
  context.coordinator->set_change_observer(
      [broadcast, &context](const storage::CatalogCoordinator::Change& change) {
        try {
          if (const auto* record =
                  std::get_if<storage::CatalogCoordinator::RecordChange>(&change.value)) {
            const DirectoryRef target = record->directory_id ? DirectoryRef{*record->directory_id}
                                                             : DirectoryRef{record->type};
            const bool moved = record->previous_location && *record->previous_location != target;
            const auto& id = record->id;
            broadcast(
                PushNotification{RecordChangeNotice{id, true, change.content || change.uncertain}});
            broadcast(PushNotification{
                CatalogChangeNotice{DirectoryScanScope{target, RefreshTraversal::Immediate}}});
            if (moved)
              broadcast(PushNotification{CatalogChangeNotice{
                  DirectoryScanScope{*record->previous_location, RefreshTraversal::Immediate}}});
          } else if (const auto* directory =
                         std::get_if<storage::CatalogCoordinator::DirectoryChange>(&change.value)) {
            const auto type = directory->kind == core::DirectoryKind::Document
                                  ? core::RecordType::Document
                                  : core::RecordType::Todo;
            broadcast(PushNotification{
                CatalogChangeNotice{DirectoryScanScope{type, RefreshTraversal::Immediate}}});
          } else if (const auto* status = std::get_if<storage::CatalogStatus>(&change.value)) {
            const auto availability =
                *status == storage::CatalogStatus::Ready &&
                        (!context.recovery_system || !context.recovery_system->restricted())
                    ? SharedAvailability::Ready
                : *status == storage::CatalogStatus::Inconsistent ? SharedAvailability::Inconsistent
                                                                  : SharedAvailability::Unavailable;
            broadcast(PushNotification{AvailabilityChangeNotice{availability}});
            // Uncertain authoritative effects may not have reached Catalog publication.
            if (change.uncertain)
              broadcast(PushNotification{CatalogChangeNotice{RepositoryScope{}, true}});
          } else
            broadcast(PushNotification{CatalogChangeNotice{RepositoryScope{}, true}});
        } catch (...) {
          context.fatal_errors.report(std::current_exception());
        }
      },
      [&context] { context.fatal_errors.report(std::current_exception()); });
  context.request_coordinator->start_recovery_poll();
  auto result = context.runtime->run();
  if (auto* error = std::get_if<IpcError>(&result)) {
    return record_backend_failure(context, {Phase::Serve, *error});
  }
  return BackendActionOutcome::Success;
}

namespace {
// Lifecycle owns execution shutdown, including partial IPC initialization failures.
void drain_backend_requests(BackendContext& context) {
  if (context.runtime) context.runtime->stop_admission();
  if (context.request_coordinator) context.request_coordinator->drain();
  if (context.runtime) context.runtime->wait_for_responses();
}
} // namespace

BackendActionOutcome Stopping(BackendContext& context) {
  bool failed = false;
  if (context.runtime)
    context.runtime->publish(
        PushNotification{AvailabilityChangeNotice{SharedAvailability::Stopping}});
  drain_backend_requests(context);
  if (context.runtime) {
    for (auto& error : context.fatal_errors.take_failures()) {
      std::visit(
          [&](auto& cause) {
            record_backend_failure(context, {Phase::Stopping, std::move(cause)});
          },
          error);
      failed = true;
    }
  }
  if (context.ownership) {
    context.ownership->stop_listening();
  }
  return failed ? BackendActionOutcome::Failure : BackendActionOutcome::Success;
}

BackendActionOutcome Report(BackendContext& context) {
  // Failures can bypass Stopping. Settle accepted work while preserving streams.
  if (context.runtime || context.request_coordinator) {
    try {
      drain_backend_requests(context);
    } catch (...) {
      // Operation exceptions are already contained by the executor. Retain an
      // unexpected preparation failure without skipping the reporting action.
      // Do not claim execution stopped: Finish must retry before finalization.
      record_backend_failure(context, {Phase::Report, std::current_exception()});
    }
    for (auto& error : context.fatal_errors.take_failures()) {
      std::visit(
          [&](auto& cause) { record_backend_failure(context, {Phase::Report, std::move(cause)}); },
          error);
    }
  }
  if (context.runtime && !context.diagnostics.empty()) {
    // Report owns fatal shared-service reporting. Never broadcast raw diagnostics,
    // Entry paths, parser text or another Frontend's operation failure.
    context.runtime->publish(PushNotification{AvailabilityChangeNotice{
        SharedAvailability::Fatal,
        ApplicationError{
            ErrorCategory::ApplicationUnavailable,
            ErrorReason::BackendUnavailable,
            "The Backend encountered an unrecoverable service failure and is stopping.",
            {ErrorAction::Reconnect, ErrorAction::Dismiss}}}});
  }

  // Report is blocking: Finish may close sessions only after delivery completes,
  // a recipient fails, or the configured delivery timeout expires.
  if (context.runtime) context.runtime->wait_for_push_delivery();

  // Preserve startup rejection where IPC exists. Final reporting to active
  // Frontends and pre-IPC bootstrap delivery await the designer's protocol.
  if (!context.initialized && !context.runtime && context.ownership) {
    const auto failure = context.diagnostics.empty()
                             ? "Backend startup failed"
                             : diagnostic_message(context.diagnostics.front());
    RequestCoordinator reporting_coordinator(
        context.runtime_limits->requests, context.runtime_limits->access_workers,
        [&context](std::exception_ptr error) { context.fatal_errors.report(error); });
    IpcServer reporting(reporting_coordinator, context.fatal_errors, *context.ownership, failure,
                        *context.runtime_limits);
    auto result = reporting.run();
    if (auto* error = std::get_if<IpcError>(&result)) {
      record_backend_failure(context, {Phase::Report, *error});
    }
  }
  return BackendActionOutcome::Success;
}

BackendActionOutcome Finish(BackendContext& context) {
  bool failed = false;
  // Also drain when an exception bypassed Stopping. No operation may retain
  // Storage references when explicit, fallible Catalog finalization starts.
  drain_backend_requests(context);
  if (context.runtime) {
    context.runtime->close_connections();
    for (auto& error : context.fatal_errors.take_failures()) {
      std::visit(
          [&](auto& cause) { record_backend_failure(context, {Phase::Finish, std::move(cause)}); },
          error);
      failed = true;
    }
    context.runtime.reset();
  }
  // Also stop admission when an error bypassed Stopping. Keep Repo locks until
  // explicit session finalization has been attempted and resources released.
  if (context.ownership) {
    context.ownership->stop_listening();
  }
  auto cleanup_error = [&](BackendDiagnostic diagnostic) {
    record_backend_failure(context, std::move(diagnostic));
    // Already logged at the retention boundary; do not reenter Report or send
    // a second IPC report. Logging failure cannot prevent resource release.
  };
  const bool unresolved_recovery = context.recovery_system && context.recovery_system->restricted();
  context.request_coordinator.reset();
  context.edit_locks.reset();
  if (context.recovery_system) {
    auto result = context.recovery_system->finalize();
    if (auto* error = std::get_if<recovery::JournalError>(&result)) {
      cleanup_error({Phase::Finish, *error});
      // A live handle prevents safe service finalization. Retain Storage,
      // Marker and ownership so the lifecycle owner can retry after release.
      return BackendActionOutcome::Failure;
    }
    context.recovery_system.reset();
  }
  try {
    // Failed startup must retain its Marker, not certify an incomplete Index.
    if (!unresolved_recovery &&
        (context.initialized ||
         (context.coordinator && context.coordinator->status() == storage::CatalogStatus::Ready))) {
      auto result = context.coordinator->finish_session();
      if (auto* error = std::get_if<storage::CoordinatorError>(&result)) {
        failed = true;
        cleanup_error({Phase::Finish, *error});
      }
    }
  } catch (...) {
    failed = true;
    cleanup_error({Phase::Finish, std::current_exception()});
  }
  context.coordinator.reset();
  context.repository.reset();
  context.ownership.reset();
  return failed ? BackendActionOutcome::Failure : BackendActionOutcome::Success;
}

BackendStateMachine::Handlers register_backend_states(BackendContext& context) {
  return {{
      [&] { return Bootstrap(context); },
      [&] { return Serve(context); },
      [&] { return Stopping(context); },
      [&] { return Report(context); },
      [&] { return Finish(context); },
  }};
}

void retain_backend_notification_failures(BackendContext& context,
                                          const BackendStateMachine& machine) {
  // A diagnostic callback failure cannot prevent Finish. These exceptional
  // notification failures are retained locally after lifecycle completion.
  for (const auto& failure : machine.failed_notifications()) {
    record_backend_failure(context, {failure.phase, failure.original, failure.original_time});
    record_backend_failure(context,
                           {failure.phase, failure.notification_error, failure.notification_time});
  }
  // PushNotification failures are collected late; restore occurrence order so an
  // earlier service failure remains primary even if cleanup also failed.
  std::stable_sort(
      context.diagnostics.begin(), context.diagnostics.end(),
      [](const auto& left, const auto& right) { return left.occurred_at < right.occurred_at; });
}

std::string diagnostic_message(const BackendDiagnostic& diagnostic) {
  return std::visit(
      [&](const auto& error) -> std::string {
        using Error = std::decay_t<decltype(error)>;
        if constexpr (std::is_same_v<Error, std::exception_ptr>) {
          try {
            if (error) std::rethrow_exception(error);
          } catch (const std::exception& exception) {
            return std::string("Backend lifecycle exception: ") + exception.what();
          } catch (...) {
            return "Unknown Backend lifecycle exception";
          }
          return "Empty Backend exception diagnostic";
        } else {
          std::string message = error.message;
          if constexpr (std::is_same_v<Error, storage::CoordinatorError>) {
            if (diagnostic.phase == Phase::Bootstrap) {
              message = "Backend initialization failed: " + message;
            }
          } else if constexpr (!std::is_same_v<Error, recovery::JournalError>) {
            if (error.system_error) message += ": " + error.system_error.message();
          }
          return message;
        }
      },
      diagnostic.error);
}

BackendActionOutcome record_backend_failure(BackendContext& context, BackendDiagnostic diagnostic) {
  // Never log arbitrary error messages, exception text, paths or payloads:
  // parser/codec errors can include sensitive user-controlled Entry content.
  // Retain the full typed diagnostic separately for the existing error protocol.
  try {
    static constexpr const char* phases[] = {"Bootstrap", "Serve", "Stopping", "Report", "Finish"};
    const auto* phase = phases[static_cast<std::size_t>(diagnostic.phase)];
    const auto* priority = context.diagnostics.empty() ? "primary" : "secondary";
    std::visit(
        [&](const auto& error) {
          using Error = std::decay_t<decltype(error)>;
          if constexpr (std::is_same_v<Error, std::exception_ptr>) {
            SPDLOG_CRITICAL("Backend {} exception during {} (details retained internally)",
                            priority, phase);
          } else if constexpr (std::is_same_v<Error, storage::CoordinatorError>) {
            SPDLOG_ERROR("Backend {} failure during {}: CoordinatorError code={} storage_code={} "
                         "file_code={} read_code={} codec_code={} system_error={}",
                         priority, phase, static_cast<int>(error.code),
                         error.storage_error ? static_cast<int>(error.storage_error->code) : -1,
                         error.file_error ? static_cast<int>(error.file_error->code) : -1,
                         error.binary_error ? static_cast<int>(error.binary_error->code) : -1,
                         error.codec_error ? static_cast<int>(error.codec_error->code) : -1,
                         error.file_error     ? error.file_error->system_error.value()
                         : error.binary_error ? error.binary_error->system_error.value()
                                              : 0);
          } else if constexpr (std::is_same_v<Error, recovery::JournalError>) {
            SPDLOG_ERROR("Backend {} failure during {}: JournalError code={} persistence={}",
                         priority, phase, static_cast<int>(error.code),
                         static_cast<int>(error.evidence.persistence));
          } else {
            const auto* type = std::is_same_v<Error, config::ConfigurationError>
                                   ? "ConfigurationError"
                               : std::is_same_v<Error, ProcessError> ? "ProcessError"
                                                                     : "IpcError";
            if constexpr (std::is_same_v<Error, ProcessError>) {
              if (error.code == ProcessErrorCode::AlreadyOwned) {
                SPDLOG_WARN("Backend ownership already held by another process");
                return;
              }
            }
            SPDLOG_ERROR("Backend {} failure during {}: {} code={} system_error={}", priority,
                         phase, type, static_cast<int>(error.code), error.system_error.value());
          }
        },
        diagnostic.error);
  } catch (...) {
    // Logging is independent of diagnostic retention and lifecycle transitions.
  }
  context.diagnostics.push_back(std::move(diagnostic));
  if (context.exit_code == 0) {
    context.exit_code = 1;
  }
  return BackendActionOutcome::Failure;
}

} // namespace folio::application::internal
