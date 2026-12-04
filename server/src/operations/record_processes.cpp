#include <folio/persistence/persistence.hpp>
#include "operations/record_processes.hpp"

#include "operations/access_instructions.hpp"
#include "operations/catalog_instructions.hpp"
#include "operations/edit_locks.hpp"
#include "operations/write_instructions.hpp"
#include "operations/move_instructions.hpp"
#include "operations/mutation_errors.hpp"
#include "runtime/invariant_error.hpp"
#include "recovery/system.hpp"
#include "codec/move_recovery.hpp"
#include "codec/record_write_recovery.hpp"
#include "operations/record_write_recovery.hpp"
#include "storage/catalog_coordinator.hpp"
#include "storage/metadata_catalog.hpp"
#include "storage/normal_repository.hpp"
#include <folio/content/semantic_parser.hpp>

#include <algorithm>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>

namespace folio::application::internal {
/// Trusted dispatch bridge; deliberately defined only in this implementation.
struct InstructionHandlers {
  static std::shared_ptr<const InstructionContracts>
  contracts(InstructionPlanner plan, InstructionHandler execute,
            std::function<void(const AuthoritativeEffect&)> abandon_move,
            std::function<core::Result<std::monostate, ApplicationError>(const Command&,
                                                                         const ExecutionContext&)>
                validate_journal) {
    auto contracts = std::make_shared<InstructionContracts>();
    contracts->plan = std::move(plan);
    contracts->execute = std::move(execute);
    contracts->abandon_move = std::move(abandon_move);
    contracts->validate_journal = std::move(validate_journal);
    return contracts;
  }
  static core::Result<PublishedMove, ApplicationError>
  publish_move(core::storage::NormalRepository& repository,
               const PublishRecordDestination& instruction,
               core::storage::CatalogCoordinator& coordinator, AuthoritativeEffect& effect) {
    effect.status = AuthoritativeChangeStatus::NotApplied;
    auto authorized = validate_move(instruction, repository, coordinator);
    if (auto* error = std::get_if<ApplicationError>(&authorized)) return *error;
    // Allocate identity before native work; no allocation after publication may
    // prevent scope cleanup from recognizing this compound mutation.
    auto identity = std::make_shared<int>(0);
    effect.move_publication = identity;
    std::optional<core::storage::NormalRepository::MoveInformation> protection;
    if (instruction.source != instruction.destination) {
      if (!instruction.protection_ticket || !recovery::RecoverySystem::current())
        return ApplicationError{ErrorCategory::ApplicationUnavailable,
                                ErrorReason::NotImplemented,
                                "Move requires durable Recovery protection",
                                {}};
      if (!recovery::RecoverySystem::instance().claimed(*instruction.protection_ticket, false))
        return ApplicationError{ErrorCategory::TargetUnavailable,
                                ErrorReason::LockConflict,
                                "Move protection is not owned by this active execution",
                                {}};
      auto acquired =
          recovery::RecoverySystem::instance().journal().access(*instruction.protection_ticket);
      if (auto* error = std::get_if<recovery::JournalError>(&acquired))
        return ApplicationError{
            ErrorCategory::FilesystemFailure, ErrorReason::IoFailure, error->message, {}};
      auto history = std::get<recovery::Ticket>(acquired).history();
      if (auto* error = std::get_if<recovery::JournalError>(&history))
        return ApplicationError{
            ErrorCategory::FilesystemFailure, ErrorReason::IoFailure, error->message, {}};
      const auto& value = std::get<recovery::TicketHistory>(history);
      if (value.closed || value.events.size() != 1 ||
          value.events.front().dispatch_key != codec::move_recovery::dispatch_key)
        return ApplicationError{ErrorCategory::AuthoritativeDataProblem,
                                ErrorReason::InvalidData,
                                "Invalid Move protection Ticket",
                                {}};
      auto decoded = codec::move_recovery::decode(value.events.front().information);
      if (auto* error = std::get_if<codec::move_recovery::Error>(&decoded))
        return ApplicationError{
            ErrorCategory::AuthoritativeDataProblem, ErrorReason::InvalidData, error->message, {}};
      protection = std::get<codec::move_recovery::Information>(std::move(decoded));
    }
    std::optional<core::storage::RepositoryMutationError> persistence_failure;
    auto result = folio::application::internal::publish_move(
        instruction, coordinator.update_callback<core::storage::DocumentMetadata>(false),
        coordinator.update_callback<core::storage::TodoMetadata>(false), &persistence_failure,
        protection ? &*protection : nullptr, repository, coordinator);
    if (auto* error = std::get_if<ApplicationError>(&result)) {
      effect.status = AuthoritativeChangeStatus::NotApplied;
      effect.move_finished = true;
      if (persistence_failure) {
        auto translated = repository_mutation_failure(*persistence_failure, effect.evidence, true);
        effect.status = translated.status;
        effect.evidence = std::move(translated.evidence);
      }
      return *error;
    }
    PublishedMove publication{
        std::get<core::storage::NormalRepository::PublishedRecord>(std::move(result)),
        std::move(identity)};
    effect.move_publication = publication.identity();
    if (publication.publication().source() != publication.publication().destination()) {
      effect.status = AuthoritativeChangeStatus::PartiallyApplied;
      effect.evidence.steps[0].observation = StepObservation::DurabilityConfirmed;
    } else
      effect.status = AuthoritativeChangeStatus::NotApplied;
    return publication;
  }
  static PublishedMove recovered(core::storage::NormalRepository::PublishedRecord native,
                                 std::shared_ptr<const void> identity) {
    return PublishedMove{std::move(native), std::move(identity), true};
  }
};
namespace {
namespace storage = core::storage;

using CatalogViewProvider = std::function<storage::MetadataCatalogView()>;
using Declarations = std::vector<content::OwnershipDeclaration>;

template <class T>
constexpr bool creates =
    std::is_same_v<T, CreateLogRequest> || std::is_same_v<T, CreateDocumentRequest> ||
    std::is_same_v<T, CreateTodoRequest> || std::is_same_v<T, CreateDirectoryRequest>;
template <class T>
constexpr bool update_request =
    std::is_same_v<T, UpdateLogRequest> || std::is_same_v<T, UpdateDocumentRequest> ||
    std::is_same_v<T, UpdateTodoRequest>;
template <class T> constexpr bool public_mutation = std::is_constructible_v<MutationPayload, T>;
template <class T>
constexpr bool backend_private =
    std::is_same_v<T, InspectPlacement> || std::is_same_v<T, InspectExistence> ||
    std::is_same_v<T, LoadRecordRequest> || std::is_same_v<T, InspectOwnershipSnapshot> ||
    std::is_same_v<T, InspectExistenceBatch> || std::is_same_v<T, PersistMutation> ||
    std::is_same_v<T, PublishRecordDestination> || std::is_same_v<T, RemoveMovedSource> ||
    std::is_same_v<T, SynchronizeMovedRecord> || std::is_same_v<T, OpenJournalTicket> ||
    std::is_same_v<T, AccessJournalTicket> || std::is_same_v<T, ReadJournalHistory> ||
    std::is_same_v<T, AppendJournalInformation> || std::is_same_v<T, CloseJournalTicket> ||
    std::is_same_v<T, InspectMoveProtection> || std::is_same_v<T, DiscoverRecoveryTicket> ||
    std::is_same_v<T, ContinueMoveDestination> || std::is_same_v<T, ContinueEntryWrite> ||
    std::is_same_v<T, EnsureRecoveryCatalog>;

ApplicationError failure(ErrorReason reason, std::string message,
                         ErrorCategory category = ErrorCategory::InvalidRequest) {
  return {category, reason, std::move(message), {ErrorAction::Dismiss}};
}

ResourceRequirement ownership(ResourceAccess access) {
  return {{ResourceKind::Ownership, {}}, access};
}
ResourceRequirement placement(core::RecordType type, std::optional<core::Id> directory,
                              ResourceAccess access) {
  return {{ResourceKind::Placement, std::to_string(static_cast<unsigned>(type)) + ":" +
                                        (directory ? directory->to_string() : "root")},
          access};
}
void require_directory(ResourceSet& resources, std::optional<core::Id> directory) {
  if (directory) resources.push_back(entry_resource(directory->to_string(), ResourceAccess::Read));
}
DirectoryRef logical_location(core::RecordType type, std::optional<core::Id> directory) {
  return directory ? DirectoryRef{*directory} : DirectoryRef{type};
}

core::Id persisted_target(const PersistMutation& value, const ExecutionContext& context) {
  return std::visit(
      [&](const auto& mutation) -> core::Id {
        using M = std::decay_t<decltype(mutation)>;
        if constexpr (creates<M>) {
          if (!context.allocated_id)
            throw std::logic_error("Persisted Create has no allocated identity");
          return *context.allocated_id;
        } else
          return mutation.id;
      },
      value.mutation);
}

core::Result<std::monostate, ApplicationError> validate_persist(const PersistMutation&,
                                                                const ExecutionContext&,
                                                                storage::NormalRepository&,
                                                                storage::CatalogCoordinator&);

std::optional<core::Id> command_target(const Command& command, const ExecutionContext& context) {
  return std::visit(
      [&](const auto& value) -> std::optional<core::Id> {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, PersistMutation>)
          return persisted_target(value, context);
        else if constexpr (creates<T>)
          return context.allocated_id;
        else if constexpr (requires { value.id; })
          return value.id;
        else
          return {};
      },
      command);
}
bool moving(const Command& command) {
  return std::visit(
      [](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        return std::is_same_v<T, MoveCommand> || std::is_same_v<T, PublishRecordDestination>;
      },
      command);
}
bool authoritative_mutation(const Command& command) {
  return std::visit(
      [](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        return public_mutation<T> || std::is_same_v<T, ContinueMoveDestination> ||
               std::is_same_v<T, RemoveMovedSource> || std::is_same_v<T, SynchronizeMovedRecord> ||
               std::is_same_v<T, MoveCommand> || std::is_same_v<T, PersistMutation> ||
               std::is_same_v<T, PublishRecordDestination>;
      },
      command);
}
core::RecordType evidence_type(const Command& command, const storage::MetadataCatalogView& view) {
  return std::visit(
      [&](const auto& value) -> core::RecordType {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, CreateLogRequest> || std::is_same_v<T, UpdateLogRequest>)
          return core::RecordType::Log;
        else if constexpr (std::is_same_v<T, CreateDocumentRequest> ||
                           std::is_same_v<T, UpdateDocumentRequest>)
          return core::RecordType::Document;
        else if constexpr (std::is_same_v<T, CreateTodoRequest> ||
                           std::is_same_v<T, UpdateTodoRequest> ||
                           std::is_same_v<T, SetTodoStatusRequest>)
          return core::RecordType::Todo;
        else if constexpr (std::is_same_v<T, CreateDirectoryRequest>)
          return value.kind == core::DirectoryKind::Document ? core::RecordType::Document
                                                             : core::RecordType::Todo;
        else if constexpr (std::is_same_v<T, PublishRecordDestination>)
          return value.type;
        else if constexpr (std::is_same_v<T, PersistMutation>) {
          return std::visit(
              [](const auto& mutation) {
                using M = std::decay_t<decltype(mutation)>;
                if constexpr (std::is_same_v<M, CreateLogRequest> ||
                              std::is_same_v<M, UpdateLogRequest>)
                  return core::RecordType::Log;
                else if constexpr (std::is_same_v<M, CreateDocumentRequest> ||
                                   std::is_same_v<M, UpdateDocumentRequest>)
                  return core::RecordType::Document;
                else
                  return core::RecordType::Todo;
              },
              value.mutation);
        } else if constexpr (requires { value.id; }) {
          if (auto record = view.find_record(value.id)) return storage::record_type(*record);
        }
        return core::RecordType::Log;
      },
      command);
}

MutationEvidence initial_evidence(const Command& command, const ExecutionContext& context,
                                  const storage::MetadataCatalogView& view) {
  const auto id = command_target(command, context);
  if (!id) throw std::logic_error("Mutation instruction has no resolved Entry identity");
  MutationEvidence evidence{*id, {}, {}, {}};
  evidence.steps = moving(command)
                       ? std::vector<MutationStepEvidence>{{MutationStep::CreateDestination,
                                                            StepObservation::NotAttempted},
                                                           {MutationStep::RemoveSource,
                                                            StepObservation::NotAttempted}}
                       : std::vector<MutationStepEvidence>{
                             {MutationStep::WriteEntry, StepObservation::NotAttempted}};
  const auto type = evidence_type(command, view);
  std::visit(
      [&](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, PublishRecordDestination>) {
          evidence.source = logical_location(value.type, value.source);
          evidence.destination = logical_location(value.type, value.destination);
        } else if constexpr (std::is_same_v<T, CreateLogRequest>) {
          evidence.destination = core::RecordType::Log;
        } else if constexpr (std::is_same_v<T, CreateDocumentRequest> ||
                             std::is_same_v<T, CreateTodoRequest>) {
          evidence.destination = logical_location(type, value.directory_id);
        } else if constexpr (std::is_same_v<T, CreateDirectoryRequest>) {
          evidence.destination = logical_location(type, {});
        } else if constexpr (std::is_same_v<T, MoveCommand>) {
          // PublishRecordDestination records the concrete source/destination.
        } else if constexpr (requires { value.id; }) {
          if (auto record = view.find_record(value.id)) {
            std::optional<core::Id> directory;
            if (storage::record_type(*record) != core::RecordType::Log)
              directory = std::visit(
                  [](const auto& item) -> std::optional<core::Id> {
                    if constexpr (requires { item.metadata.directory_id; })
                      return item.metadata.directory_id;
                    return {};
                  },
                  *record);
            evidence.source = logical_location(storage::record_type(*record), directory);
            if constexpr (!std::is_same_v<T, RenameDirectoryRequest>)
              evidence.destination = evidence.source;
          }
        }
      },
      command);
  return evidence;
}

core::Result<InstructionPlan, ApplicationError>
plan_command(const Command& command, const ExecutionContext& context,
             storage::CatalogCoordinator& coordinator) {
  if (const auto* open = std::get_if<OpenJournalTicket>(&command);
      open && open->dispatch_key == codec::move_recovery::dispatch_key) {
    auto decoded = codec::move_recovery::decode(open->information);
    if (auto* error = std::get_if<codec::move_recovery::Error>(&decoded))
      return failure(ErrorReason::InvalidData, error->message);
    const auto& info = std::get<codec::move_recovery::Information>(decoded);
    auto planned = plan_command(
        Command{PublishRecordDestination{info.id, info.type, info.source, info.destination,
                                         info.modified, info.source_revision}},
        context, coordinator);
    if (auto* plan = std::get_if<InstructionPlan>(&planned)) plan->initial_effect.reset();
    return planned;
  }
  if (const auto* inspect = std::get_if<InspectMoveProtection>(&command)) {
    auto child = plan_command(Command{inspect->move}, context, coordinator);
    if (auto* contract = std::get_if<InstructionPlan>(&child)) contract->initial_effect.reset();
    return child;
  }
  if (authoritative_mutation(command) && !context.mutation_id)
    return failure(ErrorReason::InvalidMutation, "Mutation missing correlation identity");
  const bool create = std::visit(
      [](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, PersistMutation>)
          return std::visit(
              [](const auto& mutation) { return creates<std::decay_t<decltype(mutation)>>; },
              value.mutation);
        else
          return creates<T>;
      },
      command);
  if (create && !context.allocated_id)
    return failure(ErrorReason::InvalidMutation, "Managed create missing allocated identity");

  const bool control = std::visit(
      [](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        return std::is_same_v<T, AcquireEditRequest> || std::is_same_v<T, ReleaseEditRequest>;
      },
      command);
  if (control && !context.session)
    return failure(ErrorReason::EditLockRequired, "Editing control requires a real session",
                   ErrorCategory::TargetUnavailable);

  const auto state = coordinator.read_state();
  InstructionPlan plan;
  std::visit(
      [&](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, BrowseRequest> || std::is_same_v<T, QueryRecordsRequest> ||
                      std::is_same_v<T, ListDirectoriesRequest> ||
                      std::is_same_v<T, AcquireEditRequest> ||
                      std::is_same_v<T, ReleaseEditRequest>) {
          plan.purpose = RequestPurpose::Access;
        } else if constexpr (std::is_same_v<T, LoadLogRequest> ||
                             std::is_same_v<T, LoadDocumentRequest> ||
                             std::is_same_v<T, LoadTodoRequest> ||
                             std::is_same_v<T, LoadDirectoryRequest> ||
                             std::is_same_v<T, InspectPlacement> ||
                             std::is_same_v<T, InspectExistence> ||
                             std::is_same_v<T, LoadRecordRequest>) {
          plan.resources.push_back(entry_resource(value.id.to_string(), ResourceAccess::Read));
        } else if constexpr (std::is_same_v<T, InspectOwnershipSnapshot>) {
          plan.resources.push_back(entry_resource(value.id.to_string(), ResourceAccess::Read));
          plan.resources.push_back(ownership(ResourceAccess::Read));
        } else if constexpr (std::is_same_v<T, InspectExistenceBatch>) {
          for (const auto& target : value.targets)
            plan.resources.push_back(entry_resource(target.id.to_string(), ResourceAccess::Read));
        } else if constexpr (std::is_same_v<T, CheckConsistencyRequest>) {
          plan.purpose = RequestPurpose::Check;
          plan.resources.push_back(ownership(ResourceAccess::Write));
        } else if constexpr (std::is_same_v<T, RefreshRequest>) {
          plan.purpose = RequestPurpose::Refresh;
          plan.resources.push_back(ownership(ResourceAccess::Write));
        } else if constexpr (std::is_same_v<T, InspectMoveProtection>) {
          auto child = plan_command(Command{value.move}, context, coordinator);
          if (auto* contract = std::get_if<InstructionPlan>(&child)) {
            plan = *contract;
            plan.initial_effect.reset();
          }
        } else if constexpr (std::is_same_v<T, ContinueEntryWrite>) {
          plan.purpose = RequestPurpose::Recovery;
          plan.resources.push_back(ownership(ResourceAccess::Write));
          plan.initial_effect =
              MutationEvidence{value.information.id,
                               {},
                               {},
                               {{MutationStep::WriteEntry, StepObservation::NotAttempted}}};
        } else if constexpr (std::is_same_v<T, ContinueMoveDestination>) {
          plan.purpose = RequestPurpose::Recovery;
          plan.resources.push_back(ownership(ResourceAccess::Write));
          const auto& info = value.information;
          plan.initial_effect =
              MutationEvidence{info.id,
                               logical_location(info.type, info.source),
                               logical_location(info.type, info.destination),
                               {{MutationStep::CreateDestination, StepObservation::NotAttempted},
                                {MutationStep::RemoveSource, StepObservation::NotAttempted}}};
        } else if constexpr (std::is_same_v<T, EnsureRecoveryCatalog>) {
          plan.purpose = RequestPurpose::Recovery;
          plan.resources.push_back(ownership(ResourceAccess::Write));
        } else if constexpr (std::is_same_v<T, MoveCommand>) {
          plan.composite_only = true;
        } else if constexpr (std::is_same_v<T, PersistMutation>) {
          const auto type = evidence_type(command, state.view);
          plan.purpose = RequestPurpose::Mutation;
          plan.resources.push_back(
              entry_resource(persisted_target(value, context).to_string(), ResourceAccess::Write));
          std::visit(
              [&](const auto& mutation) {
                using M = std::decay_t<decltype(mutation)>;
                const auto source = [&]() -> std::string_view {
                  if constexpr (std::is_same_v<M, CreateTodoRequest> ||
                                std::is_same_v<M, UpdateTodoRequest>)
                    return mutation.fields.notes;
                  else
                    return mutation.fields.content;
                }();
                for (const auto& declaration : content::parse(source).ownership)
                  plan.resources.push_back(
                      entry_resource(declaration.target.to_string(), ResourceAccess::Read));
                if constexpr (std::is_same_v<M, CreateLogRequest>) {
                  plan.resources.push_back(placement(type, {}, ResourceAccess::Write));
                } else if constexpr (std::is_same_v<M, CreateDocumentRequest> ||
                                     std::is_same_v<M, CreateTodoRequest>) {
                  plan.resources.push_back(
                      placement(type, mutation.directory_id, ResourceAccess::Write));
                  require_directory(plan.resources, mutation.directory_id);
                } else {
                  plan.resources.push_back(ownership(ResourceAccess::Read));
                  if (auto record = state.view.find_record(mutation.id)) {
                    const auto record_type = storage::record_type(*record);
                    std::optional<core::Id> directory;
                    if (record_type != core::RecordType::Log)
                      directory = std::visit(
                          [](const auto& item) -> std::optional<core::Id> {
                            if constexpr (requires { item.metadata.directory_id; })
                              return item.metadata.directory_id;
                            return {};
                          },
                          *record);
                    plan.resources.push_back(
                        placement(record_type, directory, ResourceAccess::Read));
                    require_directory(plan.resources, directory);
                  }
                  if (auto owner = state.view.owner(mutation.id))
                    plan.resources.push_back(
                        entry_resource(owner->to_string(), ResourceAccess::Read));
                }
                if constexpr (std::is_same_v<M, CreateLogRequest> ||
                              std::is_same_v<M, CreateDocumentRequest> ||
                              std::is_same_v<M, CreateTodoRequest>)
                  plan.resources.push_back(ownership(ResourceAccess::Write));
              },
              value.mutation);
          plan.initial_effect = initial_evidence(command, context, state.view);
        } else if constexpr (std::is_same_v<T, RemoveMovedSource> ||
                             std::is_same_v<T, SynchronizeMovedRecord>) {
          const auto& publication = value.move.publication();
          plan.purpose = RequestPurpose::Mutation;
          plan.resources.push_back(
              entry_resource(publication.id().to_string(), ResourceAccess::Write));
          plan.resources.push_back(ownership(ResourceAccess::Read));
          plan.resources.push_back(
              placement(publication.type(), publication.source(), ResourceAccess::Write));
          plan.resources.push_back(
              placement(publication.type(), publication.destination(), ResourceAccess::Write));
          require_directory(plan.resources, publication.source());
          require_directory(plan.resources, publication.destination());
          if (value.move.recovery_execution()) {
            plan.purpose = RequestPurpose::Recovery;
            plan.resources = {ownership(ResourceAccess::Write)};
          }
          plan.move_continuation = value.move.identity();
        } else if constexpr (std::is_same_v<T, PublishRecordDestination>) {
          plan.purpose = RequestPurpose::Mutation;
          plan.resources.push_back(entry_resource(value.id.to_string(), ResourceAccess::Write));
          plan.resources.push_back(ownership(ResourceAccess::Read));
          auto actual_type = value.type;
          auto actual_source = value.source;
          if (auto record = state.view.find_record(value.id)) {
            actual_type = storage::record_type(*record);
            actual_source = std::visit(
                [](const auto& item) -> std::optional<core::Id> {
                  if constexpr (requires { item.metadata.directory_id; })
                    return item.metadata.directory_id;
                  return {};
                },
                *record);
          }
          plan.resources.push_back(placement(actual_type, actual_source, ResourceAccess::Write));
          plan.resources.push_back(
              placement(actual_type, value.destination, ResourceAccess::Write));
          require_directory(plan.resources, actual_source);
          require_directory(plan.resources, value.destination);
          plan.initial_effect = initial_evidence(command, context, state.view);
        } else if constexpr (std::is_same_v<T, CreateLogRequest> ||
                             std::is_same_v<T, CreateDocumentRequest> ||
                             std::is_same_v<T, CreateTodoRequest>) {
          plan.composite_only = true;
        } else if constexpr (std::is_same_v<T, CreateDirectoryRequest>) {
          const auto type = evidence_type(command, state.view);
          plan.purpose = RequestPurpose::Mutation;
          plan.resources.push_back(
              entry_resource(context.allocated_id->to_string(), ResourceAccess::Write));
          plan.resources.push_back(placement(type, {}, ResourceAccess::Write));
          plan.initial_effect = initial_evidence(command, context, state.view);
        } else if constexpr (update_request<T> || std::is_same_v<T, SetTodoStatusRequest>) {
          if constexpr (update_request<T>) {
            plan.composite_only = true;
          } else {
            plan.purpose = RequestPurpose::Mutation;
            plan.resources.push_back(entry_resource(value.id.to_string(), ResourceAccess::Write));
            plan.resources.push_back(ownership(ResourceAccess::Read));
            if (auto record = state.view.find_record(value.id)) {
              const auto type = storage::record_type(*record);
              std::optional<core::Id> directory;
              if (type != core::RecordType::Log)
                directory = std::visit(
                    [](const auto& item) -> std::optional<core::Id> {
                      if constexpr (requires { item.metadata.directory_id; })
                        return item.metadata.directory_id;
                      return {};
                    },
                    *record);
              plan.resources.push_back(placement(type, directory, ResourceAccess::Read));
              require_directory(plan.resources, directory);
            }
            if (auto owner = state.view.owner(value.id))
              plan.resources.push_back(entry_resource(owner->to_string(), ResourceAccess::Read));
            plan.initial_effect = initial_evidence(command, context, state.view);
          }
        } else if constexpr (std::is_same_v<T, RenameDirectoryRequest>) {
          plan.purpose = RequestPurpose::Mutation;
          plan.resources.push_back(entry_resource(value.id.to_string(), ResourceAccess::Write));
          if (auto directory = state.view.find_directory(value.id)) {
            const auto type = directory->metadata.kind == core::DirectoryKind::Document
                                  ? core::RecordType::Document
                                  : core::RecordType::Todo;
            plan.resources.push_back(placement(type, {}, ResourceAccess::Read));
          }
          plan.initial_effect = initial_evidence(command, context, state.view);
        }
      },
      command);

  const bool editor = std::visit(
      [](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        if constexpr (requires { value.editor; })
          return value.editor;
        else
          return false;
      },
      command);
  if (editor && !context.session)
    return failure(ErrorReason::EditLockRequired, "Editor Save requires a real session",
                   ErrorCategory::TargetUnavailable);
  return plan;
}

bool mutation_steps(const Command& command, const MutationEvidence& evidence) {
  return moving(command) && evidence.source != evidence.destination;
}
void record_mutation_result(AuthoritativeEffect* effect, const NormalMutationResponse& response,
                            bool move) {
  if (!effect) throw std::logic_error("Mutation executed without an effect slot");
  if (const auto* failed = std::get_if<MutationFailure>(&response.result)) {
    effect->status = failed->status;
    effect->evidence = failed->evidence;
    return;
  }
  effect->status = AuthoritativeChangeStatus::Applied;
  effect->evidence.steps =
      move ? std::vector<MutationStepEvidence>{{MutationStep::CreateDestination,
                                                StepObservation::DurabilityConfirmed},
                                               {MutationStep::RemoveSource,
                                                StepObservation::DurabilityConfirmed}}
           : std::vector<MutationStepEvidence>{
                 {MutationStep::WriteEntry, StepObservation::DurabilityConfirmed}};
}

template <class T>
core::Result<NormalMutationResponse, ApplicationError>
run_mutation(const T& operation, const ExecutionContext& context, EditLocks& edit_locks,
             storage::NormalRepository& repository, storage::CatalogCoordinator& coordinator,
             AuthoritativeEffect* effect, bool move, JournalEffect* journal = nullptr) {
  if (!context.mutation_id)
    return failure(ErrorReason::InvalidMutation, "Mutation missing correlation identity");
  try {
    auto value = [&]() -> NormalMutationResponse {
      if constexpr (std::is_same_v<T, MoveRecordRequest> ||
                    std::is_same_v<T, MoveDocumentRequest> || std::is_same_v<T, MoveTodoRequest>)
        throw InvariantError("Move requires its Composite Command");
      else
        return persist_entry(operation, *context.mutation_id, context.session, context.allocated_id,
                             journal, effect, repository, coordinator, edit_locks);
    }();
    record_mutation_result(effect, value, move);
    return value;
  } catch (InvariantError& defect) {
    if (defect.persistence && effect) {
      auto translated = repository_mutation_failure(*defect.persistence, effect->evidence, move);
      effect->status = translated.status;
      effect->evidence = std::move(translated.evidence);
    }
    throw;
  }
}

template <class Value, class Request>
core::Result<Value, ApplicationError> access_value(storage::NormalRepository& repository,
                                                   storage::CatalogCoordinator& coordinator,
                                                   const Request& request) {
  return access_record(request, repository, coordinator.read_state());
}

core::Result<Placement, ApplicationError>
inspect_placement(const InspectPlacement& instruction, storage::NormalRepository& repository,
                  storage::CatalogCoordinator& coordinator) {
  const auto state = coordinator.read_state();
  auto record = state.view.find_record(instruction.id);
  if (!record && state.view.find_directory(instruction.id))
    return failure(ErrorReason::WrongRecordType, "Directory is not a movable Record",
                   ErrorCategory::TargetUnavailable);
  if (!record)
    return failure(ErrorReason::NotFound, "Record unavailable", ErrorCategory::TargetUnavailable);
  const auto type = storage::record_type(*record);
  if (type == core::RecordType::Document) {
    auto loaded = access_value<Annotated<core::Document::Snapshot>>(
        repository, coordinator, LoadDocumentRequest{instruction.id});
    if (auto* error = std::get_if<ApplicationError>(&loaded)) return *error;
    const auto& value = std::get<Annotated<core::Document::Snapshot>>(loaded);
    if (!value.revision) throw std::logic_error("Authoritative Load has no Revision");
    return Placement{type, value.value.directory_id, *value.revision};
  }
  if (type == core::RecordType::Todo) {
    auto loaded = access_value<Annotated<core::Todo::Snapshot>>(repository, coordinator,
                                                                LoadTodoRequest{instruction.id});
    if (auto* error = std::get_if<ApplicationError>(&loaded)) return *error;
    const auto& value = std::get<Annotated<core::Todo::Snapshot>>(loaded);
    if (!value.revision) throw std::logic_error("Authoritative Load has no Revision");
    return Placement{type, value.value.directory_id, *value.revision};
  }
  auto loaded = access_value<Annotated<core::Log::Snapshot>>(repository, coordinator,
                                                             LoadLogRequest{instruction.id});
  if (auto* error = std::get_if<ApplicationError>(&loaded)) return *error;
  const auto& value = std::get<Annotated<core::Log::Snapshot>>(loaded);
  if (!value.revision) throw std::logic_error("Authoritative Load has no Revision");
  return Placement{type, {}, *value.revision};
}

core::Result<bool, ApplicationError> inspect_existence(const InspectExistence& instruction,
                                                       storage::NormalRepository& repository) {
  auto located = repository.locate_record(instruction.type, instruction.id);
  if (std::holds_alternative<std::filesystem::path>(located)) return true;
  if (auto* problem = std::get_if<persistence::FileError>(&located)) {
    if (problem->system_error == std::errc::no_such_file_or_directory) return false;
    return failure(ErrorReason::IoFailure, "Unable to inspect Ownership target",
                   ErrorCategory::FilesystemFailure);
  }
  if (auto* problem = std::get_if<storage::StorageError>(&located);
      problem && problem->code == storage::StorageErrorCode::DuplicateId)
    return failure(ErrorReason::IdentityConflict, "Ownership target identity conflicts",
                   ErrorCategory::AuthoritativeDataProblem);
  return failure(ErrorReason::InvalidData, "Unable to verify Ownership target",
                 ErrorCategory::AuthoritativeDataProblem);
}

core::Result<LoadedRecord, ApplicationError>
load_record_unprotected(core::RecordType type, const core::Id& id,
                        storage::NormalRepository& repository,
                        storage::CatalogCoordinator& coordinator) {
  if (type == core::RecordType::Log) {
    auto result =
        access_value<Annotated<core::Log::Snapshot>>(repository, coordinator, LoadLogRequest{id});
    if (auto* error = std::get_if<ApplicationError>(&result)) return std::move(*error);
    return std::get<Annotated<core::Log::Snapshot>>(std::move(result));
  }
  if (type == core::RecordType::Document) {
    auto result = access_value<Annotated<core::Document::Snapshot>>(repository, coordinator,
                                                                    LoadDocumentRequest{id});
    if (auto* error = std::get_if<ApplicationError>(&result)) return std::move(*error);
    return std::get<Annotated<core::Document::Snapshot>>(std::move(result));
  }
  auto result =
      access_value<Annotated<core::Todo::Snapshot>>(repository, coordinator, LoadTodoRequest{id});
  if (auto* error = std::get_if<ApplicationError>(&result)) return std::move(*error);
  return std::get<Annotated<core::Todo::Snapshot>>(std::move(result));
}

core::Result<OwnershipSnapshot, ApplicationError>
inspect_ownership_snapshot(const InspectOwnershipSnapshot& instruction,
                           storage::CatalogCoordinator& coordinator) {
  const auto state = coordinator.read_state();
  const auto owner_metadata = state.view.find_record(instruction.id);
  const bool read_only =
      owner_metadata &&
      std::visit([](const auto& value) { return value.read_only; }, *owner_metadata);
  std::vector<core::OwnershipRecord> records;
  for (const auto& value : state.view.query()) {
    std::visit(
        [&](const auto& item) {
          using Metadata = std::decay_t<decltype(item.metadata)>;
          constexpr auto type =
              std::is_same_v<Metadata, core::LogMetadata>        ? core::CompositionType::Log
              : std::is_same_v<Metadata, core::DocumentMetadata> ? core::CompositionType::Document
                                                                 : core::CompositionType::Todo;
          records.push_back({item.metadata.id, type, item.metadata.root_owned, item.ownership});
        },
        value);
  }
  auto validated = core::validate_ownership(records);
  if (auto* diagnostics = std::get_if<std::vector<core::OwnershipDiagnostic>>(&validated)) {
    auto error = failure(ErrorReason::OwnershipInvalid, "Invalid authoritative Ownership tree",
                         ErrorCategory::AuthoritativeDataProblem);
    error.ownership_diagnostics = application::ownership_diagnostics(records, *diagnostics);
    return error;
  }
  auto owner = state.view.owner(instruction.id);
  std::optional<core::CompositionType> owner_type;
  if (owner) {
    const auto metadata = state.view.find_record(*owner);
    if (!metadata)
      return failure(ErrorReason::OwnershipInvalid, "Owning Record is unavailable",
                     ErrorCategory::AuthoritativeDataProblem);
    owner_type = storage::record_type(*metadata) == core::RecordType::Log
                     ? core::CompositionType::Log
                 : storage::record_type(*metadata) == core::RecordType::Document
                     ? core::CompositionType::Document
                     : core::CompositionType::Todo;
  }
  return OwnershipSnapshot{std::move(owner), owner_type,
                           std::get<core::OwnershipGraph>(std::move(validated)), read_only};
}

core::Result<CommandValue, ApplicationError>
dispatch_instruction(const Command& command, const ExecutionContext& context, EditLocks& edit_locks,
                     storage::NormalRepository& repository,
                     storage::CatalogCoordinator& coordinator, AuthoritativeEffect* effect) {
  auto* journal = context.journal;
  return std::visit(
      [&](const auto& value) -> core::Result<CommandValue, ApplicationError> {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, BrowseRequest>) {
          auto result =
              access_value<Annotated<BrowseResult>>(repository, coordinator, BrowseRequest{value});
          if (auto* error = std::get_if<ApplicationError>(&result)) return *error;
          return std::get<Annotated<BrowseResult>>(std::move(result));
        } else if constexpr (std::is_same_v<T, QueryRecordsRequest>) {
          auto result = access_value<Annotated<std::vector<core::RecordMetadata>>>(
              repository, coordinator, QueryRecordsRequest{value});
          if (auto* error = std::get_if<ApplicationError>(&result)) return *error;
          return std::get<Annotated<std::vector<core::RecordMetadata>>>(std::move(result));
        } else if constexpr (std::is_same_v<T, ListDirectoriesRequest>) {
          auto result = access_value<Annotated<std::vector<core::DirectoryMetadata>>>(
              repository, coordinator, ListDirectoriesRequest{value});
          if (auto* error = std::get_if<ApplicationError>(&result)) return *error;
          return std::get<Annotated<std::vector<core::DirectoryMetadata>>>(std::move(result));
        } else if constexpr (std::is_same_v<T, LoadLogRequest>) {
          auto result = access_value<Annotated<core::Log::Snapshot>>(repository, coordinator,
                                                                     LoadLogRequest{value});
          if (auto* error = std::get_if<ApplicationError>(&result)) return *error;
          return std::get<Annotated<core::Log::Snapshot>>(std::move(result));
        } else if constexpr (std::is_same_v<T, LoadDocumentRequest>) {
          auto result = access_value<Annotated<core::Document::Snapshot>>(
              repository, coordinator, LoadDocumentRequest{value});
          if (auto* error = std::get_if<ApplicationError>(&result)) return *error;
          return std::get<Annotated<core::Document::Snapshot>>(std::move(result));
        } else if constexpr (std::is_same_v<T, LoadTodoRequest>) {
          auto result = access_value<Annotated<core::Todo::Snapshot>>(repository, coordinator,
                                                                      LoadTodoRequest{value});
          if (auto* error = std::get_if<ApplicationError>(&result)) return *error;
          return std::get<Annotated<core::Todo::Snapshot>>(std::move(result));
        } else if constexpr (std::is_same_v<T, LoadDirectoryRequest>) {
          auto result = access_value<Annotated<core::Directory::Snapshot>>(
              repository, coordinator, LoadDirectoryRequest{value});
          if (auto* error = std::get_if<ApplicationError>(&result)) return *error;
          return std::get<Annotated<core::Directory::Snapshot>>(std::move(result));
        } else if constexpr (std::is_same_v<T, InspectPlacement>) {
          auto result = inspect_placement(value, repository, coordinator);
          if (auto* error = std::get_if<ApplicationError>(&result)) return *error;
          return std::get<Placement>(std::move(result));
        } else if constexpr (std::is_same_v<T, InspectExistence>) {
          auto result = inspect_existence(value, repository);
          if (auto* error = std::get_if<ApplicationError>(&result)) return *error;
          return std::get<bool>(result);
        } else if constexpr (std::is_same_v<T, LoadRecordRequest>) {
          auto result = load_record_unprotected(value.type, value.id, repository, coordinator);
          if (auto* error = std::get_if<ApplicationError>(&result)) return *error;
          return std::get<LoadedRecord>(std::move(result));
        } else if constexpr (std::is_same_v<T, InspectOwnershipSnapshot>) {
          auto result = inspect_ownership_snapshot(value, coordinator);
          if (auto* error = std::get_if<ApplicationError>(&result)) return *error;
          return std::get<OwnershipSnapshot>(std::move(result));
        } else if constexpr (std::is_same_v<T, InspectExistenceBatch>) {
          std::vector<bool> result;
          result.reserve(value.targets.size());
          for (const auto& target : value.targets) {
            auto exists = inspect_existence(
                InspectExistence{target.type == core::CompositionType::Log ? core::RecordType::Log
                                 : target.type == core::CompositionType::Document
                                     ? core::RecordType::Document
                                     : core::RecordType::Todo,
                                 target.id},
                repository);
            if (auto* error = std::get_if<ApplicationError>(&exists)) return *error;
            result.push_back(std::get<bool>(exists));
          }
          return result;
        } else if constexpr (std::is_same_v<T, PersistMutation>) {
          if (!journal || !effect) {
            if (effect) effect->status = AuthoritativeChangeStatus::NotApplied;
            return failure(ErrorReason::InvalidReservation,
                           "Protected Record persistence requires Process-owned evidence slots");
          }
          auto validated = validate_persist(value, context, repository, coordinator);
          if (auto* error = std::get_if<ApplicationError>(&validated)) {
            if (effect) effect->status = AuthoritativeChangeStatus::NotApplied;
            return *error;
          }
          auto result = std::visit(
              [&](const auto& mutation) {
                return run_mutation(mutation, context, edit_locks, repository, coordinator, effect,
                                    false, journal);
              },
              value.mutation);
          if (auto* error = std::get_if<ApplicationError>(&result)) return *error;
          return std::get<NormalMutationResponse>(std::move(result));
        } else if constexpr (public_mutation<T>) {
          if constexpr (std::is_same_v<T, CreateDirectoryRequest>) {
            if (!journal || !effect) {
              if (effect) effect->status = AuthoritativeChangeStatus::NotApplied;
              return failure(ErrorReason::InvalidReservation,
                             "Directory creation requires Process-owned protection evidence");
            }
          }
          auto result = run_mutation(value, context, edit_locks, repository, coordinator, effect,
                                     moving(command), journal);
          if (auto* error = std::get_if<ApplicationError>(&result)) return *error;
          return std::get<NormalMutationResponse>(std::move(result));
        } else if constexpr (std::is_same_v<T, InspectMoveProtection>) {
          auto inspected = inspect_move(value.move, value.expected, repository, coordinator);
          if (auto* error = std::get_if<ApplicationError>(&inspected)) return *error;
          return std::get<std::optional<storage::NormalRepository::MoveInformation>>(
              std::move(inspected));
        } else if constexpr (std::is_same_v<T, EnsureRecoveryCatalog>) {
          if (!recovery::RecoverySystem::instance().restricted() &&
              coordinator.status() == storage::CatalogStatus::Unloaded) {
            auto initialized = coordinator.initialize();
            if (auto* error = std::get_if<storage::CoordinatorError>(&initialized))
              return failure(ErrorReason::MetadataUnavailable, error->message,
                             ErrorCategory::ApplicationUnavailable);
          }
          if (!recovery::RecoverySystem::instance().restricted() &&
              coordinator.status() == storage::CatalogStatus::Unavailable) {
            auto refreshed = coordinator.refresh_all();
            if (auto* error = std::get_if<storage::CoordinatorError>(&refreshed))
              return failure(ErrorReason::MetadataUnavailable, error->message,
                             ErrorCategory::ApplicationUnavailable);
          }
          recovery::RecoverySystem::instance().refresh_restriction();
          return std::monostate{};
        } else if constexpr (std::is_same_v<T, ContinueEntryWrite>) {
          if (!effect) throw InvariantError("Record continuation has no effect slot");
          effect->status = AuthoritativeChangeStatus::NotApplied;
          auto& system = recovery::RecoverySystem::instance();
          if (!system.claimed(value.ticket.identity(), true))
            return failure(ErrorReason::LockConflict,
                           "Record continuation is not exclusively claimed");
          auto acquired = system.journal().access(value.ticket.identity());
          if (auto* error = std::get_if<recovery::JournalError>(&acquired))
            return failure(ErrorReason::IoFailure, error->message);
          auto history = std::get<recovery::Ticket>(acquired).history();
          if (auto* error = std::get_if<recovery::JournalError>(&history))
            return failure(ErrorReason::IoFailure, error->message);
          const auto& observed = std::get<recovery::TicketHistory>(history);
          auto encoded = codec::record_write_recovery::encode(value.information);
          const auto key = codec::record_write_recovery::dispatch_key(value.information);
          if (observed.closed || observed.events.size() != 1 ||
              observed.events.front().dispatch_key != key ||
              !std::holds_alternative<std::string>(encoded) ||
              observed.events.front().information != std::get<std::string>(encoded))
            return failure(ErrorReason::InvalidData,
                           "Record continuation differs from protected context");
          auto payload = read_entry_write_payload(value.information);
          if (auto* error = std::get_if<persistence::FileError>(&payload);
              error && error->system_error == std::errc::no_such_file_or_directory)
            payload = repository.read_intended_entry(value.information);
          if (auto* error = std::get_if<storage::StorageError>(&payload))
            return failure(ErrorReason::InvalidData, error->message);
          if (auto* error = std::get_if<persistence::FileError>(&payload))
            return failure(ErrorReason::IoFailure, error->message);
          storage::RepositoryMutationEvidence observations;
          auto retain = [&] {
            switch (observations.write) {
            case storage::PersistenceObservation::NotAttempted:
              effect->evidence.steps[0].observation = StepObservation::NotAttempted;
              effect->status = AuthoritativeChangeStatus::NotApplied;
              break;
            case storage::PersistenceObservation::NotCompleted:
              effect->evidence.steps[0].observation = StepObservation::NotCompleted;
              effect->status = AuthoritativeChangeStatus::NotApplied;
              break;
            case storage::PersistenceObservation::Published:
              effect->evidence.steps[0].observation = StepObservation::Published;
              effect->status = AuthoritativeChangeStatus::Unknown;
              break;
            case storage::PersistenceObservation::Unknown:
              effect->evidence.steps[0].observation = StepObservation::Unknown;
              effect->status = AuthoritativeChangeStatus::Unknown;
              break;
            case storage::PersistenceObservation::DurabilityConfirmed:
              effect->evidence.steps[0].observation = StepObservation::DurabilityConfirmed;
              effect->status = AuthoritativeChangeStatus::Applied;
              break;
            }
          };
          try {
            auto continued =
                value.information.directory
                    ? repository.continue_directory_create(
                          value.information, std::get<std::string>(payload), &observations)
                    : repository.continue_record_write(
                          value.information, std::get<std::string>(payload), &observations);
            retain();
            auto translate = [&](storage::RepositoryError cause) {
              storage::RepositoryMutationError error{
                  storage::MutationFailureStage::AuthoritativeStateMayHaveChanged, std::move(cause),
                  observations};
              auto translated = repository_mutation_failure(error, effect->evidence, false);
              effect->status = translated.status;
              effect->evidence = std::move(translated.evidence);
              return translated.error;
            };
            if (auto* error = std::get_if<storage::StorageError>(&continued))
              return translate(*error);
            if (auto* error = std::get_if<persistence::FileError>(&continued))
              return translate(*error);
            // The authoritative intended bytes now independently carry content
            // protection. Retire the redundant envelope before durable closure so
            // later whole-Ticket reclamation cannot resurrect completed work.
            auto retired = retire_entry_write_payload(value.information);
            if (auto* error = std::get_if<storage::StorageError>(&retired))
              return translate(*error);
            if (auto* error = std::get_if<persistence::FileError>(&retired))
              return translate(*error);
            return std::monostate{};
          } catch (...) {
            retain();
            throw;
          }
        } else if constexpr (std::is_same_v<T, ContinueMoveDestination>) {
          if (!effect) throw InvariantError("Recovery Move has no effect slot");
          if (!recovery::RecoverySystem::instance().claimed(value.ticket.identity(), true))
            return failure(ErrorReason::LockConflict,
                           "Move continuation is not exclusively claimed");
          auto acquired =
              recovery::RecoverySystem::instance().journal().access(value.ticket.identity());
          if (auto* error = std::get_if<recovery::JournalError>(&acquired))
            return failure(ErrorReason::IoFailure, error->message,
                           ErrorCategory::FilesystemFailure);
          auto history = std::get<recovery::Ticket>(acquired).history();
          if (auto* error = std::get_if<recovery::JournalError>(&history))
            return failure(ErrorReason::IoFailure, error->message,
                           ErrorCategory::FilesystemFailure);
          const auto& observed = std::get<recovery::TicketHistory>(history);
          auto encoded = codec::move_recovery::encode(value.information);
          if (observed.closed || observed.events.size() != 1 ||
              observed.events.front().dispatch_key != codec::move_recovery::dispatch_key ||
              !std::holds_alternative<std::string>(encoded))
            return failure(ErrorReason::InvalidData, "Invalid Move continuation context");
          auto decoded = codec::move_recovery::decode(observed.events.front().information);
          if (auto* error = std::get_if<codec::move_recovery::Error>(&decoded))
            return failure(ErrorReason::InvalidData, error->message);
          auto canonical =
              codec::move_recovery::encode(std::get<codec::move_recovery::Information>(decoded));
          if (!std::holds_alternative<std::string>(canonical) ||
              std::get<std::string>(canonical) != std::get<std::string>(encoded))
            return failure(ErrorReason::InvalidData, "Continuation differs from Ticket");
          // Exclusive Recovery Reservation covers the entire assessment. Other
          // Open Move contexts only normalize exact redundant pairs in a private
          // graph; Repository repeats native validation before excluding anything.
          std::vector<storage::NormalRepository::MoveInformation> outstanding_moves;
          auto listing = recovery::RecoverySystem::instance().journal().observe_namespace();
          for (const auto& item : listing.tickets) {
            auto acquired = recovery::RecoverySystem::instance().journal().access(item.identity);
            if (auto* ticket = std::get_if<recovery::Ticket>(&acquired)) {
              auto history = ticket->history();
              auto* events = std::get_if<recovery::TicketHistory>(&history);
              if (!events || events->closed || events->events.size() != 1 ||
                  events->events.front().dispatch_key != codec::move_recovery::dispatch_key)
                continue;
              auto decoded = codec::move_recovery::decode(events->events.front().information);
              if (auto* info = std::get_if<codec::move_recovery::Information>(&decoded))
                outstanding_moves.push_back(*info);
            }
          }
          auto marker = coordinator.maintenance().establish_marker();
          if (auto* error = std::get_if<storage::CoordinatorError>(&marker))
            return failure(ErrorReason::IoFailure, error->message,
                           ErrorCategory::FilesystemFailure);
          auto identity = std::make_shared<int>(0);
          effect->move_publication = identity;
          // Native continuation can publish. Reserve conservative evidence before it.
          effect->status = AuthoritativeChangeStatus::Unknown;
          storage::RepositoryMutationEvidence observations;
          auto record_observations = [&] {
            auto observed = [](storage::PersistenceObservation value) {
              switch (value) {
              case storage::PersistenceObservation::NotAttempted:
                return StepObservation::NotAttempted;
              case storage::PersistenceObservation::NotCompleted:
                return StepObservation::NotCompleted;
              case storage::PersistenceObservation::Published:
                return StepObservation::Published;
              case storage::PersistenceObservation::DurabilityConfirmed:
                return StepObservation::DurabilityConfirmed;
              case storage::PersistenceObservation::Unknown:
                return StepObservation::Unknown;
              }
              return StepObservation::Unknown;
            };
            const auto destination = observed(observations.destination);
            const auto removal = observed(observations.source_removal);
            // Both slots were allocated with the instruction's initial effect;
            // fatal retention must not allocate or obscure the original exception.
            effect->evidence.steps[0].observation = destination;
            effect->evidence.steps[1].observation = removal;
            if (destination == StepObservation::Published ||
                destination == StepObservation::Unknown || removal == StepObservation::Published ||
                removal == StepObservation::Unknown)
              effect->status = AuthoritativeChangeStatus::Unknown;
            else if (destination == StepObservation::DurabilityConfirmed)
              effect->status = removal == StepObservation::DurabilityConfirmed
                                   ? AuthoritativeChangeStatus::Applied
                                   : AuthoritativeChangeStatus::PartiallyApplied;
            else
              effect->status = AuthoritativeChangeStatus::NotApplied;
          };
          auto retain = [&](storage::RepositoryError cause) {
            record_observations();
            storage::RepositoryMutationError error{
                storage::MutationFailureStage::AuthoritativeStateMayHaveChanged, std::move(cause),
                observations};
            auto translated = repository_mutation_failure(error, effect->evidence, true);
            effect->status = translated.status;
            effect->evidence = std::move(translated.evidence);
            return translated.error;
          };
          auto continued = [&]() {
            try {
              return repository.continue_move_destination(value.information, &observations,
                                                          outstanding_moves);
            } catch (...) {
              // Retain in-place observations before propagating the original fatal
              // exception. Do not replace it with the diagnostic used for classification.
              record_observations();
              throw;
            }
          }();
          if (auto* error = std::get_if<storage::StorageError>(&continued)) return retain(*error);
          if (auto* error = std::get_if<persistence::FileError>(&continued)) return retain(*error);
          auto native = std::get<storage::NormalRepository::PublishedRecord>(std::move(continued));
          record_observations();
          return InstructionHandlers::recovered(std::move(native), std::move(identity));
        } else if constexpr (std::is_same_v<T, PublishRecordDestination> ||
                             std::is_same_v<T, RemoveMovedSource> ||
                             std::is_same_v<T, SynchronizeMovedRecord>) {
          if (!effect) throw InvariantError("Move instruction has no retained effect");
          try {
            if constexpr (std::is_same_v<T, PublishRecordDestination>) {
              auto result =
                  InstructionHandlers::publish_move(repository, value, coordinator, *effect);
              if (auto* error = std::get_if<ApplicationError>(&result)) return *error;
              return std::get<PublishedMove>(std::move(result));
            } else {
              const auto& publication = value.move.publication();
              auto result = [&] {
                if constexpr (std::is_same_v<T, RemoveMovedSource>)
                  return repository.remove_published_source(
                      publication,
                      coordinator.update_callback<core::storage::DocumentMetadata>(false),
                      coordinator.update_callback<core::storage::TodoMetadata>(false));
                else
                  return repository.synchronize_published_record(
                      publication,
                      coordinator.update_callback<core::storage::DocumentMetadata>(false),
                      coordinator.update_callback<core::storage::TodoMetadata>(false));
              }();
              if (auto* error = std::get_if<storage::RepositoryMutationError>(&result)) {
                effect->move_finished =
                    error->stage != storage::MutationFailureStage::BeforeAuthoritativeChange;
                auto translated = repository_mutation_failure(*error, effect->evidence, true);
                effect->status = translated.status;
                effect->evidence = std::move(translated.evidence);
                return translated.error;
              }
              if (publication.source() != publication.destination()) {
                effect->evidence.steps[1].observation =
                    publication.evidence().source_removal ==
                            storage::PersistenceObservation::DurabilityConfirmed
                        ? StepObservation::DurabilityConfirmed
                        : StepObservation::Published;
                effect->status =
                    effect->evidence.steps[1].observation == StepObservation::DurabilityConfirmed
                        ? AuthoritativeChangeStatus::Applied
                        : AuthoritativeChangeStatus::Unknown;
              }
              if constexpr (std::is_same_v<T, RemoveMovedSource>)
                return std::monostate{};
              else {
                effect->move_finished = true;
#ifdef _WIN32
                if (publication.source() != publication.destination())
                  return NormalMutationResponse{
                      *context.mutation_id,
                      MutationFailure{
                          failure(ErrorReason::IoFailure,
                                  "Move completed but source-removal durability is unconfirmed",
                                  ErrorCategory::FilesystemFailure),
                          effect->status, effect->evidence}};
#endif
                const auto saved = coordinator.read_state().view.find_record(publication.id());
                if (!saved) throw InvariantError("Successful mutation missing from Catalog");
                auto response = std::visit(
                    [&](const auto& item) -> NormalMutationResponse {
                      return {*context.mutation_id, MutationValue{item.metadata}, item.revision};
                    },
                    *saved);
                record_mutation_result(effect, response, true);
                return response;
              }
            }
          } catch (InvariantError& defect) {
            if (defect.persistence) {
              effect->move_finished = true;
              auto translated =
                  repository_mutation_failure(*defect.persistence, effect->evidence, true);
              effect->status = translated.status;
              effect->evidence = std::move(translated.evidence);
            }
            throw;
          }
        } else if constexpr (std::is_same_v<T, MoveCommand>) {
          return failure(ErrorReason::InvalidMutation,
                         "MoveCommand requires its Composite Process");
        } else if constexpr (std::is_same_v<T, AcquireEditRequest> ||
                             std::is_same_v<T, ReleaseEditRequest>) {
          auto result = [&] {
            if constexpr (std::is_same_v<T, AcquireEditRequest>)
              return edit_locks.acquire(value.id, context.session, coordinator);
            else
              return edit_locks.release(value.id, context.session);
          }();
          if (auto* error = std::get_if<ApplicationError>(&result)) return *error;
          return std::monostate{};
        } else if constexpr (std::is_same_v<T, CheckConsistencyRequest>) {
          auto response = check_catalog(coordinator.maintenance(), coordinator, value.scope);
          if (auto* result = std::get_if<ConsistencyCheckResult>(&response)) return *result;
          if (auto* error = std::get_if<ApplicationError>(&response)) return *error;
          throw std::logic_error("Check returned an invalid result");
        } else if constexpr (std::is_same_v<T, RefreshRequest>) {
          auto response = refresh_catalog(coordinator.maintenance(), coordinator, value.scope);
          if (std::holds_alternative<std::monostate>(response)) return std::monostate{};
          if (auto* error = std::get_if<ApplicationError>(&response)) return *error;
          throw std::logic_error("Refresh returned an invalid result");
        } else if constexpr (std::is_same_v<T, OpenJournalTicket> ||
                             std::is_same_v<T, AccessJournalTicket> ||
                             std::is_same_v<T, ReadJournalHistory> ||
                             std::is_same_v<T, AppendJournalInformation> ||
                             std::is_same_v<T, CloseJournalTicket> ||
                             std::is_same_v<T, DiscoverRecoveryTicket>) {
          throw std::logic_error("Journal instruction must use its trusted Process adapter");
        } else {
          static_assert(sizeof(T) == 0, "Instruction contract is missing a handler");
        }
      },
      command);
}

std::string_view loaded_content(const LoadedRecord& loaded) {
  return std::visit(
      [](const auto& value) -> std::string_view {
        using T = std::decay_t<decltype(value.value)>;
        if constexpr (std::is_same_v<T, core::Todo::Snapshot>)
          return value.value.notes;
        else
          return value.value.content;
      },
      loaded);
}
const core::Id& loaded_id(const LoadedRecord& loaded) {
  return std::visit([](const auto& value) -> const core::Id& { return value.value.common.id; },
                    loaded);
}
core::RecordType loaded_type(const LoadedRecord& loaded) {
  return std::visit(
      [](const auto& value) {
        using T = std::decay_t<decltype(value.value)>;
        return std::is_same_v<T, core::Log::Snapshot>        ? core::RecordType::Log
               : std::is_same_v<T, core::Document::Snapshot> ? core::RecordType::Document
                                                             : core::RecordType::Todo;
      },
      loaded);
}
bool loaded_root_owned(const LoadedRecord& loaded) {
  return std::visit([](const auto& value) { return value.value.common.root_owned; }, loaded);
}
std::optional<Revision> loaded_revision(const LoadedRecord& loaded) {
  return std::visit([](const auto& value) { return value.revision; }, loaded);
}

core::RecordType record_type(core::CompositionType type) {
  switch (type) {
  case core::CompositionType::Log:
    return core::RecordType::Log;
  case core::CompositionType::Document:
    return core::RecordType::Document;
  case core::CompositionType::Todo:
    return core::RecordType::Todo;
  default:
    throw std::logic_error("Unsupported Ownership target type");
  }
}

core::CompositionType composition_type(core::RecordType type) {
  switch (type) {
  case core::RecordType::Log:
    return core::CompositionType::Log;
  case core::RecordType::Document:
    return core::CompositionType::Document;
  case core::RecordType::Todo:
    return core::CompositionType::Todo;
  default:
    throw std::logic_error("Unsupported Record type for Ownership");
  }
}

ContentField content_field(core::RecordType type) {
  return type == core::RecordType::Todo ? ContentField::Notes : ContentField::Body;
}

std::vector<OwnershipTarget> ownership_targets(const Declarations& declarations) {
  std::vector<OwnershipTarget> targets;
  targets.reserve(declarations.size());
  for (const auto& declaration : declarations)
    targets.push_back({declaration.type, declaration.target});
  return targets;
}

core::Result<Declarations, ApplicationError>
parse_declarations(std::string_view source, std::optional<core::Id> record = std::nullopt,
                   std::optional<ContentField> field = std::nullopt) {
  auto parsed = content::parse(source);
  if (!parsed.diagnostics.empty()) {
    const auto& diagnostic = parsed.diagnostics.front();
    auto error = failure(ErrorReason::OwnershipInvalid,
                         "Invalid Folio Ownership syntax (code=" +
                             std::to_string(static_cast<int>(diagnostic.code)) +
                             ", bytes=" + std::to_string(diagnostic.source.begin) + ".." +
                             std::to_string(diagnostic.source.end) + ")");
    if (record && field)
      error.content_diagnostic =
          ContentDiagnostic{*record, *field, diagnostic.code, diagnostic.source, diagnostic.target};
    return error;
  }
  return std::move(parsed.ownership);
}

core::Result<std::monostate, ApplicationError>
validate_declarations_resolved(const core::Id& owner, const Declarations& candidate,
                               const Declarations& current, const OwnershipSnapshot& ownership,
                               const std::vector<bool>& exists) {
  if (candidate.size() != exists.size())
    throw std::logic_error("Ownership target evidence does not match candidate declarations");

  std::set<std::string> seen;
  for (const auto& declaration : candidate) {
    if (declaration.type == core::CompositionType::Event ||
        declaration.type == core::CompositionType::Habit)
      return failure(ErrorReason::UnsupportedCreationIntent,
                     "Ownership target Type is not implemented");
    if (!seen.insert(declaration.target.to_string()).second)
      return failure(ErrorReason::OwnershipInvalid,
                     "Candidate contains duplicate Ownership declaration");
  }
  for (const auto& old : current) {
    const auto retained = std::find_if(candidate.begin(), candidate.end(), [&](const auto& value) {
      return value.target == old.target;
    });
    if (retained == candidate.end())
      return failure(ErrorReason::OwnershipInvalid,
                     "Candidate removes an established Ownership relationship");
    if (retained->type != old.type)
      return failure(ErrorReason::OwnershipInvalid,
                     "Candidate changes an established Ownership relationship");
  }

  for (std::size_t index = 0; index < candidate.size(); ++index) {
    switch (core::resolve_ownership(owner, candidate[index], current, exists[index],
                                    &ownership.graph)) {
    case core::OwnershipResolution::Established:
      break;
    case core::OwnershipResolution::CreationRequired:
      return failure(ErrorReason::UnsupportedCreationIntent,
                     "Candidate requires unsupported Owned Record creation");
    case core::OwnershipResolution::MissingEstablishedTarget:
      return failure(ErrorReason::OwnershipInvalid,
                     "Established Ownership target is unexpectedly missing",
                     ErrorCategory::AuthoritativeDataProblem);
    case core::OwnershipResolution::Conflict:
      return failure(ErrorReason::OwnershipInvalid, "Ownership target conflicts",
                     ErrorCategory::AuthoritativeDataProblem);
    case core::OwnershipResolution::Ambiguous:
      return failure(ErrorReason::OwnershipInvalid, "Ownership state is ambiguous or interrupted",
                     ErrorCategory::AuthoritativeDataProblem);
    }
  }
  return std::monostate{};
}

core::Result<std::monostate, ApplicationError>
validate_owner_resolved(const core::Id& record, const LoadedRecord& current,
                        const OwnershipSnapshot& ownership,
                        const std::optional<LoadedRecord>& owner_loaded) {
  if (loaded_root_owned(current)) {
    if (ownership.owner)
      return failure(ErrorReason::OwnershipInvalid,
                     "Root Owned Record unexpectedly has an external owner",
                     ErrorCategory::AuthoritativeDataProblem);
    return std::monostate{};
  }
  if (!ownership.owner || !ownership.owner_type || !owner_loaded)
    return failure(ErrorReason::OwnershipInvalid,
                   "Non-root Record has no valid authoritative owner",
                   ErrorCategory::AuthoritativeDataProblem);

  if (loaded_type(*owner_loaded) != record_type(*ownership.owner_type))
    return failure(ErrorReason::OwnershipInvalid, "Owning Record metadata has the wrong type",
                   ErrorCategory::AuthoritativeDataProblem);
  const auto parsed = parse_declarations(loaded_content(*owner_loaded), loaded_id(*owner_loaded),
                                         content_field(loaded_type(*owner_loaded)));
  if (auto* error = std::get_if<ApplicationError>(&parsed)) return *error;
  const auto& declarations = std::get<Declarations>(parsed);
  const auto matches =
      std::count_if(declarations.begin(), declarations.end(), [&](const auto& declaration) {
        return declaration.target == record &&
               declaration.type == composition_type(loaded_type(current));
      });
  if (matches != 1)
    return failure(ErrorReason::OwnershipInvalid,
                   "Owning Record no longer declares this Record with the expected type",
                   ErrorCategory::AuthoritativeDataProblem);
  return std::monostate{};
}

/// Called only after the runtime replans and checks the actual candidate's complete resources.
/// No validation proof survives an instruction or Reservation: derive facts afresh here.
core::Result<std::monostate, ApplicationError>
validate_persist(const PersistMutation& instruction, const ExecutionContext& context,
                 storage::NormalRepository& repository, storage::CatalogCoordinator& coordinator) {
  const auto id = persisted_target(instruction, context);
  return std::visit(
      [&](const auto& mutation) -> core::Result<std::monostate, ApplicationError> {
        using M = std::decay_t<decltype(mutation)>;
        constexpr auto type =
            (std::is_same_v<M, CreateLogRequest> || std::is_same_v<M, UpdateLogRequest>)
                ? core::RecordType::Log
            : (std::is_same_v<M, CreateDocumentRequest> || std::is_same_v<M, UpdateDocumentRequest>)
                ? core::RecordType::Document
                : core::RecordType::Todo;
        const auto source = [&]() -> std::string_view {
          if constexpr (std::is_same_v<M, CreateTodoRequest> ||
                        std::is_same_v<M, UpdateTodoRequest>)
            return mutation.fields.notes;
          else
            return mutation.fields.content;
        }();
        auto candidate = parse_declarations(source, id, content_field(type));
        if (auto* error = std::get_if<ApplicationError>(&candidate)) return *error;
        auto facts_result = inspect_ownership_snapshot(InspectOwnershipSnapshot{id}, coordinator);
        if (auto* error = std::get_if<ApplicationError>(&facts_result)) return *error;
        const auto& facts = std::get<OwnershipSnapshot>(facts_result);
        if (facts.read_only) return failure(ErrorReason::EntryWriteProtected, "Entry is read-only");
        Declarations current_declarations;
        if constexpr (update_request<M>) {
          auto current_result = load_record_unprotected(type, id, repository, coordinator);
          if (auto* error = std::get_if<ApplicationError>(&current_result)) return *error;
          const auto& current = std::get<LoadedRecord>(current_result);
          if (!mutation.expected || mutation.expected != loaded_revision(current))
            return failure(ErrorReason::RevisionConflict, "Record changed since its editing base");
          auto parsed = parse_declarations(loaded_content(current), id, content_field(type));
          if (auto* error = std::get_if<ApplicationError>(&parsed)) return *error;
          current_declarations = std::get<Declarations>(std::move(parsed));
          std::optional<LoadedRecord> owner;
          if (facts.owner && facts.owner_type) {
            auto loaded = load_record_unprotected(record_type(*facts.owner_type), *facts.owner,
                                                  repository, coordinator);
            if (auto* error = std::get_if<ApplicationError>(&loaded)) return *error;
            owner = std::get<LoadedRecord>(std::move(loaded));
          }
          auto validated = validate_owner_resolved(id, current, facts, owner);
          if (auto* error = std::get_if<ApplicationError>(&validated)) return *error;
        }
        std::vector<bool> exists;
        for (const auto& declaration : std::get<Declarations>(candidate)) {
          if (declaration.type == core::CompositionType::Event ||
              declaration.type == core::CompositionType::Habit)
            return failure(ErrorReason::UnsupportedCreationIntent,
                           "Ownership target Type is not implemented");
          auto result = inspect_existence(
              InspectExistence{record_type(declaration.type), declaration.target}, repository);
          if (auto* error = std::get_if<ApplicationError>(&result)) return *error;
          exists.push_back(std::get<bool>(result));
        }
        return validate_declarations_resolved(id, std::get<Declarations>(candidate),
                                              current_declarations, facts, exists);
      },
      instruction.mutation);
}

struct MutationFailureContext {
  std::optional<MutationId> mutation_id;
  std::optional<core::Id> entry_id;
  bool move = false;
};
MutationFailureContext mutation_failure_context(const Command& command,
                                                const ExecutionContext& context) {
  return {context.mutation_id, command_target(command, context), moving(command)};
}
OperationResponse rejected_mutation(MutationFailureContext context, ApplicationError error) {
  if (!context.mutation_id || !context.entry_id) return error;
  MutationEvidence evidence{*context.entry_id, {}, {}, {}};
  evidence.steps = context.move
                       ? std::vector<MutationStepEvidence>{{MutationStep::CreateDestination,
                                                            StepObservation::NotAttempted},
                                                           {MutationStep::RemoveSource,
                                                            StepObservation::NotAttempted}}
                       : std::vector<MutationStepEvidence>{
                             {MutationStep::WriteEntry, StepObservation::NotAttempted}};
  return NormalMutationResponse{
      *context.mutation_id, MutationFailure{std::move(error), AuthoritativeChangeStatus::NotApplied,
                                            std::move(evidence)}};
}
OperationResponse rejected_mutation(const Command& command, const ExecutionContext& context,
                                    ApplicationError error) {
  return rejected_mutation(mutation_failure_context(command, context), std::move(error));
}
ResourceSet declaration_resources(const Declarations& declarations) {
  ResourceSet resources;
  resources.reserve(declarations.size());
  for (const auto& declaration : declarations)
    resources.push_back(entry_resource(declaration.target.to_string(), ResourceAccess::Read));
  return resources;
}

struct SaveInput {
  core::RecordType type;
  core::Id id;
  std::optional<Revision> expected;
};
template <class Builder, class T>
ValueRef<OperationResponse> outcome_response(Builder& builder,
                                             MutationFailureContext failure_context,
                                             ValueRef<InstructionResult<T>> outcome) {
  return builder.template compute<OperationResponse>(
      [failure_context](const InstructionResult<T>& value) -> OperationResponse {
        if (auto* error = std::get_if<ApplicationError>(&value.result))
          return rejected_mutation(failure_context, *error);
        return OperationResponse{std::get<T>(value.result)};
      },
      outcome);
}

template <class Builder>
ValueRef<OperationResponse> error_response(Builder& builder, MutationFailureContext failure_context,
                                           ValueRef<ApplicationError> error) {
  return builder.template compute<OperationResponse>(
      [failure_context](const ApplicationError& value) -> OperationResponse {
        return rejected_mutation(failure_context, value);
      },
      error);
}

template <class I>
CommandProgram<OperationResponse> simple_program(I instruction,
                                                 MutationFailureContext failure_context) {
  CommandBuilder<OperationResponse> builder;
  auto response = builder.recover<OperationResponse>(
      [instruction = std::move(instruction),
       failure_context](auto& body) -> ValueRef<OperationResponse> {
        auto typed = body.constant(std::move(instruction));
        using Outcome = InstructionResult<typename InstructionTraits<I>::Value>;
        auto outcome = body.template scope_for<I, Outcome>(
            typed, std::nullopt, [&](auto& scope) { return scope.execute(typed); });
        return outcome_response(body, failure_context, outcome);
      },
      [failure_context](auto& handler, auto error) {
        return error_response(handler, failure_context, error);
      });
  builder.return_value(response);
  return builder.finish();
}

template <class Builder, class T, class Previous>
ValueRef<InstructionResult<T>> retain_move_effect(Builder& builder,
                                                  ValueRef<InstructionResult<T>> outcome,
                                                  ValueRef<InstructionResult<Previous>> previous) {
  return builder.template compute<InstructionResult<T>>(
      [](const InstructionResult<T>& current, const InstructionResult<Previous>& earlier) {
        auto result = current;
        // Planning/step-limit rejection may occur before native dispatch, so
        // its InstructionResult has no new observation. Earlier effects survive.
        if (!result.effect) result.effect = earlier.effect;
        return result;
      },
      outcome, previous);
}

template <class Builder, class T, class Next>
ValueRef<OperationResponse> move_outcome(Builder& builder, MutationFailureContext failure_context,
                                         ValueRef<InstructionResult<T>> outcome, Next next) {
  auto failed = builder.template compute<bool>(
      [](const InstructionResult<T>& value) {
        return std::holds_alternative<ApplicationError>(value.result);
      },
      outcome);
  return builder.template if_<OperationResponse>(
      failed,
      [&](auto& rejected) {
        return rejected.template compute<OperationResponse>(
            [failure_context](const InstructionResult<T>& value) -> OperationResponse {
              const auto& error = std::get<ApplicationError>(value.result);
              if (!value.effect) return rejected_mutation(failure_context, error);
              return NormalMutationResponse{
                  *failure_context.mutation_id,
                  MutationFailure{error, value.effect->status, value.effect->evidence}};
            },
            outcome);
      },
      [&](auto& accepted) { return next(accepted, accepted.require_success(outcome)); });
}

CommandProgram<OperationResponse> move_program(MoveCommand command,
                                               MutationFailureContext failure_context) {
  CommandBuilder<OperationResponse> builder;
  auto response = builder.recover<OperationResponse>(
      [command, failure_context](auto& body) -> ValueRef<OperationResponse> {
        return body.template bounded_loop<std::monostate, OperationResponse>(
            3, body.constant(std::monostate{}),
            [&](auto& loop, auto loop_state) -> ValueRef<LoopSignal> {
              auto inspection = loop.constant(InspectPlacement{command.id});
              auto observed = loop.template scope_for<InspectPlacement, Placement>(
                  inspection, std::nullopt,
                  [&](auto& scope) { return scope.require_success(scope.execute(inspection)); });
              [[maybe_unused]] auto movable = loop.template compute<std::monostate>(
                  [](const Placement& placement) -> core::Result<std::monostate, ApplicationError> {
                    if (placement.type == core::RecordType::Log)
                      return failure(ErrorReason::WrongRecordType,
                                     "Logs do not have movable Directory membership",
                                     ErrorCategory::TargetUnavailable);
                    return std::monostate{};
                  },
                  observed);

              auto planned_relocation = loop.template compute<PublishRecordDestination>(
                  [command](const Placement& placement) {
                    return PublishRecordDestination{command.id,          placement.type,
                                                    placement.directory, command.directory_id,
                                                    command.modified,    placement.revision};
                  },
                  observed);

              return loop.template scope_for<PublishRecordDestination, LoopSignal>(
                  planned_relocation, std::nullopt, [&](auto& scope) -> ValueRef<LoopSignal> {
                    auto current = scope.require_success(scope.execute(inspection));
                    auto changed = scope.template compute<bool>(
                        [](const Placement& before, const Placement& now) {
                          return before.type != now.type || before.directory != now.directory;
                        },
                        observed, current);
                    return scope.template if_<LoopSignal>(
                        changed, [&](auto& again) { return again.loop_continue(loop_state); },
                        [&](auto& finish) {
                          [[maybe_unused]] auto revision = finish.template compute<std::monostate>(
                              [expected = command.expected](const Placement& placement)
                                  -> core::Result<std::monostate, ApplicationError> {
                                if (expected && *expected != placement.revision)
                                  return failure(ErrorReason::RevisionConflict,
                                                 "Record changed since its Move base");
                                return std::monostate{};
                              },
                              current);
                          auto relocation = finish.template compute<PublishRecordDestination>(
                              [command](const Placement& placement) {
                                return PublishRecordDestination{
                                    command.id,           placement.type,   placement.directory,
                                    command.directory_id, command.modified, placement.revision};
                              },
                              current);
                          auto protection_instruction =
                              finish.template compute<InspectMoveProtection>(
                                  [expected =
                                       command.expected](const PublishRecordDestination& move) {
                                    return InspectMoveProtection{move, expected};
                                  },
                                  relocation);
                          auto information = finish.execute_required(protection_instruction);
                          auto needed = finish.template compute<bool>(
                              [](const auto& value) { return value.has_value(); }, information);
                          auto ticket = finish.template if_<std::optional<RuntimeTicket>>(
                              needed,
                              [&](auto& protect) {
                                auto open = protect.template compute<OpenJournalTicket>(
                                    [](const std::optional<
                                        storage::NormalRepository::MoveInformation>& value)
                                        -> core::Result<OpenJournalTicket, ApplicationError> {
                                      auto encoded = codec::move_recovery::encode(*value);
                                      if (auto* error =
                                              std::get_if<codec::move_recovery::Error>(&encoded))
                                        return failure(ErrorReason::InvalidData, error->message);
                                      return OpenJournalTicket{
                                          std::string(codec::move_recovery::dispatch_key),
                                          std::get<std::string>(std::move(encoded))};
                                    },
                                    information);
                                auto opened = protect.execute_required(open);
                                return protect.template compute<std::optional<RuntimeTicket>>(
                                    [](const RuntimeTicket& value) { return std::optional{value}; },
                                    opened);
                              },
                              [&](auto& noop) {
                                return noop.template compute<std::optional<RuntimeTicket>>(
                                    [] { return std::optional<RuntimeTicket>{}; });
                              });
                          auto guarded = finish.template compute<PublishRecordDestination>(
                              [](PublishRecordDestination move,
                                 const std::optional<RuntimeTicket>& ticket) {
                                if (ticket) move.protection_ticket = ticket->identity();
                                return move;
                              },
                              relocation, ticket);
                          auto published = finish.execute(guarded);
                          auto response = move_outcome(
                              finish, failure_context, published,
                              [&](auto& continuation, auto publication) {
                                return continuation.template recover<OperationResponse>(
                                    [&](auto& remove) {
                                      auto instruction = remove.template compute<RemoveMovedSource>(
                                          [](const PublishedMove& value) {
                                            return RemoveMovedSource{value};
                                          },
                                          publication);
                                      auto removed = retain_move_effect(
                                          remove, remove.execute(instruction), published);
                                      return move_outcome(
                                          remove, failure_context, removed,
                                          [&](auto& synchronize, auto) {
                                            auto instruction =
                                                synchronize
                                                    .template compute<SynchronizeMovedRecord>(
                                                        [](const PublishedMove& value) {
                                                          return SynchronizeMovedRecord{value};
                                                        },
                                                        publication);
                                            auto synchronized = retain_move_effect(
                                                synchronize, synchronize.execute(instruction),
                                                removed);
                                            return move_outcome(
                                                synchronize, failure_context, synchronized,
                                                [&](auto& done, auto result) {
                                                  return done.template compute<OperationResponse>(
                                                      [](const NormalMutationResponse& value)
                                                          -> OperationResponse { return value; },
                                                      result);
                                                });
                                          });
                                    },
                                    [&](auto& handler, auto error) {
                                      return handler.template compute<OperationResponse>(
                                          [failure_context](
                                              const PublishedMove& value,
                                              const ApplicationError& cause) -> OperationResponse {
                                            const auto& native = value.publication();
                                            MutationEvidence evidence{
                                                native.id(),
                                                logical_location(native.type(), native.source()),
                                                logical_location(native.type(),
                                                                 native.destination()),
                                                {}};
                                            storage::RepositoryMutationError observed{
                                                storage::MutationFailureStage::
                                                    AuthoritativeStateMayHaveChanged,
                                                storage::StorageError{
                                                    storage::StorageErrorCode::OperationFailure,
                                                    {},
                                                    "Move continuation failed",
                                                    {},
                                                    true},
                                                native.evidence()};
                                            auto translated = repository_mutation_failure(
                                                observed, std::move(evidence), true);
                                            translated.error = cause;
                                            return NormalMutationResponse{
                                                *failure_context.mutation_id,
                                                std::move(translated)};
                                          },
                                          publication, error);
                                    });
                              });
                          auto complete = finish.template compute<bool>(
                              [](const OperationResponse& response) {
                                const auto* mutation =
                                    std::get_if<NormalMutationResponse>(&response);
                                return mutation &&
                                       !std::holds_alternative<MutationFailure>(mutation->result);
                              },
                              response);
                          auto closed_response = finish.template recover<OperationResponse>(
                              [&](auto& closing) {
                                [[maybe_unused]] auto closure =
                                    closing.template if_<std::monostate>(
                                        complete,
                                        [&](auto& close) {
                                          auto has_ticket = close.template compute<bool>(
                                              [](const auto& value) { return value.has_value(); },
                                              ticket);
                                          return close.template if_<std::monostate>(
                                              has_ticket,
                                              [&](auto& durable) {
                                                auto instruction =
                                                    durable.template compute<CloseJournalTicket>(
                                                        [](const std::optional<RuntimeTicket>&
                                                               value) {
                                                          return CloseJournalTicket{*value};
                                                        },
                                                        ticket);
                                                return durable.execute_required(instruction);
                                              },
                                              [&](auto& noop) {
                                                return noop.constant(std::monostate{});
                                              });
                                        },
                                        [&](auto& unfinished) {
                                          return unfinished.constant(std::monostate{});
                                        });
                                return closing.template compute<OperationResponse>(
                                    [](const OperationResponse& response) { return response; },
                                    response);
                              },
                              [&](auto& handler, auto cause) {
                                return handler.template compute<OperationResponse>(
                                    [command, failure_context](
                                        const Placement& placement, const OperationResponse& prior,
                                        const ApplicationError& error) -> OperationResponse {
                                      // Preserve an earlier business failure even if later IR
                                      // bookkeeping fails. Only actual business success justifies
                                      // the completed authoritative observations below.
                                      const auto* previous =
                                          std::get_if<NormalMutationResponse>(&prior);
                                      if (!previous ||
                                          std::holds_alternative<MutationFailure>(previous->result))
                                        return prior;
                                      const bool changed =
                                          placement.directory != command.directory_id;
                                      const auto observation =
                                          changed ? StepObservation::DurabilityConfirmed
                                                  : StepObservation::NotAttempted;
                                      MutationEvidence evidence{
                                          command.id,
                                          logical_location(placement.type, placement.directory),
                                          logical_location(placement.type, command.directory_id),
                                          {{MutationStep::CreateDestination, observation},
                                           {MutationStep::RemoveSource, observation}}};
                                      return NormalMutationResponse{
                                          *failure_context.mutation_id,
                                          MutationFailure{
                                              error,
                                              changed ? AuthoritativeChangeStatus::Applied
                                                      : AuthoritativeChangeStatus::NotApplied,
                                              std::move(evidence)}};
                                    },
                                    current, response, cause);
                              });
                          return finish.loop_break(closed_response);
                        });
                  });
            },
            failure(ErrorReason::DependenciesChanged,
                    "Move placement repeatedly changed before Reservation"));
      },
      [failure_context](auto& handler, auto error) {
        return error_response(handler, failure_context, error);
      });
  builder.return_value(response);
  return builder.finish();
}

template <class Create> std::string_view create_source(const Create& value) {
  if constexpr (std::is_same_v<Create, CreateTodoRequest>)
    return value.fields.notes;
  else
    return value.fields.content;
}

template <class Create>
CommandProgram<OperationResponse> create_program(Create command, core::Id allocated_id,
                                                 MutationFailureContext failure_context) {
  CommandBuilder<OperationResponse> builder;
  auto response = builder.recover<OperationResponse>(
      [command = std::move(command), allocated_id,
       failure_context](auto& body) -> ValueRef<OperationResponse> {
        auto command_ref = body.constant(std::move(command));
        auto declarations = body.template compute<Declarations>(
            [allocated_id](const Create& value) {
              constexpr auto type = std::is_same_v<Create, CreateLogRequest> ? core::RecordType::Log
                                    : std::is_same_v<Create, CreateDocumentRequest>
                                        ? core::RecordType::Document
                                        : core::RecordType::Todo;
              return parse_declarations(create_source(value), allocated_id, content_field(type));
            },
            command_ref);
        auto additional = body.template compute<ResourceSet>(
            [](const Declarations& values) { return declaration_resources(values); }, declarations);
        auto targets = body.template compute<std::vector<OwnershipTarget>>(
            [](const Declarations& values) { return ownership_targets(values); }, declarations);
        auto existence_request = body.template compute<InspectExistenceBatch>(
            [](const std::vector<OwnershipTarget>& values) {
              return InspectExistenceBatch{values};
            },
            targets);
        auto ownership_request = body.constant(InspectOwnershipSnapshot{allocated_id});
        auto persist = body.template compute<PersistMutation>(
            [](const Create& value) { return PersistMutation{PersistedMutation{value}}; },
            command_ref);

        return body.template scope_for<PersistMutation, OperationResponse>(
            persist, std::optional<ValueRef<ResourceSet>>{additional},
            [&](auto& scope) -> ValueRef<OperationResponse> {
              auto exists = scope.require_success(scope.execute(existence_request));
              auto ownership = scope.require_success(scope.execute(ownership_request));
              [[maybe_unused]] auto validated = scope.template compute<std::monostate>(
                  [allocated_id](const Declarations& candidate, const OwnershipSnapshot& facts,
                                 const std::vector<bool>& target_exists) {
                    return validate_declarations_resolved(allocated_id, candidate, {}, facts,
                                                          target_exists);
                  },
                  declarations, ownership, exists);
              auto created = scope.execute(persist);
              return outcome_response(scope, failure_context, created);
            });
      },
      [failure_context](auto& handler, auto error) {
        return error_response(handler, failure_context, error);
      });
  builder.return_value(response);
  return builder.finish();
}

template <class Save> SaveInput save_input(const Save& command) {
  using T = std::decay_t<Save>;
  constexpr auto type = std::is_same_v<T, UpdateLogRequest>        ? core::RecordType::Log
                        : std::is_same_v<T, UpdateDocumentRequest> ? core::RecordType::Document
                                                                   : core::RecordType::Todo;
  return {type, command.id, command.expected};
}

template <class Save> std::string_view save_source(const Save& value) {
  if constexpr (std::is_same_v<Save, UpdateTodoRequest>)
    return value.fields.notes;
  else
    return value.fields.content;
}

template <class Save>
CommandProgram<OperationResponse> save_program(Save command,
                                               MutationFailureContext failure_context) {
  const auto input = save_input(command);
  CommandBuilder<OperationResponse> builder;
  auto response = builder.recover<OperationResponse>(
      [command = std::move(command), input,
       failure_context](auto& body) -> ValueRef<OperationResponse> {
        auto command_ref = body.constant(std::move(command));
        auto candidate = body.template compute<Declarations>(
            [id = input.id, type = input.type](const Save& value) {
              return parse_declarations(save_source(value), id, content_field(type));
            },
            command_ref);
        auto additional = body.template compute<ResourceSet>(
            [](const Declarations& values) { return declaration_resources(values); }, candidate);
        auto targets = body.template compute<std::vector<OwnershipTarget>>(
            [](const Declarations& values) { return ownership_targets(values); }, candidate);
        auto existence_request = body.template compute<InspectExistenceBatch>(
            [](const std::vector<OwnershipTarget>& values) {
              return InspectExistenceBatch{values};
            },
            targets);
        auto load_request = body.constant(LoadRecordRequest{input.type, input.id});
        auto ownership_request = body.constant(InspectOwnershipSnapshot{input.id});
        auto planned_persist = body.template compute<PersistMutation>(
            [](const Save& value) { return PersistMutation{PersistedMutation{value}}; },
            command_ref);

        return body.template scope_for<PersistMutation, OperationResponse>(
            planned_persist, std::optional<ValueRef<ResourceSet>>{additional},
            [&](auto& scope) -> ValueRef<OperationResponse> {
              auto ownership = scope.require_success(scope.execute(ownership_request));
              [[maybe_unused]] auto writable = scope.template compute<std::monostate>(
                  [](const OwnershipSnapshot& facts)
                      -> core::Result<std::monostate, ApplicationError> {
                    if (facts.read_only)
                      return failure(ErrorReason::EntryWriteProtected, "Entry is read-only",
                                     ErrorCategory::AuthoritativeDataProblem);
                    return std::monostate{};
                  },
                  ownership);
              auto current = scope.require_success(scope.execute(load_request));
              auto exists = scope.require_success(scope.execute(existence_request));
              [[maybe_unused]] auto revision = scope.template compute<std::monostate>(
                  [expected = input.expected](const LoadedRecord& loaded)
                      -> core::Result<std::monostate, ApplicationError> {
                    const auto revision = loaded_revision(loaded);
                    if (!revision)
                      throw std::logic_error("Authoritative Save Load has no Revision");
                    if (!expected || *expected != *revision)
                      return failure(ErrorReason::RevisionConflict,
                                     "Record changed since its editing base");
                    return std::monostate{};
                  },
                  current);

              auto current_declarations = scope.template compute<Declarations>(
                  [](const LoadedRecord& loaded) {
                    return parse_declarations(loaded_content(loaded), loaded_id(loaded),
                                              content_field(loaded_type(loaded)));
                  },
                  current);

              auto has_owner = scope.template compute<bool>(
                  [](const OwnershipSnapshot& facts) { return facts.owner.has_value(); },
                  ownership);
              auto owner_validation = scope.template if_<std::monostate>(
                  has_owner,
                  [&](auto& branch) -> ValueRef<std::monostate> {
                    auto owner_load =
                        branch.template compute<core::Result<LoadRecordRequest, ApplicationError>>(
                            [id = input.id](const OwnershipSnapshot& facts)
                                -> core::Result<LoadRecordRequest, ApplicationError> {
                              if (!facts.owner || !facts.owner_type)
                                return failure(ErrorReason::OwnershipInvalid,
                                               "Non-root Record has no valid owner metadata",
                                               ErrorCategory::AuthoritativeDataProblem);
                              return LoadRecordRequest{record_type(*facts.owner_type),
                                                       *facts.owner};
                            },
                            ownership);
                    auto owner_load_request = branch.require_success(owner_load);
                    auto loaded_owner = branch.require_success(branch.execute(owner_load_request));
                    return branch.template compute<std::monostate>(
                        [id = input.id](const LoadedRecord& loaded, const OwnershipSnapshot& facts,
                                        const LoadedRecord& owner) {
                          return validate_owner_resolved(id, loaded, facts,
                                                         std::optional<LoadedRecord>{owner});
                        },
                        current, ownership, loaded_owner);
                  },
                  [&](auto& branch) -> ValueRef<std::monostate> {
                    return branch.template compute<std::monostate>(
                        [id = input.id](const LoadedRecord& loaded,
                                        const OwnershipSnapshot& facts) {
                          return validate_owner_resolved(id, loaded, facts, std::nullopt);
                        },
                        current, ownership);
                  });
              [[maybe_unused]] auto owner_valid = owner_validation;

              [[maybe_unused]] auto declarations_valid = scope.template compute<std::monostate>(
                  [id = input.id](
                      const Declarations& candidate, const Declarations& current_declarations,
                      const OwnershipSnapshot& facts, const std::vector<bool>& target_exists) {
                    return validate_declarations_resolved(id, candidate, current_declarations,
                                                          facts, target_exists);
                  },
                  candidate, current_declarations, ownership, exists);

              auto persist = scope.template compute<PersistMutation>(
                  [](const Save& value) { return PersistMutation{PersistedMutation{value}}; },
                  command_ref);
              auto updated = scope.execute(persist);
              return outcome_response(scope, failure_context, updated);
            });
      },
      [failure_context](auto& handler, auto error) {
        return error_response(handler, failure_context, error);
      });
  builder.return_value(response);
  return builder.finish();
}

} // namespace

CommandProgram<std::monostate> recovery_program() {
  CommandBuilder<std::monostate> builder;
  auto result = builder.scope<std::monostate>(
      {ownership(ResourceAccess::Write)}, RequestPurpose::Recovery, [](auto& scope) {
        auto discovered = scope.execute_required(DiscoverRecoveryTicket{});
        auto present = scope.template compute<bool>(
            [](const std::optional<RuntimeTicket>& ticket) { return ticket.has_value(); },
            discovered);
        return scope.template if_<std::monostate>(
            present,
            [&](auto& work) {
              auto ticket = work.template compute<RuntimeTicket>(
                  [](const std::optional<RuntimeTicket>& ticket) { return *ticket; }, discovered);
              auto read = work.template compute<ReadJournalHistory>(
                  [](const RuntimeTicket& ticket) { return ReadJournalHistory{ticket}; }, ticket);
              auto history = work.execute_required(read);
              auto is_move = work.template compute<bool>(
                  [](const recovery::TicketHistory& history) {
                    return !history.events.empty() && history.events.front().dispatch_key ==
                                                          codec::move_recovery::dispatch_key;
                  },
                  history);
              return work.template if_<std::monostate>(
                  is_move,
                  [&](auto& work) {
                    auto information =
                        work.template compute<storage::NormalRepository::MoveInformation>(
                            [](const recovery::TicketHistory& history)
                                -> core::Result<storage::NormalRepository::MoveInformation,
                                                ApplicationError> {
                              if (history.closed || history.events.size() != 1 ||
                                  history.events.front().dispatch_key !=
                                      codec::move_recovery::dispatch_key)
                                return failure(ErrorReason::InvalidData,
                                               "Unsupported Move History");
                              auto decoded =
                                  codec::move_recovery::decode(history.events.front().information);
                              if (auto* error = std::get_if<codec::move_recovery::Error>(&decoded))
                                return failure(ErrorReason::InvalidData, error->message);
                              return std::get<storage::NormalRepository::MoveInformation>(
                                  std::move(decoded));
                            },
                            history);
                    auto continuation = work.template compute<ContinueMoveDestination>(
                        [](const RuntimeTicket& ticket,
                           const storage::NormalRepository::MoveInformation& info) {
                          return ContinueMoveDestination{ticket, info};
                        },
                        ticket, information);
                    auto publication = work.execute_required(continuation);
                    auto removal = work.template compute<RemoveMovedSource>(
                        [](const PublishedMove& value) { return RemoveMovedSource{value}; },
                        publication);
                    [[maybe_unused]] auto removed = work.execute_required(removal);
                    // Full authoritative reconstruction is necessary before any affected service.
                    [[maybe_unused]] auto refreshed =
                        work.execute_required(RefreshRequest{RepositoryScope{}});
                    auto synchronize = work.template compute<SynchronizeMovedRecord>(
                        [](const PublishedMove& value) { return SynchronizeMovedRecord{value}; },
                        publication);
                    [[maybe_unused]] auto synchronized = work.execute_required(synchronize);
                    auto close = work.template compute<CloseJournalTicket>(
                        [](const RuntimeTicket& ticket) { return CloseJournalTicket{ticket}; },
                        ticket);
                    return work.execute_required(close);
                  },
                  [&](auto& write) {
                    auto information =
                        write.template compute<storage::NormalRepository::WriteInformation>(
                            [](const recovery::TicketHistory& history)
                                -> core::Result<storage::NormalRepository::WriteInformation,
                                                ApplicationError> {
                              if (history.closed || history.events.size() != 1)
                                return failure(ErrorReason::InvalidData,
                                               "Unsupported Record write History");
                              auto decoded = codec::record_write_recovery::decode(
                                  history.events.front().information);
                              if (auto* error =
                                      std::get_if<codec::record_write_recovery::Error>(&decoded))
                                return failure(ErrorReason::InvalidData, error->message);
                              auto info = std::get<storage::NormalRepository::WriteInformation>(
                                  std::move(decoded));
                              if (history.events.front().dispatch_key !=
                                  codec::record_write_recovery::dispatch_key(info))
                                return failure(ErrorReason::InvalidData,
                                               "Record dispatch context mismatch");
                              return info;
                            },
                            history);
                    auto continuation = write.template compute<ContinueEntryWrite>(
                        [](const RuntimeTicket& ticket,
                           const storage::NormalRepository::WriteInformation& info) {
                          return ContinueEntryWrite{ticket, info};
                        },
                        ticket, information);
                    [[maybe_unused]] auto completed = write.execute_required(continuation);
                    [[maybe_unused]] auto refreshed =
                        write.execute_required(RefreshRequest{RepositoryScope{}});
                    auto close = write.template compute<CloseJournalTicket>(
                        [](const RuntimeTicket& ticket) { return CloseJournalTicket{ticket}; },
                        ticket);
                    return write.execute_required(close);
                  });
            },
            [&](auto& idle) { return idle.execute_required(EnsureRecoveryCatalog{}); });
      });
  builder.return_value(result);
  return builder.finish();
}

std::shared_ptr<const InstructionContracts>
make_instruction_contracts(EditLocks& edit_locks, storage::NormalRepository& repository,
                           storage::CatalogCoordinator& coordinator) {
  const storage::RepositoryMutationError abandoned_move{
      storage::MutationFailureStage::AuthoritativeStateMayHaveChanged,
      storage::StorageError{storage::StorageErrorCode::OperationFailure,
                            {},
                            "Move execution ended before Catalog synchronization",
                            {},
                            true},
      {}};
  return InstructionHandlers::contracts(
      [&coordinator](const Command& command, const ExecutionContext& context) {
        return plan_command(command, context, coordinator);
      },
      [&edit_locks, &repository, &coordinator](
          const Command& command, const ExecutionContext& context, AuthoritativeEffect* effect) {
        return dispatch_instruction(command, context, edit_locks, repository, coordinator, effect);
      },
      [&coordinator, abandoned_move](const AuthoritativeEffect& effect) {
        // Notify before release without allocating protocol/callback state on
        // fatal unwind. No-op abandonment has no new authoritative effects.
        if (effect.status != AuthoritativeChangeStatus::NotApplied)
          (void)coordinator.document_update_callback()(std::cref(abandoned_move));
      },
      [&repository, &coordinator](const Command& command, const ExecutionContext&)
          -> core::Result<std::monostate, ApplicationError> {
        const auto* open = std::get_if<OpenJournalTicket>(&command);
        if (open && (open->dispatch_key == codec::record_write_recovery::save_key ||
                     open->dispatch_key == codec::record_write_recovery::create_key ||
                     open->dispatch_key == codec::record_write_recovery::directory_create_key))
          return failure(
              ErrorReason::InvalidReservation,
              "Record write context requires its validated native persistence capability");
        if (!open || open->dispatch_key != codec::move_recovery::dispatch_key)
          return std::monostate{};
        auto decoded = codec::move_recovery::decode(open->information);
        if (auto* error = std::get_if<codec::move_recovery::Error>(&decoded))
          return failure(ErrorReason::InvalidData, error->message);
        const auto& info = std::get<codec::move_recovery::Information>(decoded);
        auto checked =
            inspect_move(PublishRecordDestination{info.id, info.type, info.source, info.destination,
                                                  info.modified, info.source_revision},
                         info.expected, repository, coordinator);
        if (auto* error = std::get_if<ApplicationError>(&checked)) return *error;
        auto current =
            std::get<std::optional<storage::NormalRepository::MoveInformation>>(std::move(checked));
        if (!current)
          return failure(ErrorReason::InvalidMutation, "No-op Move must not establish a Ticket");
        current->staging_identity = info.staging_identity;
        auto canonical = codec::move_recovery::encode(*current);
        auto supplied = codec::move_recovery::encode(info);
        if (!std::holds_alternative<std::string>(canonical) ||
            !std::holds_alternative<std::string>(supplied) ||
            std::get<std::string>(canonical) != std::get<std::string>(supplied))
          return failure(ErrorReason::DependenciesChanged,
                         "Move context does not match authorized current state");
        return std::monostate{};
      });
}

CommandSubmission command_submission(OperationRequest request, Session session) {
  ExecutionContext context{std::move(session), {}, {}};
  auto command = std::visit(
      [&](auto&& value) -> Command {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, MutationRequest>) {
          context.mutation_id = value.mutation_id;
          return std::visit(
              [&](auto&& payload) -> Command {
                using P = std::decay_t<decltype(payload)>;
                if constexpr (std::is_same_v<P, MoveRecordRequest> ||
                              std::is_same_v<P, MoveDocumentRequest> ||
                              std::is_same_v<P, MoveTodoRequest>) {
                  return MoveCommand{payload.id, payload.directory_id, payload.modified,
                                     payload.expected};
                } else {
                  if constexpr (creates<P>) context.allocated_id = core::Id::generate();
                  return std::move(payload);
                }
              },
              std::move(value.payload));
        } else {
          return std::move(value);
        }
      },
      std::move(request));
  return {std::move(command), std::move(context)};
}

CommandProgram<OperationResponse> make_command(CommandSubmission submission) {
  const auto failure_context = mutation_failure_context(submission.command, submission.context);
  return std::visit(
      [&](auto&& command) -> CommandProgram<OperationResponse> {
        using T = std::decay_t<decltype(command)>;
        if constexpr (std::is_same_v<T, MoveCommand>) {
          return move_program(std::move(command), failure_context);
        } else if constexpr (std::is_same_v<T, CreateLogRequest> ||
                             std::is_same_v<T, CreateDocumentRequest> ||
                             std::is_same_v<T, CreateTodoRequest>) {
          if (!submission.context.allocated_id)
            throw std::logic_error("Managed Create has no allocated Entry identity");
          return create_program(std::move(command), *submission.context.allocated_id,
                                failure_context);
        } else if constexpr (update_request<T>) {
          return save_program(std::move(command), failure_context);
        } else if constexpr (backend_private<T> || std::is_same_v<T, MoveCommand>) {
          throw std::logic_error("Backend-private instruction cannot be submitted directly");
        } else {
          return simple_program(std::move(command), failure_context);
        }
      },
      std::move(submission.command));
}

} // namespace folio::application::internal
