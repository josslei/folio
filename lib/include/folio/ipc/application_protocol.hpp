#pragma once

#include <folio/application/error.hpp>
#include <folio/application/push_notification.hpp>
#include <cstdint>
#include <folio/application/query.hpp>
#include <folio/application/maintenance.hpp>
#include <folio/application/mutation.hpp>
#include <folio/core/log.hpp>
#include <folio/core/document.hpp>

// Shared wire value types, not Backend handlers or the public business API.
namespace folio::application::internal {

/// Connection role is explicit; Push attaches using a single-use session capability.
struct RequestHello {};
struct PushHello {
  core::Id pairing_token;
};
using HelloPayload = std::variant<RequestHello, PushHello>;

struct CheckConsistencyRequest {
  DirectoryRef scope;
};
struct RefreshRequest {
  RefreshScope scope;
};

struct BrowseRequest {
  DirectoryRef dir;
  RecordOrder order;
};

struct QueryRecordsRequest {
  RecordQuery query;
};
struct ListDirectoriesRequest {
  core::DirectoryKind kind;
};
struct LoadLogRequest {
  core::Id id;
};
struct LoadDocumentRequest {
  core::Id id;
};
struct LoadTodoRequest {
  core::Id id;
};

struct LoadDirectoryRequest {
  core::DirectoryKind kind;
  core::Id id;
};

struct AcquireEditRequest {
  core::Id id;
};
struct ReleaseEditRequest {
  core::Id id;
};
// Wire requests stay separate from public method arguments.
// Modification Context is shared operation context, supplied by the Frontend;
// it is neither an editable field nor a version/concurrency token.
struct CreateLogRequest {
  LogEditableFields fields;
  core::TimestampContext created;
  core::TimestampContext modified;
};
struct CreateDocumentRequest {
  DocumentEditableFields fields;
  core::TimestampContext created;
  core::TimestampContext modified;
  std::optional<core::Id> directory_id;
};
struct CreateTodoRequest {
  TodoEditableFields fields;
  core::TimestampContext created;
  core::TimestampContext modified;
  std::optional<core::Id> directory_id;
};
struct UpdateLogRequest {
  core::Id id;
  LogEditableFields fields;
  core::TimestampContext modified;
  std::optional<Revision> expected;
  bool editor = false;
};
struct UpdateDocumentRequest {
  core::Id id;
  DocumentEditableFields fields;
  core::TimestampContext modified;
  std::optional<Revision> expected;
  bool editor = false;
};
struct UpdateTodoRequest {
  core::Id id;
  TodoEditableFields fields;
  core::TimestampContext modified;
  std::optional<Revision> expected;
  bool editor = false;
};
struct MoveDocumentRequest {
  core::Id id;
  std::optional<core::Id> directory_id;
  core::TimestampContext modified;
  std::optional<Revision> expected;
};
struct MoveTodoRequest {
  core::Id id;
  std::optional<core::Id> directory_id;
  core::TimestampContext modified;
  std::optional<Revision> expected;
};
struct CreateDirectoryRequest {
  core::DirectoryKind kind;
  std::string name;
};
// An immediate mutation: ownership is checked and the rename executes as one
// executor action. Directory has no persisted Modification Context.
struct RenameDirectoryRequest {
  core::Id id;
  std::string name;
  std::optional<Revision> expected;
};
struct SetTodoStatusRequest {
  core::Id id;
  core::TodoStatus status;
  core::TimestampContext modified;
  std::optional<Revision> expected;
};

struct MoveRecordRequest {
  core::Id id;
  std::optional<core::Id> directory_id;
  core::TimestampContext modified;
  std::optional<Revision> expected;
};
using MutationPayload =
    std::variant<CreateLogRequest, CreateDocumentRequest, CreateTodoRequest, UpdateLogRequest,
                 UpdateDocumentRequest, UpdateTodoRequest, MoveDocumentRequest, MoveTodoRequest,
                 CreateDirectoryRequest, RenameDirectoryRequest, SetTodoStatusRequest,
                 MoveRecordRequest>;
struct MutationRequest {
  MutationId mutation_id;
  MutationPayload payload;
};
using MutationValue = std::variant<core::LogMetadata, core::DocumentMetadata, core::TodoMetadata,
                                   core::DirectoryMetadata>;
using NormalMutationResponse = MutationResponse<MutationValue>;

using OperationRequest =
    std::variant<BrowseRequest, QueryRecordsRequest, ListDirectoriesRequest, LoadLogRequest,
                 LoadDocumentRequest, LoadTodoRequest, MutationRequest, AcquireEditRequest,
                 ReleaseEditRequest, CheckConsistencyRequest, RefreshRequest, LoadDirectoryRequest>;

using OperationResponse =
    std::variant<Annotated<BrowseResult>, Annotated<std::vector<core::RecordMetadata>>,
                 Annotated<std::vector<core::DirectoryMetadata>>, Annotated<core::Log::Snapshot>,
                 Annotated<core::Document::Snapshot>, Annotated<core::Todo::Snapshot>,
                 ApplicationError, NormalMutationResponse, std::monostate, ConsistencyCheckResult,
                 Annotated<core::Directory::Snapshot>>;

/// Push delivery identity is connection-local, unrelated to Application requests/MutationId.
struct PushEnvelope {
  std::uint64_t sequence;
  PushNotification notification;
};
struct PushReceipt {
  std::uint64_t sequence;
};
inline constexpr std::size_t max_push_notification_payload_bytes = 4096;
inline constexpr std::size_t max_push_bytes = 8192;
inline constexpr std::size_t max_push_ack_bytes = 32;

} // namespace folio::application::internal
