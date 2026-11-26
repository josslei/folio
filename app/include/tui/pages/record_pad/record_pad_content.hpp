#pragma once
#include "tui/components/alert.hpp"
#include "tui/components/drawer.hpp"
#include "tui/layouts/column_layout.hpp"
#include "tui/theme/color_scheme.hpp"
#include "frontend/access/record_ref.hpp"
#include "tui/logic/navigation/virtual_subtree.hpp"
#include "tui/pages/record_pad/content/record_text.hpp"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace folio::tui {
/// RecordPad's common display and controls, composed with mode-specific bodies.
/// Owns virtual Record addresses; the Page supplies their factory and preservation identity.
class RecordPadContent : public ftxui::ComponentBase,
                         public std::enable_shared_from_this<RecordPadContent> {
public:
  /// Content is the stable Record parent; Text and Metadata are virtual children.
  struct Position {
    application::RecordRef record;
    enum class Part { Content, Text, Metadata } part = Part::Content;
    std::optional<RecordText::Cursor> cursor;
    bool operator==(const Position&) const = default;
  };
  struct Presentation {
    std::string kind = "RECORD";
    std::string context;
    std::string mode;
    bool available = false;
  };
  /// Bodies are mounted here. Actions request semantic changes from the Page;
  /// callbacks must remain safe if this component outlives that Page.
  /// Bodies must be nonnull; their borrowed state and scheme must outlive this UI.
  RecordPadContent(ftxui::Component body, ftxui::Component metadata,
                   std::function<void()> open_metadata, std::function<void()> close_metadata,
                   const ColorScheme& scheme, const navigation::UnitDeclaration& unit,
                   std::function<void(RecordText::Cursor)> locate = {});
  /// Capability interpreted here, reconstructed through the owning Page's declaration.
  const navigation::VirtualSubtree<Position>& navigation() const { return subtree_; }
  /// Validate a structural edge without loading data or changing local interaction state.
  bool accepts_child(const navigation::Anchor&, const navigation::Context&) const;
  /// Resume the Content parent into its remembered text child. Explicit children stay exact.
  std::optional<navigation::Location> resume(const navigation::Context&, RecordText::Cursor) const;
  /// Queue explicit cursor entry and reflect committed Drawer state; no Navigation calls.
  /// present() applies a queued cursor once matching content becomes available.
  void location(const navigation::Location&);
  /// Update display fields and consume a pending address when available; never initiates
  /// Navigation.
  void present(Presentation presentation);
  /// Reflect the Page's committed Location and focus the corresponding body.
  void metadata_open(bool open);
  bool metadata_open() const { return metadata_open_; }
  bool alert_open() const { return alert_ != nullptr; }
  void show_alert(std::string title, std::string message);
  void dismiss_alert();
  /// Consume only local alerts/Drawer interaction; other Escape handling belongs to the Page.
  bool contextual_back();
  ftxui::Component ActiveChild() override;
  void SetActiveChild(ftxui::ComponentBase* child) override;
  bool OnEvent(ftxui::Event event) override;
  ftxui::Element OnRender() override;
  /// Render informational Page-owned fields in the shared status region; no focus targets.
  std::vector<ColumnLayout::Column> status_columns(ftxui::Element feedback);

private:
  /// Validate semantic shape and nonnegative cell coordinates without Backend I/O.
  static bool valid_position(const Position&, const navigation::Context&);
  navigation::VirtualSubtree<Position> subtree_;
  std::function<void(RecordText::Cursor)> locate_;
  std::optional<RecordText::Cursor> pending_cursor_;
  const ColorScheme& scheme_;
  Presentation presentation_;
  ftxui::Component body_, controls_;
  ftxui::Component metadata_;
  std::shared_ptr<Drawer> drawer_;
  std::shared_ptr<Alert> alert_;
  std::weak_ptr<ftxui::ComponentBase> focus_before_alert_;
  bool metadata_open_ = false;
  bool body_focus_ = true;
};
} // namespace folio::tui
