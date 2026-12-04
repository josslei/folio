#pragma once
#include "storage/catalog_maintenance.hpp"
namespace folio::application::internal {
core::Result<ConsistencyCheckResult, ApplicationError>
check_catalog(core::storage::CatalogMaintenance&, core::storage::CatalogCoordinator&,
              const DirectoryRef&);
core::Result<std::monostate, ApplicationError> refresh_catalog(core::storage::CatalogMaintenance&,
                                                               core::storage::CatalogCoordinator&,
                                                               const RefreshScope&);
} // namespace folio::application::internal
