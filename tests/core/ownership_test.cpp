#include <folio/core/ownership.hpp>
#include <folio/application/revision.hpp>
#include <gtest/gtest.h>
#include <algorithm>

namespace {
using namespace folio;
using Type = core::CompositionType;
core::OwnershipRecord record(Type type, bool root) {
  return {core::Id::generate(), type, root, {}};
}
content::OwnershipDeclaration declaration(const core::OwnershipRecord& child) {
  return {child.id, child.type, {0, 10}};
}
TEST(OwnershipTest, BuildsBidirectionalTreeAndResolvesUnifiedDeclarations) {
  auto owner = record(Type::Document, true);
  auto child = record(Type::Document, false);
  auto grandchild = record(Type::Todo, false);
  owner.declarations.push_back(declaration(child));
  child.declarations.push_back(declaration(grandchild));
  const auto result = core::validate_ownership({owner, child, grandchild});
  ASSERT_TRUE(std::holds_alternative<core::OwnershipGraph>(result));
  const auto& graph = std::get<core::OwnershipGraph>(result);
  EXPECT_EQ(graph.owner(child.id), owner.id);
  EXPECT_EQ(graph.children(owner.id), (std::vector<core::Id>{child.id}));
  EXPECT_EQ(graph.ancestors(grandchild.id), (std::vector<core::Id>{child.id, owner.id}));
  EXPECT_EQ(graph.descendants(owner.id), (std::vector<core::Id>{child.id, grandchild.id}));
  EXPECT_EQ(core::resolve_ownership(owner.id, declaration(child), owner.declarations, true, &graph),
            core::OwnershipResolution::Established);
  EXPECT_EQ(
      core::resolve_ownership(owner.id, declaration(child), owner.declarations, false, &graph),
      core::OwnershipResolution::MissingEstablishedTarget);
  auto intended = record(Type::Todo, false);
  EXPECT_EQ(
      core::resolve_ownership(owner.id, declaration(intended), owner.declarations, false, &graph),
      core::OwnershipResolution::CreationRequired);
  EXPECT_EQ(
      core::resolve_ownership(owner.id, declaration(intended), owner.declarations, true, &graph),
      core::OwnershipResolution::Ambiguous);
  EXPECT_EQ(core::resolve_ownership(owner.id, declaration(intended), {}, false, nullptr),
            core::OwnershipResolution::Ambiguous);
}
TEST(OwnershipTest, RejectsDuplicateClaimsIncludingSameOwnerAndRootConflict) {
  auto owner = record(Type::Document, true);
  auto child = record(Type::Todo, true);
  owner.declarations = {declaration(child), declaration(child)};
  auto result = core::validate_ownership({owner, child});
  ASSERT_TRUE(std::holds_alternative<std::vector<core::OwnershipDiagnostic>>(result));
  const auto& errors = std::get<std::vector<core::OwnershipDiagnostic>>(result);
  EXPECT_TRUE(std::any_of(errors.begin(), errors.end(), [](const auto& error) {
    return error.issue == core::OwnershipIssue::DuplicateDeclaration;
  }));
  EXPECT_TRUE(std::any_of(errors.begin(), errors.end(), [](const auto& error) {
    return error.issue == core::OwnershipIssue::ConflictingRoot;
  }));
}
TEST(OwnershipTest, RejectsCyclesMissingClaimsAndComposition) {
  auto first = record(Type::Document, false), second = record(Type::Document, false);
  first.declarations = {declaration(second)};
  second.declarations = {declaration(first)};
  auto result = core::validate_ownership({first, second});
  ASSERT_TRUE(std::holds_alternative<std::vector<core::OwnershipDiagnostic>>(result));
  auto errors = std::get<std::vector<core::OwnershipDiagnostic>>(result);
  EXPECT_TRUE(std::any_of(errors.begin(), errors.end(), [](const auto& error) {
    return error.issue == core::OwnershipIssue::Cycle;
  }));
  auto orphan = record(Type::Todo, false);
  EXPECT_TRUE(std::holds_alternative<std::vector<core::OwnershipDiagnostic>>(
      core::validate_ownership({orphan})));
  auto todo = record(Type::Todo, true);
  todo.declarations = {declaration(first)};
  EXPECT_TRUE(std::holds_alternative<std::vector<core::OwnershipDiagnostic>>(
      core::validate_ownership({todo, first})));
}
TEST(RevisionTest, ExactBytesTypeAndFramingDefineStateNotChronology) {
  EXPECT_EQ(application::entry_revision("document", "hello"),
            application::entry_revision("document", "hello"));
  EXPECT_NE(application::entry_revision("document", "hello"),
            application::entry_revision("document", "hello\n"));
  EXPECT_NE(application::entry_revision("log", "hello"),
            application::entry_revision("document", "hello"));
  EXPECT_NE(application::entry_revision("ab", "c"), application::entry_revision("a", "bc"));
}
} // namespace

TEST(OwnershipTest, StructuralDiagnosticRetentionIsBounded) {
  std::vector<folio::core::OwnershipRecord> records;
  for (unsigned index = 0; index != 200; ++index)
    records.push_back({folio::core::Id::generate(), folio::core::CompositionType::Todo, false, {}});
  auto result = folio::core::validate_ownership(records);
  ASSERT_TRUE(std::holds_alternative<std::vector<folio::core::OwnershipDiagnostic>>(result));
  EXPECT_EQ(std::get<std::vector<folio::core::OwnershipDiagnostic>>(result).size(), 128u);
}
