#pragma once

#include <folio/content/semantic_parser.hpp>
#include <folio/core/result.hpp>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace folio::core {

struct OwnershipRecord {
  Id id;
  CompositionType type;
  bool root_owned;
  std::vector<content::OwnershipDeclaration> declarations;
};
enum class OwnershipIssue {
  DuplicateIdentity,
  MissingOwnership,
  ConflictingRoot,
  DuplicateDeclaration,
  MissingTarget,
  TypeMismatch,
  InvalidComposition,
  UnresolvedComposition,
  SelfOwnership,
  Cycle
};
struct OwnershipDiagnostic {
  OwnershipIssue issue;
  Id record;
  std::optional<Id> target;
  std::optional<content::SourceRange> source;
};
class OwnershipGraph {
public:
  [[nodiscard]] bool contains(const Id& id) const;
  [[nodiscard]] std::optional<Id> owner(const Id& id) const;
  [[nodiscard]] std::vector<Id> children(const Id& id) const;
  [[nodiscard]] std::vector<Id> ancestors(const Id& id) const;
  [[nodiscard]] std::vector<Id> descendants(const Id& id) const;

private:
  friend Result<OwnershipGraph, std::vector<OwnershipDiagnostic>>
  validate_ownership(const std::vector<OwnershipRecord>&);
  std::map<std::string, std::optional<Id>> owners_;
  std::map<std::string, std::vector<Id>> children_;
};
[[nodiscard]] Result<OwnershipGraph, std::vector<OwnershipDiagnostic>>
validate_ownership(const std::vector<OwnershipRecord>& records);

enum class OwnershipResolution {
  Established,
  CreationRequired,
  MissingEstablishedTarget,
  Conflict,
  Ambiguous
};
// The caller supplies protected authoritative facts. No I/O, execution or repair.
[[nodiscard]] OwnershipResolution
resolve_ownership(const Id& owner, const content::OwnershipDeclaration& candidate,
                  const std::vector<content::OwnershipDeclaration>& authoritative_current,
                  bool target_exists, const OwnershipGraph* valid_authoritative_graph);

} // namespace folio::core
