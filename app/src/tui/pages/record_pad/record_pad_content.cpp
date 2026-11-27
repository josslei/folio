#include "tui/pages/record_pad/record_pad_content.hpp"
#include "tui/components/text_view.hpp"
#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>

namespace folio::tui {
RecordPadContent::RecordPadContent(ftxui::Component body, ftxui::Component metadata,
                                   std::function<void()> open_metadata,
                                   std::function<void()> close_metadata, const ColorScheme& scheme,
                                   const navigation::UnitDeclaration& unit,
                                   std::function<void(RecordText::Cursor)> locate)
    : subtree_(
          unit,
          [](const auto& subtree, const navigation::Context& context) {
            const auto& position = subtree.position(context);
            if (context.depth != 2 || position.part != Position::Part::Content)
              return std::vector<navigation::Target>{};
            return std::vector<navigation::Target>{subtree.child(
                Position{position.record, Position::Part::Metadata, {}}, context,
                navigation::EntryBehavior::Exact,
                {navigation::HistoryEdit::Replace, navigation::ForwardPolicy::Preserve})};
          },
          {}, valid_position),
      locate_(std::move(locate)), scheme_(scheme), body_(std::move(body)),
      metadata_(std::move(metadata)) {
  auto info = ftxui::ButtonOption::Simple();
  info.transform = [](const ftxui::EntryState& state) {
    auto label = ftxui::text("[" + state.label + "]");
    if (state.focused) label |= ftxui::inverted;
    return label;
  };
  controls_ = ftxui::Container::Horizontal(
      {ftxui::Button("Info", std::move(open_metadata), std::move(info))});
  drawer_ = std::make_shared<Drawer>(metadata_, std::move(close_metadata),
                                     Drawer::Options{"METADATA", "→", 42, 64}, scheme_);
  Add(controls_);
  Add(body_);
  Add(drawer_);
}
bool RecordPadContent::valid_position(const Position& position,
                                      const navigation::Context& context) {
  if (position.part == Position::Part::Content) return context.depth == 2 && !position.cursor;
  if (context.depth != 3) return false;
  const auto* parent = context.path[1].get_if<Position>();
  if (!parent || parent->part != Position::Part::Content || parent->cursor ||
      parent->record != position.record)
    return false;
  if (position.part == Position::Part::Metadata) return !position.cursor;
  if (position.part != Position::Part::Text || !position.cursor) return false;
  const auto& cursor = *position.cursor;
  return (cursor.area == RecordText::Area::Title || cursor.area == RecordText::Area::Body) &&
         cursor.position.x >= 0 && cursor.position.y >= 0;
}
std::optional<navigation::Location> RecordPadContent::resume(const navigation::Context& context,
                                                             RecordText::Cursor cursor) const {
  if (context.depth != 2 || !subtree_.visitable(context)) return {};
  const auto& position = subtree_.position(context);
  auto destination = navigation::Location(context.path.begin(), context.path.begin() + 2);
  destination.push_back(subtree_.anchor({position.record, Position::Part::Text, cursor}));
  return destination;
}

bool RecordPadContent::accepts_child(const navigation::Anchor& anchor,
                                     const navigation::Context& context) const {
  if (!anchor.get_if<Position>() || context.depth < 1 || context.depth > 2 ||
      context.depth >= context.path.size() || anchor != context.path[context.depth])
    return false;
  return subtree_.visitable({context.path, context.depth + 1});
}
void RecordPadContent::location(const navigation::Location& path) {
  if (path.size() < 2 || path.size() > 3 || !subtree_.visitable({path, 2}) ||
      (path.size() == 3 && !subtree_.visitable({path, 3})))
    throw std::logic_error("Invalid Record content destination");
  const auto* leaf = path.back().get_if<Position>();
  pending_cursor_ = leaf->part == Position::Part::Text ? leaf->cursor : std::nullopt;
  metadata_open(leaf->part == Position::Part::Metadata);
}

void RecordPadContent::present(Presentation presentation) {
  presentation_ = std::move(presentation);
  if (presentation_.available && pending_cursor_ && locate_) {
    locate_(*pending_cursor_);
    pending_cursor_.reset();
  }
}
void RecordPadContent::metadata_open(bool open) {
  metadata_open_ = open;
  if (open)
    drawer_->focus_content();
  else
    body_->TakeFocus();
}
void RecordPadContent::dismiss_alert() {
  if (!alert_) return;
  alert_->Detach();
  alert_.reset();
  if (auto previous = focus_before_alert_.lock()) previous->TakeFocus();
  focus_before_alert_.reset();
}
void RecordPadContent::show_alert(std::string title, std::string message) {
  dismiss_alert();
  focus_before_alert_ = ActiveChild();
  auto dismiss = [weak = weak_from_this()] {
    if (auto content = weak.lock()) content->dismiss_alert();
  };
  alert_ = std::make_shared<Alert>(std::move(title), std::move(message),
                                   std::vector<Alert::Action>{{"Dismiss", dismiss, true}}, dismiss,
                                   scheme_);
  Add(alert_);
  alert_->TakeFocus();
}
bool RecordPadContent::contextual_back() {
  if (alert_) {
    auto alert = alert_;
    alert->OnEvent(ftxui::Event::Escape);
    return true;
  }
  return metadata_open_ && drawer_->OnEvent(ftxui::Event::Escape);
}
ftxui::Component RecordPadContent::ActiveChild() {
  if (alert_) return alert_;
  if (metadata_open_) return drawer_;
  return body_focus_ ? body_ : controls_;
}
void RecordPadContent::SetActiveChild(ftxui::ComponentBase* child) {
  if (child == body_.get())
    body_focus_ = true;
  else if (child == controls_.get())
    body_focus_ = false;
}
bool RecordPadContent::OnEvent(ftxui::Event event) {
  if (alert_) {
    auto alert = alert_;
    return alert->OnEvent(event);
  }
  if (event == ftxui::Event::Escape && contextual_back()) return true;
  if (metadata_open_) return drawer_->OnEvent(event);
  if (event == ftxui::Event::Tab || event == ftxui::Event::TabReverse) {
    if (body_->Focused())
      controls_->TakeFocus();
    else
      body_->TakeFocus();
    return true;
  }
  if (event.is_mouse()) {
    if (controls_->OnEvent(event)) return true;
    return presentation_.available && body_->OnEvent(event);
  }
  if (!presentation_.available && body_focus_) return false;
  return body_->Focused() ? body_->OnEvent(event) : controls_->OnEvent(event);
}
std::vector<ColumnLayout::Column> RecordPadContent::status_columns(ftxui::Element feedback) {
  using namespace ftxui;
  return {{text(presentation_.kind) | bold,
           static_cast<int>(std::max(std::size_t{5}, presentation_.kind.size() + 1))},
          {text(presentation_.context) | color(scheme_.text_muted()), 18},
          {std::move(feedback), 0}};
}
ftxui::Element RecordPadContent::OnRender() {
  using namespace ftxui;
  auto header = unselectable(
      hbox({text(" " + presentation_.kind) | bold | flex,
            text(presentation_.mode + " ") | color(scheme_.text_muted()), controls_->Render()}));
  auto body = body_->Render() | flex;
  auto document = vbox({header, unselectable(separator()), body | flex}) | flex;
  if (metadata_open_) document = drawer_->overlay(document);
  if (alert_) document = dbox({unselectable(document), alert_->Render() | clear_under | center});
  return document | flex;
}
} // namespace folio::tui
