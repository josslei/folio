#pragma once

#include "storage/normal_repository.hpp"
#include <optional>
#include <stdexcept>

namespace folio::application::internal {
/// Explicit evidence of an implementation defect. Ordinary invalid authoritative
/// data and environmental errors must continue through operational result types.
/// Repository adds observed persistence progress before rethrowing this marker.
class InvariantError : public std::logic_error {
public:
  using std::logic_error::logic_error;
  std::optional<core::storage::RepositoryMutationError> persistence;
  bool catalog_synchronization = false;
};
} // namespace folio::application::internal
