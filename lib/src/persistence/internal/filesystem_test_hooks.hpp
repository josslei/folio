#pragma once

#include "persistence/internal/atomic_write.hpp"

namespace folio::persistence::internal {
/// Testing only: thread-local atomic-writer sync override; no production override.
/// Tests must restore the returned prior hook.
SyncFile set_atomic_sync_for_testing(SyncFile sync) noexcept;
/// Testing only: lifecycle durability sync override, independent of atomic writes.
SyncFile set_lifecycle_sync_for_testing(SyncFile sync) noexcept;
} // namespace folio::persistence::internal
