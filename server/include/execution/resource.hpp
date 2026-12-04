#pragma once

#include <algorithm>
#include <compare>
#include <string>
#include <vector>

namespace folio::application::internal {

enum class ResourceKind { Entry, Placement, Ownership, WriterPermit };
enum class ResourceAccess { Read, Write };
struct ResourceKey {
  ResourceKind kind;
  std::string identity;
  auto operator<=>(const ResourceKey&) const = default;
};
struct ResourceRequirement {
  ResourceKey key;
  ResourceAccess access;
};
using ResourceSet = std::vector<ResourceRequirement>;
enum class RequestPurpose { Access, Mutation, Check, Refresh, Recovery };

inline bool resource_conflict(const ResourceSet& left, const ResourceSet& right) {
  for (const auto& a : left)
    for (const auto& b : right)
      if (a.key == b.key &&
          (a.access == ResourceAccess::Write || b.access == ResourceAccess::Write))
        return true;
  return false;
}
inline ResourceSet normalize_resources(ResourceSet resources) {
  std::sort(resources.begin(), resources.end(),
            [](const auto& a, const auto& b) { return a.key < b.key; });
  ResourceSet result;
  result.reserve(resources.size());
  for (auto& resource : resources) {
    if (!result.empty() && result.back().key == resource.key) {
      if (resource.access == ResourceAccess::Write) result.back().access = ResourceAccess::Write;
    } else
      result.push_back(std::move(resource));
  }
  return result;
}
inline bool covers(const ResourceSet& granted, const ResourceSet& required) {
  return std::all_of(required.begin(), required.end(), [&](const auto& need) {
    return std::any_of(granted.begin(), granted.end(), [&](const auto& have) {
      return have.key == need.key &&
             (have.access == ResourceAccess::Write || have.access == need.access);
    });
  });
}
inline ResourceRequirement entry_resource(std::string id, ResourceAccess access) {
  return {{ResourceKind::Entry, std::move(id)}, access};
}
inline ResourceRequirement writer_permit() {
  return {{ResourceKind::WriterPermit, {}}, ResourceAccess::Write};
}
} // namespace folio::application::internal
