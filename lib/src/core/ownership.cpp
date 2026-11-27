#include <folio/core/ownership.hpp>
#include <algorithm>
#include <set>

namespace folio::core {
bool OwnershipGraph::contains(const Id& id) const {
  return owners_.contains(id.to_string());
}
std::optional<Id> OwnershipGraph::owner(const Id& id) const {
  auto found = owners_.find(id.to_string());
  return found == owners_.end() ? std::nullopt : found->second;
}
std::vector<Id> OwnershipGraph::children(const Id& id) const {
  auto found = children_.find(id.to_string());
  return found == children_.end() ? std::vector<Id>{} : found->second;
}
std::vector<Id> OwnershipGraph::ancestors(const Id& id) const {
  std::vector<Id> result;
  for (auto next = owner(id); next; next = owner(*next))
    result.push_back(*next);
  return result;
}
std::vector<Id> OwnershipGraph::descendants(const Id& id) const {
  auto result = children(id);
  for (std::size_t index = 0; index < result.size(); ++index) {
    auto next = children(result[index]);
    result.insert(result.end(), next.begin(), next.end());
  }
  return result;
}
Result<OwnershipGraph, std::vector<OwnershipDiagnostic>>
validate_ownership(const std::vector<OwnershipRecord>& records) {
  std::vector<OwnershipDiagnostic> diagnostics;
  const auto report_diagnostic = [&](OwnershipDiagnostic diagnostic) {
    if (diagnostics.size() < 128) diagnostics.push_back(std::move(diagnostic));
  };
  std::map<std::string, const OwnershipRecord*> identities;
  OwnershipGraph graph;
  for (const auto& record : records) {
    const auto key = record.id.to_string();
    if (!identities.emplace(key, &record).second)
      report_diagnostic({OwnershipIssue::DuplicateIdentity, record.id, {}, {}});
    graph.owners_.emplace(key, std::nullopt);
  }
  std::set<std::string> claimed;
  for (const auto& record : records) {
    for (const auto& declaration : record.declarations) {
      const auto key = declaration.target.to_string();
      const auto report = [&](OwnershipIssue issue) {
        report_diagnostic({issue, record.id, declaration.target, declaration.source});
      };
      if (!claimed.insert(key).second) report(OwnershipIssue::DuplicateDeclaration);
      auto found = identities.find(key);
      if (found == identities.end()) {
        report(OwnershipIssue::MissingTarget);
        continue;
      }
      if (record.id == declaration.target) report(OwnershipIssue::SelfOwnership);
      if (found->second->root_owned) report(OwnershipIssue::ConflictingRoot);
      if (found->second->type != declaration.type) report(OwnershipIssue::TypeMismatch);
      const auto permission = composition_permission(record.type, declaration.type);
      if (permission == CompositionPermission::Forbidden)
        report(OwnershipIssue::InvalidComposition);
      if (permission == CompositionPermission::Unresolved)
        report(OwnershipIssue::UnresolvedComposition);
      graph.owners_.at(key) = record.id;
      graph.children_[record.id.to_string()].push_back(declaration.target);
    }
  }
  for (const auto& record : records) {
    if (!record.root_owned && !claimed.contains(record.id.to_string()))
      report_diagnostic({OwnershipIssue::MissingOwnership, record.id, {}, {}});
  }
  // Iterative coloring bounds traversal and avoids recursion on deep valid trees.
  std::map<std::string, unsigned> colors;
  for (const auto& record : records) {
    std::vector<std::string> path;
    auto next = std::optional<Id>{record.id};
    while (next && colors[next->to_string()] == 0) {
      const auto key = next->to_string();
      colors[key] = 1;
      path.push_back(key);
      next = graph.owner(*next);
    }
    if (next && colors[next->to_string()] == 1)
      report_diagnostic({OwnershipIssue::Cycle, record.id, *next, {}});
    for (const auto& key : path)
      colors[key] = 2;
  }
  if (!diagnostics.empty()) return diagnostics;
  return graph;
}
OwnershipResolution resolve_ownership(const Id& owner,
                                      const content::OwnershipDeclaration& candidate,
                                      const std::vector<content::OwnershipDeclaration>& current,
                                      bool target_exists, const OwnershipGraph* graph) {
  const auto matches = [&](const auto& declaration) {
    return declaration.target == candidate.target;
  };
  const auto count = std::count_if(current.begin(), current.end(), matches);
  if (count > 1) return OwnershipResolution::Conflict;
  if (count == 1) {
    const auto old = std::find_if(current.begin(), current.end(), matches);
    if (old->type != candidate.type) return OwnershipResolution::Conflict;
    if (!target_exists) {
      if (graph && graph->owner(candidate.target) == std::optional<Id>{owner})
        return OwnershipResolution::MissingEstablishedTarget;
      return OwnershipResolution::Ambiguous;
    }
  }
  if (!graph) return OwnershipResolution::Ambiguous;
  if (!target_exists) {
    // A prior published relationship is evidence against assuming a fresh create.
    if (graph->contains(candidate.target)) return OwnershipResolution::Ambiguous;
    return count == 0 ? OwnershipResolution::CreationRequired
                      : OwnershipResolution::MissingEstablishedTarget;
  }
  if (!graph->contains(candidate.target)) return OwnershipResolution::Ambiguous;
  if (graph->owner(candidate.target) != std::optional<Id>{owner})
    return OwnershipResolution::Conflict;
  return count == 1 ? OwnershipResolution::Established : OwnershipResolution::Ambiguous;
}
} // namespace folio::core
