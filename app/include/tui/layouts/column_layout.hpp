#pragma once
#include <ftxui/dom/node.hpp>
#include <vector>
namespace folio::tui {
/// Arrange supplied elements into width-constrained columns. This DOM primitive
/// owns geometry only; callers retain content, interaction and Navigation policy.
/// Node is used because this layout has no Component input or focus ownership.
class ColumnLayout final : public ftxui::Node {
public:
  enum class Alignment { Left, Center, Right };
  struct Column {
    ftxui::Element content;
    int width = 0; // Nonpositive shares spare space; positive is a preferred width.
    Alignment alignment = Alignment::Left;
  };
  /// Main-thread layout/rendering. Elements must be nonnull. Two-cell gaps are
  /// used when at least three cells per column fit, otherwise gaps disappear.
  /// Preferred widths compress proportionally when necessary; the last column
  /// receives rounding/spare cells. Overflow is clipped to each allocated column.
  explicit ColumnLayout(std::vector<Column> columns);
  void ComputeRequirement() override;
  void SetBox(ftxui::Box box) override;
  void Render(ftxui::Screen& screen) override;

private:
  struct Slot {
    int preferred;
    ftxui::Box box;
  };
  std::vector<Slot> slots_;
};
} // namespace folio::tui
