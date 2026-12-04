#pragma once

#include "execution/resource.hpp"
#include "storage/normal_repository.hpp"
#include "recovery/journal.hpp"
#include "ipc/connection_session.hpp"
#include <folio/core/ownership.hpp>
#include <folio/ipc/application_protocol.hpp>

#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <variant>
#include <vector>

namespace folio::application::internal {

/// Owning, typed business instructions. Existing wire argument structs are reused;
/// request identity, Session and allocated Create identity belong to execution context.
struct InspectPlacement {
  core::Id id;
};
struct InspectExistence {
  core::RecordType type;
  core::Id id;
};
struct LoadRecordRequest {
  core::RecordType type;
  core::Id id;
};
struct InspectOwnershipSnapshot {
  core::Id id;
};
struct OwnershipTarget {
  core::CompositionType type;
  core::Id id;
};
struct InspectExistenceBatch {
  std::vector<OwnershipTarget> targets;
};
using LoadedRecord =
    std::variant<Annotated<core::Log::Snapshot>, Annotated<core::Document::Snapshot>,
                 Annotated<core::Todo::Snapshot>>;
struct OwnershipSnapshot {
  std::optional<core::Id> owner;
  std::optional<core::CompositionType> owner_type;
  core::OwnershipGraph graph;
  bool read_only = false;
};
struct Placement {
  core::RecordType type;
  std::optional<core::Id> directory;
  Revision revision;
};
struct MoveCommand {
  core::Id id;
  std::optional<core::Id> directory_id;
  core::TimestampContext modified;
  std::optional<Revision> expected;
};
using PersistedMutation = std::variant<CreateLogRequest, CreateDocumentRequest, CreateTodoRequest,
                                       UpdateLogRequest, UpdateDocumentRequest, UpdateTodoRequest>;
struct PersistMutation {
  PersistedMutation mutation;
};
struct PublishRecordDestination {
  core::Id id;
  core::RecordType type;
  std::optional<core::Id> source;
  std::optional<core::Id> destination;
  core::TimestampContext modified;
  Revision inspected_revision;
  std::optional<std::string> protection_ticket;
};
struct InspectMoveProtection {
  PublishRecordDestination move;
  std::optional<Revision> expected;
};
struct DiscoverRecoveryTicket {};
struct EnsureRecoveryCatalog {};
/// Runtime receipt of an actual destination publication, never a prepared plan.
/// Only trusted publication creates it; subsequent instructions share progress.
class PublishedMove {
public:
  const core::storage::NormalRepository::PublishedRecord& publication() const {
    return publication_;
  }
  std::shared_ptr<const void> identity() const { return identity_; }
  bool recovery_execution() const { return recovery_; }

private:
  friend struct InstructionHandlers;
  explicit PublishedMove(core::storage::NormalRepository::PublishedRecord publication,
                         std::shared_ptr<const void> identity, bool recovery = false)
      : publication_(std::move(publication)), identity_(std::move(identity)), recovery_(recovery) {}
  core::storage::NormalRepository::PublishedRecord publication_;
  std::shared_ptr<const void> identity_;
  bool recovery_ = false;
};
struct RemoveMovedSource {
  PublishedMove move;
};
struct SynchronizeMovedRecord {
  PublishedMove move;
};

/// Copyable Process value sharing one move-only native handle. Construction is
/// trusted; IR constants contain only references, never native Ticket creation.
class RuntimeTicket {
public:
  const std::string& identity() const {
    if (!ticket_) throw std::logic_error("Runtime Ticket was moved from");
    return ticket_->identity();
  }

private:
  friend struct JournalInstructions;
  explicit RuntimeTicket(recovery::Ticket ticket, std::shared_ptr<void> active = {})
      : ticket_(std::make_shared<recovery::Ticket>(std::move(ticket))), active_(std::move(active)) {
  }
  std::shared_ptr<recovery::Ticket> ticket_;
  std::shared_ptr<void> active_;
};
struct OpenJournalTicket {
  std::string dispatch_key;
  std::string information;
};
struct AccessJournalTicket {
  std::string identity;
};
struct ReadJournalHistory {
  RuntimeTicket ticket;
};
struct AppendJournalInformation {
  RuntimeTicket ticket;
  std::string information;
};
struct CloseJournalTicket {
  RuntimeTicket ticket;
};

struct ContinueEntryWrite {
  RuntimeTicket ticket;
  core::storage::NormalRepository::WriteInformation information;
};
struct ContinueMoveDestination {
  RuntimeTicket ticket;
  core::storage::NormalRepository::MoveInformation information;
};

using Command = std::variant<
    BrowseRequest, QueryRecordsRequest, ListDirectoriesRequest, LoadLogRequest, LoadDocumentRequest,
    LoadTodoRequest, LoadDirectoryRequest, CreateLogRequest, CreateDocumentRequest,
    CreateTodoRequest, UpdateLogRequest, UpdateDocumentRequest, UpdateTodoRequest, MoveCommand,
    CreateDirectoryRequest, RenameDirectoryRequest, SetTodoStatusRequest, AcquireEditRequest,
    ReleaseEditRequest, CheckConsistencyRequest, RefreshRequest, InspectPlacement, InspectExistence,
    LoadRecordRequest, InspectOwnershipSnapshot, InspectExistenceBatch, PersistMutation,
    PublishRecordDestination, RemoveMovedSource, SynchronizeMovedRecord, OpenJournalTicket,
    AccessJournalTicket, ReadJournalHistory, AppendJournalInformation, CloseJournalTicket,
    InspectMoveProtection, DiscoverRecoveryTicket, ContinueMoveDestination, EnsureRecoveryCatalog,
    ContinueEntryWrite>;
enum class InstructionScope { Public, BackendPrivate, CompositeOnly };
template <class Instruction> struct InstructionTraits;

#define FOLIO_INSTRUCTION_TRAITS(type, value, scope)                                               \
  template <> struct InstructionTraits<type> {                                                     \
    using Value = value;                                                                           \
    static constexpr InstructionScope scope = InstructionScope::scope;                             \
  }

FOLIO_INSTRUCTION_TRAITS(BrowseRequest, Annotated<BrowseResult>, Public);
FOLIO_INSTRUCTION_TRAITS(QueryRecordsRequest, Annotated<std::vector<core::RecordMetadata>>, Public);
FOLIO_INSTRUCTION_TRAITS(ListDirectoriesRequest, Annotated<std::vector<core::DirectoryMetadata>>,
                         Public);
FOLIO_INSTRUCTION_TRAITS(LoadLogRequest, Annotated<core::Log::Snapshot>, Public);
FOLIO_INSTRUCTION_TRAITS(LoadDocumentRequest, Annotated<core::Document::Snapshot>, Public);
FOLIO_INSTRUCTION_TRAITS(LoadTodoRequest, Annotated<core::Todo::Snapshot>, Public);
FOLIO_INSTRUCTION_TRAITS(LoadDirectoryRequest, Annotated<core::Directory::Snapshot>, Public);
FOLIO_INSTRUCTION_TRAITS(CreateLogRequest, NormalMutationResponse, CompositeOnly);
FOLIO_INSTRUCTION_TRAITS(CreateDocumentRequest, NormalMutationResponse, CompositeOnly);
FOLIO_INSTRUCTION_TRAITS(CreateTodoRequest, NormalMutationResponse, CompositeOnly);
FOLIO_INSTRUCTION_TRAITS(UpdateLogRequest, NormalMutationResponse, CompositeOnly);
FOLIO_INSTRUCTION_TRAITS(UpdateDocumentRequest, NormalMutationResponse, CompositeOnly);
FOLIO_INSTRUCTION_TRAITS(UpdateTodoRequest, NormalMutationResponse, CompositeOnly);
FOLIO_INSTRUCTION_TRAITS(MoveCommand, NormalMutationResponse, CompositeOnly);
FOLIO_INSTRUCTION_TRAITS(CreateDirectoryRequest, NormalMutationResponse, Public);
FOLIO_INSTRUCTION_TRAITS(RenameDirectoryRequest, NormalMutationResponse, Public);
FOLIO_INSTRUCTION_TRAITS(SetTodoStatusRequest, NormalMutationResponse, Public);
FOLIO_INSTRUCTION_TRAITS(AcquireEditRequest, std::monostate, Public);
FOLIO_INSTRUCTION_TRAITS(ReleaseEditRequest, std::monostate, Public);
FOLIO_INSTRUCTION_TRAITS(CheckConsistencyRequest, ConsistencyCheckResult, Public);
FOLIO_INSTRUCTION_TRAITS(RefreshRequest, std::monostate, Public);
FOLIO_INSTRUCTION_TRAITS(InspectPlacement, Placement, BackendPrivate);
FOLIO_INSTRUCTION_TRAITS(InspectExistence, bool, BackendPrivate);
FOLIO_INSTRUCTION_TRAITS(LoadRecordRequest, LoadedRecord, BackendPrivate);
FOLIO_INSTRUCTION_TRAITS(InspectOwnershipSnapshot, OwnershipSnapshot, BackendPrivate);
FOLIO_INSTRUCTION_TRAITS(InspectExistenceBatch, std::vector<bool>, BackendPrivate);
FOLIO_INSTRUCTION_TRAITS(PersistMutation, NormalMutationResponse, BackendPrivate);
FOLIO_INSTRUCTION_TRAITS(PublishRecordDestination, PublishedMove, BackendPrivate);
FOLIO_INSTRUCTION_TRAITS(RemoveMovedSource, std::monostate, BackendPrivate);
FOLIO_INSTRUCTION_TRAITS(SynchronizeMovedRecord, NormalMutationResponse, BackendPrivate);

FOLIO_INSTRUCTION_TRAITS(InspectMoveProtection,
                         std::optional<core::storage::NormalRepository::MoveInformation>,
                         BackendPrivate);
FOLIO_INSTRUCTION_TRAITS(DiscoverRecoveryTicket, std::optional<RuntimeTicket>, BackendPrivate);
FOLIO_INSTRUCTION_TRAITS(ContinueMoveDestination, PublishedMove, BackendPrivate);
FOLIO_INSTRUCTION_TRAITS(ContinueEntryWrite, std::monostate, BackendPrivate);
FOLIO_INSTRUCTION_TRAITS(EnsureRecoveryCatalog, std::monostate, BackendPrivate);
FOLIO_INSTRUCTION_TRAITS(OpenJournalTicket, RuntimeTicket, BackendPrivate);
FOLIO_INSTRUCTION_TRAITS(AccessJournalTicket, RuntimeTicket, BackendPrivate);
FOLIO_INSTRUCTION_TRAITS(ReadJournalHistory, recovery::TicketHistory, BackendPrivate);
FOLIO_INSTRUCTION_TRAITS(AppendJournalInformation, std::monostate, BackendPrivate);
FOLIO_INSTRUCTION_TRAITS(CloseJournalTicket, std::monostate, BackendPrivate);

#undef FOLIO_INSTRUCTION_TRAITS

template <class T>
concept Instruction = requires { typename InstructionTraits<std::decay_t<T>>::Value; };
struct JournalEffect;
struct ExecutionContext {
  Session session;
  std::optional<MutationId> mutation_id;
  std::optional<core::Id> allocated_id;
  /// Borrowed only during one trusted instruction invocation. Process owns this
  /// separate evidence slot; never retained by Commands or native capabilities.
  JournalEffect* journal = nullptr;
};
struct AuthoritativeEffect {
  std::uint32_t instruction_sequence;
  AuthoritativeChangeStatus status;
  MutationEvidence evidence;
  // Move continuations update this one logical effect under the original Reservation.
  std::shared_ptr<const void> move_publication;
  unsigned reservation_generation = 0;
  bool move_finished = false;
};
/// Journal observations are not business authoritative effects. Retained before
/// dispatch and updated in place, including when a fatal exception escapes.
struct JournalEffect {
  std::uint32_t instruction_sequence = 0;
  recovery::Evidence evidence;
  std::optional<recovery::JournalError> error;
};
template <class T> struct InstructionResult {
  core::Result<T, ApplicationError> result;
  std::optional<AuthoritativeEffect> effect;
  std::optional<JournalEffect> journal_effect;
};
using CommandValue =
    std::variant<Annotated<BrowseResult>, Annotated<std::vector<core::RecordMetadata>>,
                 Annotated<std::vector<core::DirectoryMetadata>>, Annotated<core::Log::Snapshot>,
                 Annotated<core::Document::Snapshot>, Annotated<core::Todo::Snapshot>,
                 Annotated<core::Directory::Snapshot>, NormalMutationResponse, std::monostate,
                 ConsistencyCheckResult, Placement, bool, LoadedRecord, OwnershipSnapshot,
                 std::vector<bool>, PublishedMove, RuntimeTicket, recovery::TicketHistory,
                 std::optional<RuntimeTicket>,
                 std::optional<core::storage::NormalRepository::MoveInformation>>;
struct InstructionPlan {
  ResourceSet resources;
  RequestPurpose purpose = RequestPurpose::Access;
  std::optional<MutationEvidence> initial_effect;
  bool composite_only = false;
  std::shared_ptr<const void> move_continuation;
};
using InstructionPlanner = std::function<core::Result<InstructionPlan, ApplicationError>(
    const Command&, const ExecutionContext&)>;
using InstructionHandler = std::function<core::Result<CommandValue, ApplicationError>(
    const Command&, const ExecutionContext&, AuthoritativeEffect*)>;
struct InstructionContracts {
private:
  friend class ProcessEnvironment;
  friend class Reservation;
  friend struct InstructionHandlers;
  friend struct HandlerTestAccess;
  InstructionPlanner plan;
  InstructionHandler execute;
  // Optional business-module guard for reserved Journal dispatch semantics.
  std::function<core::Result<std::monostate, ApplicationError>(const Command&,
                                                               const ExecutionContext&)>
      validate_journal;
  std::function<void(const AuthoritativeEffect&)> abandon_move;
};
struct CommandSubmission {
  Command command;
  ExecutionContext context;
};
/// Decode adaptation only: no I/O, parsing, execution or fabricated Session.
CommandSubmission command_submission(OperationRequest request, Session session);
} // namespace folio::application::internal
