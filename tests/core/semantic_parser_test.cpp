#include <folio/content/semantic_parser.hpp>
#include <gtest/gtest.h>

namespace {
using namespace folio;
const std::string link =
    "[Child](folio://document/?id=22222222-2222-4222-8222-222222222222&rel=owned)";

TEST(SemanticParserTest, RecognizesUnifiedDeclarationWithExactUtf8CrlfSourceRange) {
  const std::string source = "πreamble\r\n\r\n" + link + "\r\n";
  const auto parsed = content::parse(source);
  ASSERT_TRUE(parsed.diagnostics.empty());
  ASSERT_EQ(parsed.ownership.size(), 1);
  const auto range = parsed.ownership.front().source;
  EXPECT_EQ(source.substr(range.begin, range.end - range.begin), link);
  EXPECT_EQ(parsed.ownership.front().type, core::CompositionType::Document);
}
TEST(SemanticParserTest, CodeAndHtmlArePassive) {
  for (const auto& source :
       {"`" + link + "`", "```\n" + link + "\n```", "    " + link, "<!-- " + link + " -->"}) {
    const auto parsed = content::parse(source);
    EXPECT_TRUE(parsed.ownership.empty());
    EXPECT_TRUE(parsed.diagnostics.empty());
  }
}
TEST(SemanticParserTest, RejectsExecutionMarkersAndDuplicateParameters) {
  for (const auto& suffix :
       {"&action=create", "&id=22222222-2222-4222-8222-222222222222", "#fragment"}) {
    auto source = link;
    source.insert(source.size() - 1, suffix);
    const auto parsed = content::parse(source);
    EXPECT_TRUE(parsed.ownership.empty());
    ASSERT_EQ(parsed.diagnostics.size(), 1);
    EXPECT_EQ(parsed.diagnostics[0].code, content::DiagnosticCode::InvalidOwnershipUri);
  }
}
TEST(SemanticParserTest, SourceRangesHandleTabsEscapesAndRepeatedLabels) {
  for (const auto& prefix : {std::string{"a\t"}, std::string{"é "}, std::string{"\\* "}}) {
    const auto source = prefix + link + " " + link;
    const auto parsed = content::parse(source);
    ASSERT_TRUE(parsed.diagnostics.empty());
    ASSERT_EQ(parsed.ownership.size(), 2);
    for (const auto& value : parsed.ownership)
      EXPECT_EQ(source.substr(value.source.begin, value.source.end - value.source.begin), link);
  }
}
TEST(SemanticParserTest, RejectsReferenceFormAndImages) {
  const auto uri = link.substr(8, link.size() - 9);
  for (const auto& source : {"!" + link, "[Child][ref]\n\n[ref]: " + uri}) {
    const auto parsed = content::parse(source);
    EXPECT_TRUE(parsed.ownership.empty());
    ASSERT_EQ(parsed.diagnostics.size(), 1);
    EXPECT_EQ(parsed.diagnostics[0].code, content::DiagnosticCode::UnsupportedOwnershipForm);
  }
}
TEST(SemanticParserTest, BoundsOutputAndInput) {
  auto parsed = content::parse(link + " " + link, {1, 1, 1024});
  EXPECT_EQ(parsed.ownership.size(), 1);
  ASSERT_EQ(parsed.diagnostics.size(), 1);
  EXPECT_EQ(parsed.diagnostics[0].code, content::DiagnosticCode::ResourceLimit);
  parsed = content::parse(link, {1, 1, 4});
  EXPECT_TRUE(parsed.ownership.empty());
  ASSERT_EQ(parsed.diagnostics.size(), 1);
}
TEST(CompositionTest, PreservesUnresolvedHabitRulesAndRootPermissions) {
  using T = core::CompositionType;
  using P = core::CompositionPermission;
  EXPECT_EQ(core::composition_permission(core::RootOwner{}, T::Habit), P::Allowed);
  EXPECT_EQ(core::composition_permission(T::Habit, T::Todo), P::Unresolved);
  EXPECT_EQ(core::composition_permission(T::Todo, T::Document), P::Forbidden);
  EXPECT_EQ(core::composition_permission(T::Document, T::Document), P::Allowed);
}
} // namespace
