#include "tui/layouts/column_layout.hpp"
#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/screen.hpp>
#include <gtest/gtest.h>
#include <string>
#include <utility>
using namespace folio::tui;
using namespace ftxui;
namespace {
std::string row(const Screen& screen, int y = 0) {
  std::string result;
  for (int x = 0; x < screen.dimx(); ++x) {
    const auto& character = screen.PixelAt(x, y).character;
    result += character.empty() ? " " : character;
  }
  return result;
}
} // namespace

TEST(TuiColumnLayoutTest, ArrangesArbitraryElementsWithFlexibleWidthAndAlignment) {
  auto layout = std::make_shared<ColumnLayout>(
      std::vector<ColumnLayout::Column>{{vbox({hbox({text("A"), text("B")}), text("second")}), 0},
                                      {text("M"), 4, ColumnLayout::Alignment::Center},
                                      {text("R"), 4, ColumnLayout::Alignment::Right}});
  Screen screen(20, 2);
  Render(screen, layout);
  EXPECT_EQ(screen.PixelAt(0, 0).character, "A");
  EXPECT_EQ(screen.PixelAt(1, 0).character, "B");
  EXPECT_EQ(screen.PixelAt(11, 0).character, "M");
  EXPECT_EQ(screen.PixelAt(19, 0).character, "R");
  EXPECT_EQ(row(screen, 1).substr(0, 6), "second");
}

TEST(TuiColumnLayoutTest, ReallocatesOnResizeAndCompressesColumnsWithoutOverflow) {
  auto layout = std::make_shared<ColumnLayout>(
      std::vector<ColumnLayout::Column>{{text("AAAAAAAA"), 8}, {text("BBBBBBBB"), 8}});
  for (const auto& [width, expected] :
       {std::pair{6, "AA  BB"}, std::pair{5, "AABBB"}, std::pair{1, "B"}}) {
    Screen screen(width, 1);
    Render(screen, layout);
    EXPECT_EQ(row(screen), expected);
  }
}

TEST(TuiColumnLayoutTest, ClipsOversizedElementsAndRestoresTheParentStencil) {
  auto layout = std::make_shared<ColumnLayout>(std::vector<ColumnLayout::Column>{
      {text("ABCDEFGHIJK") | size(WIDTH, EQUAL, 12), 3}, {text("!"), 1}});
  layout->ComputeRequirement();
  layout->SetBox({0, 6, 0, 0});
  Screen screen(8, 1);
  for (int x = 0; x < screen.dimx(); ++x)
    screen.PixelAt(x, 0).character = ".";
  const auto stencil = screen.stencil;
  layout->Render(screen);
  EXPECT_EQ(row(screen).substr(0, 3), "ABC");
  EXPECT_EQ(screen.PixelAt(3, 0).character, ".");
  EXPECT_EQ(screen.PixelAt(5, 0).character, "!");
  EXPECT_EQ(screen.PixelAt(7, 0).character, ".");
  EXPECT_EQ(screen.stencil.x_min, stencil.x_min);
  EXPECT_EQ(screen.stencil.x_max, stencil.x_max);
  EXPECT_EQ(screen.stencil.y_min, stencil.y_min);
  EXPECT_EQ(screen.stencil.y_max, stencil.y_max);
}
