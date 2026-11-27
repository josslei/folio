#pragma once
#include <string_view>
namespace folio::core::storage::codec::internal {
/// Test-only exception injection at codec adapter boundaries. Install before work;
/// restore after draining. No production caller installs a hook.
inline void (*before_operation)(std::string_view) = nullptr;
inline void check_test_hook(std::string_view boundary) {
  if (before_operation) before_operation(boundary);
}
} // namespace folio::core::storage::codec::internal
