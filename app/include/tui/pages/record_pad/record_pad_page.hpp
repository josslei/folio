#pragma once
#include "tui/pages/page.hpp"
#include "frontend/access/record_ref.hpp"
#include "tui/components/text_view.hpp"
#include "tui/logic/navigation/navigable_component.hpp"
#include "tui/logic/navigation/navigation_manager.hpp"
#include "frontend/access/record_loader.hpp"
#include "tui/pages/record_pad/record_pad_content.hpp"
#include "tui/pages/record_pad/record_pad_view.hpp"
#include "tui/pages/record_pad/record_metadata.hpp"
#include "tui/logic/state/state_preservable.hpp"
#include "tui/shell/ui_services.hpp"
namespace folio::tui {
/// RecordPad's mode/lifecycle coordination and semantic content/metadata positions.
/// One logical unit and preservation owner for both modes. RecordPadContent
/// supplies common controls; RecordPadView and future Edit supply mode bodies.
/// The borrowed Frontend connection must outlive this Page and its requests.
/// First milestone is read-only; editing and explicit close lifecycle remain deferred.
class RecordPadPage : public navigation::NavigableComponent,
                      public Page,
                      public IStatePreservable,
                      public std::enable_shared_from_this<RecordPadPage> {
public:
  class ConstructionKey {
    friend class RecordPadPage;
    ConstructionKey() = default;
  };
  /// Compatibility name; the shared content owns virtual position interpretation.
  using Position = RecordPadContent::Position;
  using NavigationChildren = navigation::Children<>;
  static constexpr bool navigation_visitable = false;
  static std::shared_ptr<navigation::INavigable> construct(const navigation::ConstructionContext&);
  static navigation::Location destination(application::RecordRef record, bool metadata = false);
  /// Explicit zero-based content address, independent of ordinary local cursor movement.
  static navigation::Location destination(application::RecordRef record, RecordText::Cursor cursor);
  /// Factory-only construction; callbacks are connected after shared ownership exists.
  RecordPadPage(ConstructionKey, UiServices& services, const navigation::UnitDeclaration* unit);
  ~RecordPadPage() override;
  void preserve() noexcept override;
  void restore() noexcept override;
  void bind(navigation::Manager* manager) { manager_ = manager; }
  void navigation_changed(const navigation::Location& location);
  /// Main thread: update presentation and retry the latest Load if the Frontend is free.
  void process_completion();
  /// UI-owned invalidation; an optional ID limits it to the active Record.
  void invalidate(std::optional<core::Id> id = {});
  bool loading() const { return loading_; }
  bool stale() const { return state_.source.stale; }
  const auto& snapshot() const { return state_.source.snapshot; }
  const auto& load_error() const { return state_.source.error; }
  bool metadata_open() const { return content_->metadata_open(); }
  bool alert_open() const { return content_->alert_open(); }
  void open_metadata();
  bool contextual_back();
  std::vector<navigation::Target> children(const navigation::Context&) const override;
  std::shared_ptr<navigation::INavigable> resolve_child(const navigation::Anchor&,
                                                        const navigation::Context&) const override;
  bool represents(const navigation::Anchor&, const navigation::Context&) const override;
  bool visitable(const navigation::Context&) const override;
  std::optional<navigation::Location> resume(const navigation::Context&) const override;
  bool OnEvent(ftxui::Event event) override;
  ftxui::Element OnRender() override;
  std::vector<ColumnLayout::Column> status_columns() override;

private:
  ftxui::Element feedback();
  struct ReadingState {
    application::RecordRef record;
    RecordText::Cursor content;
    RecordMetadata::State metadata;
  };
  struct SourceState {
    std::optional<application::RecordRef> record;
    std::optional<application::RecordSnapshot> snapshot;
    std::optional<application::ApplicationError> error;
    std::vector<application::ApplicationWarning> warnings;
    bool stale = false;
  };
  struct PreservedState {
    std::vector<ReadingState> records;
    SourceState source;
  };
  ReadingState& reading();
  void refresh_view();
  void select(application::RecordRef record);
  void submit_pending();
  application::RecordLoadCallback completion(std::size_t generation);
  std::shared_ptr<StatePreservation> preservation_;
  application::BackendConnectionHandle& backend_;
  const ColorScheme& scheme_;
  PreservedState state_;
  std::optional<application::RecordRef> record_;
  RecordText::Cursor content_state_;
  RecordMetadata::State metadata_state_;
  std::shared_ptr<RecordPadView> view_;
  std::shared_ptr<RecordMetadata> metadata_view_;
  std::optional<core::Id> directory_id_;
  std::optional<std::string> directory_name_;
  bool directory_pending_ = false;
  std::shared_ptr<RecordPadContent> content_;
  navigation::Manager* manager_ = nullptr;
  bool pending_ = false, active_ = false, loading_ = false;
  bool dirty_ = false, updated_ = false, restored_ = false;
  bool preservation_ready_ = false;
  std::size_t generation_ = 0;
  std::string notice_;
  std::chrono::steady_clock::time_point notice_until_;
};
template <> const navigation::Description& navigation::description<RecordPadPage>();
} // namespace folio::tui
