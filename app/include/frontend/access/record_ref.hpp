#pragma once
#include <folio/core/types.hpp>
namespace folio::application {
/// Record identity for Frontend operations, independent of UI or physical location.
struct RecordRef {
  core::RecordType type;
  core::Id id;
  bool operator==(const RecordRef&) const = default;
};
} // namespace folio::application
