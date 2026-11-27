#pragma once

#include "execution/resource.hpp"
#include "ipc/connection_session.hpp"
#include <folio/core/ownership.hpp>
#include <folio/ipc/application_protocol.hpp>

#include <cstdint>
#include <functional>
#include <optional>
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
struct RelocateRecord {
  core::Id id;
  core::RecordType type;
  std::optional<core::Id> source;
  std::optional<core::Id> destination;
  core::TimestampContext modified;
  Revision inspected_revision;
};
using Command =
    std::variant<BrowseRequest, QueryRecordsRequest, ListDirectoriesRequest, LoadLogRequest,
                 LoadDocumentRequest, LoadTodoRequest, LoadDirectoryRequest, CreateLogRequest,
                 CreateDocumentRequest, CreateTodoRequest, UpdateLogRequest, UpdateDocumentRequest,
                 UpdateTodoRequest, MoveCommand, CreateDirectoryRequest, RenameDirectoryRequest,
                 SetTodoStatusRequest, AcquireEditRequest, ReleaseEditRequest,
                 CheckConsistencyRequest, RefreshRequest, InspectPlacement, InspectExistence,
                 LoadRecordRequest, InspectOwnershipSnapshot, InspectExistenceBatch,
                 PersistMutation, RelocateRecord>;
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
FOLIO_INSTRUCTION_TRAITS(RelocateRecord, NormalMutationResponse, BackendPrivate);

#undef FOLIO_INSTRUCTION_TRAITS

template <class T>
concept Instruction = requires { typename InstructionTraits<std::decay_t<T>>::Value; };
struct ExecutionContext {
  Session session;
  std::optional<MutationId> mutation_id;
  std::optional<core::Id> allocated_id;
};
struct AuthoritativeEffect {
  std::uint32_t instruction_sequence;
  AuthoritativeChangeStatus status;
  MutationEvidence evidence;
};
template <class T> struct InstructionResult {
  core::Result<T, ApplicationError> result;
  std::optional<AuthoritativeEffect> effect;
};
using CommandValue =
    std::variant<Annotated<BrowseResult>, Annotated<std::vector<core::RecordMetadata>>,
                 Annotated<std::vector<core::DirectoryMetadata>>, Annotated<core::Log::Snapshot>,
                 Annotated<core::Document::Snapshot>, Annotated<core::Todo::Snapshot>,
                 Annotated<core::Directory::Snapshot>, NormalMutationResponse, std::monostate,
                 ConsistencyCheckResult, Placement, bool, LoadedRecord, OwnershipSnapshot,
                 std::vector<bool>>;
struct InstructionPlan {
  ResourceSet resources;
  RequestPurpose purpose = RequestPurpose::Access;
  std::optional<MutationEvidence> initial_effect;
  bool composite_only = false;
};
using InstructionPlanner = std::function<core::Result<InstructionPlan, ApplicationError>(
    const Command&, const ExecutionContext&)>;
using InstructionHandler = std::function<core::Result<CommandValue, ApplicationError>(
    const Command&, const ExecutionContext&, AuthoritativeEffect*)>;
struct InstructionContracts {
private:
  friend class ProcessEnvironment;
  friend struct InstructionHandlers;
  friend struct HandlerTestAccess;
  InstructionPlanner plan;
  InstructionHandler execute;
};
struct CommandSubmission {
  Command command;
  ExecutionContext context;
};
/// Decode adaptation only: no I/O, parsing, execution or fabricated Session.
CommandSubmission command_submission(OperationRequest request, Session session);
} // namespace folio::application::internal
