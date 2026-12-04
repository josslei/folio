#pragma once
#include <folio/persistence/persistence.hpp>
#include "persistence/internal/filesystem_test_hooks.hpp"
#include "persistence/internal/atomic_write.hpp"
namespace folio::core::storage::internal {
using persistence::internal::set_lifecycle_sync_for_testing;
}
