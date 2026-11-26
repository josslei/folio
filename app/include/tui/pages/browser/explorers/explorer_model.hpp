#pragma once
#include "tui/pages/browser/browse_position.hpp"
#include "tui/pages/browser/browser_query_controller.hpp"
#include "tui/components/list_view.hpp"
#include "tui/logic/navigation/virtual_subtree.hpp"
namespace folio::tui {
namespace navigation {
class Manager;
}
struct ExplorerState {
  ListView::State list;
  std::optional<core::Id> selected;
  navigation::Location last;
};
/// Nonvisual browsing behavior owned by one live Explorer. Borrows query state
/// and a session-stable unit declaration; owns no UI objects or session storage.
class ExplorerModel {
public:
  ExplorerModel(BrowserKind kind, BrowserQueryController& queries,
                const navigation::UnitDeclaration& unit);
  /// Live payload; preservation moves its contents without relocating this object.
  ExplorerState& state() { return state_; }
  bool owns_position(const navigation::Anchor& anchor) const;
  /// Borrow the active manager; unbind before its destruction. root is this unit's prefix.
  void bind(navigation::Manager* manager, navigation::Location root);
  std::vector<navigation::Target> children(const navigation::Context& context) const;
  std::optional<navigation::Location> resume(const navigation::Context& context) const;
  /// Apply a nonempty, committed Location after binding its Explorer root.
  void location(const navigation::Location& path);
  bool loading() const;
  /// Borrow the current query result, or null; do not retain across query changes.
  const application::RecordMetadataList* records() const;
  std::size_t count() const;
  std::size_t directory_count() const;
  const std::string& directory_name(std::size_t index) const;
  /// Reconcile ordinary selection/cursor state without initiating navigation.
  void reconcile();
  /// Run after query completion on the UI thread, outside transition callbacks.
  void reconcile_navigation();
  void choose(std::size_t index);
  bool activate(std::size_t index);

private:
  BrowsePosition item(std::size_t index) const;
  navigation::Location scope() const;
  navigation::Anchor anchor(BrowsePosition position) const;
  BrowserKind kind_;
  BrowserQueryController& queries_;
  ExplorerState state_;
  const navigation::UnitDeclaration& unit_;
  navigation::VirtualSubtree<BrowsePosition> subtree_;
  navigation::Manager* manager_ = nullptr;
  navigation::Location root_, path_;
};
} // namespace folio::tui
