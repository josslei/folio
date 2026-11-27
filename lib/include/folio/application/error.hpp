#pragma once

#include <folio/core/result.hpp>
#include <folio/application/revision.hpp>
#include <folio/content/semantic_parser.hpp>
#include <optional>
#include <folio/core/ownership.hpp>

#include <string>
#include <vector>

namespace folio::application {

enum class ErrorCategory {
  InvalidRequest,
  TargetUnavailable,
  FilesystemFailure,
  AuthoritativeDataProblem,
  ConnectionFailure,
  InternalFailure,
  ApplicationUnavailable
};

enum class ErrorReason {
  InvalidQuery,
  WrongRecordType,
  NotFound,
  StaleLocation,
  InvalidData,
  UnsupportedVersion,
  IdentityConflict,
  UnsafePath,
  AccessDenied,
  IoFailure,
  ConnectionLost,
  Timeout,
  BackendUnavailable,
  ProtocolError,
  IncompatibleProtocol,
  MetadataUnavailable,
  ResourceLimit,
  UnexpectedFailure,
  NotImplemented,
  InvalidMutation,
  LockConflict,
  EditLockRequired,
  CatalogSynchronizationFailed,
  FullRefreshRequired,
  EntryWriteProtected,
  RevisionConflict,
  DependenciesChanged,
  InvalidReservation,
  OwnershipInvalid,
  UnsupportedCreationIntent
};

// Presentation choices, not automatic retries or guarantees of success.
// Authoritative Recovery remains deferred; Refresh rebuilds Catalog only.
// See docs/contracts/mutations.md.
enum class ErrorAction { Retry, ReloadView, Reconnect, ResolveExternally, Dismiss, Refresh };
enum class ContentField { Body, Notes };

/// Stable, content-safe context for a Semantic Parser diagnostic. Source ranges
/// address the named Record content field; no body text or physical locator is
/// included.
struct ContentDiagnostic {
  core::Id record_id;
  ContentField field;
  content::DiagnosticCode code;
  content::SourceRange source;
  std::optional<core::Id> target;
};

/// Bounded structural context, without content text or physical paths.
struct OwnershipDiagnostic {
  core::OwnershipIssue issue;
  core::Id record_id;
  std::optional<core::Id> target;
  std::optional<ContentField> field;
  std::optional<content::SourceRange> source;
};
inline std::vector<OwnershipDiagnostic>
ownership_diagnostics(const std::vector<core::OwnershipRecord>& records,
                      const std::vector<core::OwnershipDiagnostic>& diagnostics) {
  std::vector<OwnershipDiagnostic> result;
  for (const auto& diagnostic : diagnostics) {
    if (result.size() == 128) break;
    std::optional<ContentField> field;
    if (diagnostic.source) {
      for (const auto& record : records)
        if (record.id == diagnostic.record) {
          field =
              record.type == core::CompositionType::Todo ? ContentField::Notes : ContentField::Body;
          break;
        }
    }
    result.push_back(
        {diagnostic.issue, diagnostic.record, diagnostic.target, field, diagnostic.source});
  }
  return result;
}

/// Safe presentation data: why the operation failed and possible user actions.
/// Actions are suggestions, not commands. For mutations, consult status/evidence
/// separately; this error alone does not establish whether data was persisted.
struct ApplicationError {
  ErrorCategory category;
  ErrorReason reason;
  std::string message;
  std::vector<ErrorAction> available_actions;
  std::optional<ContentDiagnostic> content_diagnostic;
  std::vector<OwnershipDiagnostic> ownership_diagnostics;
};

enum class WarningReason { CatalogInconsistent, EntryReadOnly, OwnershipInvalid };

struct ApplicationWarning {
  WarningReason reason;
  std::string message;
  std::vector<ErrorAction> available_actions;
  std::optional<ContentDiagnostic> content_diagnostic;
  std::vector<OwnershipDiagnostic> ownership_diagnostics;
};

/// Successful Access data accompanied by Application warnings.
template <class T> struct Annotated {
  T value;
  std::vector<ApplicationWarning> annotation;
  std::optional<Revision> revision; // authoritative file read evidence only
};

template <class T> using AccessResult = core::Result<T, ApplicationError>;

} // namespace folio::application
