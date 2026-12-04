#include "operations/catalog_instructions.hpp"
#include <folio/logging/logging.hpp>
namespace folio::application::internal {
namespace storage = core::storage;
namespace {
ApplicationError error(ErrorReason reason, const char* message) {
  return {ErrorCategory::AuthoritativeDataProblem,
          reason,
          message,
          {ErrorAction::Refresh, ErrorAction::Dismiss}};
}
ApplicationError unavailable() {
  return {ErrorCategory::ApplicationUnavailable,
          ErrorReason::MetadataUnavailable,
          "Application metadata unavailable",
          {ErrorAction::Dismiss}};
}
ApplicationError full_required() {
  return error(ErrorReason::FullRefreshRequired,
               "Reconciliation requires an explicit Full Refresh");
}
ApplicationError scan_error(const storage::StorageError& value) {
  try {
    SPDLOG_WARN("Catalog maintenance failed (StorageError code={})", static_cast<int>(value.code));
  } catch (...) {
    // Diagnostics must not replace the operation's structured failure.
  }
  auto result =
      error(value.code == storage::StorageErrorCode::DuplicateId ? ErrorReason::IdentityConflict
                                                                 : ErrorReason::InvalidData,
            "Authoritative metadata could not be reconciled");
  result.content_diagnostic = value.content_diagnostic;
  result.ownership_diagnostics = value.ownership_diagnostics;
  return result;
}
ApplicationError scan_error(const persistence::FileError& value) {
  try {
    SPDLOG_WARN("Catalog maintenance failed (FileError code={})", static_cast<int>(value.code));
  } catch (...) {
    // Diagnostics must not replace the operation's structured failure.
  }
  if (value.code == persistence::FileErrorCode::InvalidPath)
    return {ErrorCategory::AuthoritativeDataProblem,
            ErrorReason::UnsafePath,
            "The selected Repository scope has an unsafe layout",
            {ErrorAction::ResolveExternally, ErrorAction::Dismiss}};
  if (value.system_error == std::errc::permission_denied ||
      value.system_error == std::errc::operation_not_permitted)
    return {ErrorCategory::FilesystemFailure,
            ErrorReason::AccessDenied,
            "Access to the selected Repository scope was denied",
            {ErrorAction::ResolveExternally, ErrorAction::Retry, ErrorAction::Dismiss}};
  return {ErrorCategory::FilesystemFailure,
          ErrorReason::IoFailure,
          "Unable to read the selected Repository scope",
          {ErrorAction::Retry, ErrorAction::Dismiss}};
}
ApplicationError translate(const storage::CoordinatorError& value) {
  if (value.storage_error) return scan_error(*value.storage_error);
  if (value.file_error) return scan_error(*value.file_error);
  switch (value.code) {
  case storage::CoordinatorErrorCode::Unavailable:
  case storage::CoordinatorErrorCode::Lifecycle:
    return unavailable();
  case storage::CoordinatorErrorCode::FullRefreshRequired:
    return full_required();
  case storage::CoordinatorErrorCode::NotFound:
    return {ErrorCategory::TargetUnavailable,
            ErrorReason::NotFound,
            value.message,
            {ErrorAction::ReloadView, ErrorAction::Dismiss}};
  case storage::CoordinatorErrorCode::InvalidScope:
    return {ErrorCategory::InvalidRequest,
            ErrorReason::InvalidQuery,
            value.message,
            {ErrorAction::Dismiss}};
  default:
    return error(ErrorReason::InvalidData, "Full Refresh could not rebuild Catalog");
  }
}
} // namespace
core::Result<ConsistencyCheckResult, ApplicationError>
check_catalog(storage::CatalogMaintenance& maintenance, storage::CatalogCoordinator& coordinator,
              const DirectoryRef& scope) {
  auto result = maintenance.check(coordinator, scope);
  if (auto* error = std::get_if<storage::CoordinatorError>(&result)) return translate(*error);
  return std::get<ConsistencyCheckResult>(result);
}
core::Result<std::monostate, ApplicationError>
refresh_catalog(storage::CatalogMaintenance& maintenance, storage::CatalogCoordinator& coordinator,
                const RefreshScope& scope) {
  auto result = maintenance.refresh(coordinator, scope);
  if (auto* error = std::get_if<storage::CoordinatorError>(&result)) return translate(*error);
  return std::monostate{};
}
} // namespace folio::application::internal
