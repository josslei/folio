#include "tui/components/alert.hpp"
#include "tui/components/drawer.hpp"
#include "tui/components/text_view.hpp"
#include "tui/pages/record_pad/record_pad_view.hpp"
#include "tui/pages/record_pad/record_pad_page.hpp"
#include "tui/pages/record_pad/record_pad_content.hpp"
#include "tui/shell/tui_shell.hpp"
#include <sstream>
#include <ftxui/component/event.hpp>
#include <ftxui/component/component.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/dom/node.hpp>
#include <ftxui/dom/selection.hpp>
#include <ftxui/screen/screen.hpp>
#include <gtest/gtest.h>
using namespace folio::tui;
namespace {
const navigation::UnitDeclaration record_unit{};
} // namespace
TEST(TuiRecordPadContentTest, ModeBodiesShareControlsWithoutOwningNavigation) {
  using namespace ftxui;
  int activated = 0, opened = 0, closed = 0, metadata_activated = 0;
  auto body = Button("Mode-specific body", [&] { ++activated; });
  auto metadata = Button("Metadata body", [&] { ++metadata_activated; });
  auto content = std::make_shared<RecordPadContent>(
      body, metadata, [&] { ++opened; }, [&] { ++closed; }, default_color_scheme(), record_unit);
  content->present({"Record title", "Subtitle", "Test mode", true});
  body->TakeFocus();
  EXPECT_TRUE(content->OnEvent(Event::Return));
  EXPECT_EQ(activated, 1);
  content->OnEvent(Event::Tab);
  EXPECT_TRUE(content->OnEvent(Event::Return));
  EXPECT_EQ(opened, 1);
  EXPECT_FALSE(content->metadata_open()); // Only the Page reflects committed Navigation.
  content->metadata_open(true);
  EXPECT_TRUE(content->OnEvent(Event::Return));
  EXPECT_EQ(metadata_activated, 1);
  EXPECT_TRUE(content->contextual_back());
  EXPECT_EQ(closed, 1);
  EXPECT_TRUE(content->metadata_open());
  content->metadata_open(false);
  EXPECT_FALSE(content->contextual_back());
  auto focused = content->ActiveChild();
  content->show_alert("Load failed", "A synthetic failure.");
  EXPECT_TRUE(content->alert_open());
  EXPECT_TRUE(content->contextual_back());
  EXPECT_FALSE(content->alert_open());
  EXPECT_EQ(content->ActiveChild(), focused);
  EXPECT_TRUE(focused->Focused());
  Screen screen(80, 12);
  Render(screen, content->Render());
  EXPECT_NE(screen.ToString().find("Test mode"), std::string::npos);
  EXPECT_NE(screen.ToString().find("Mode-specific body"), std::string::npos);
}

TEST(TuiRecordPadViewTest, PlaceholderProtectsReadingPositionAndLoadedContentRemainsReadOnly) {
  using namespace folio;
  RecordText::Cursor state{RecordText::Area::Body, {0, 2}};
  RecordPadView view(state);
  view.show(std::nullopt, true);
  EXPECT_FALSE(view.OnEvent(ftxui::Event::Home));
  EXPECT_EQ(state.position.y, 2);
  core::TimestampContext time{core::Timestamp{std::chrono::seconds{1800000000}}, "UTC", {}};
  core::Document document{"Source document", "# Heading\n  * source\nlast line", time};
  view.show(application::RecordSnapshot{document.snapshot()}, false);
  EXPECT_EQ(view.presentation().title, "Source document");
  EXPECT_TRUE(view.presentation().log_date.empty());

  EXPECT_EQ(state.position.y, 2);
  EXPECT_FALSE(view.OnEvent(ftxui::Event::Character('x')));
  EXPECT_FALSE(view.OnEvent(ftxui::Event::Return));
  auto screen = ftxui::Screen(40, 12);
  ftxui::Render(screen, view.Render());
  EXPECT_NE(screen.ToString().find("last line"), std::string::npos);
  view.show(std::nullopt, false);
  EXPECT_FALSE(view.OnEvent(ftxui::Event::Home));
  EXPECT_EQ(state.position.y, 2);
}

TEST(TuiRecordPadViewTest, TypeSpecificLayoutsAndBodyReuseOnReload) {
  using namespace folio;
  using namespace ftxui;
  core::TimestampContext time{core::Timestamp{std::chrono::seconds{1800000000}}, "UTC", {}};
  core::DateContext date{std::chrono::year{2026} / 11 / 23, "UTC", {}};
  core::Log log{"Log title", "# Log source\n  Log body", time, date};
  core::Document document{"Document title", "# Document source\n  Document body", time};
  core::Todo todo{"Todo title", "Task notes", time};
  todo.add_checkbox("First task", time);
  todo.set_checkbox_completed(0, true, time);
  todo.set_priority(core::TodoPriority::High, time);
  RecordText::Cursor state;
  RecordPadView view(state);
  auto render = [](ftxui::ComponentBase& component) {
    Screen screen(80, 24);
    Render(screen, component.Render());
    return screen.ToString();
  };
  auto check = [&](application::RecordSnapshot snapshot, const std::string& expected) {
    state = {};
    view.show(snapshot, false);
    auto body = view.ActiveChild();
    ASSERT_NE(body, nullptr);
    const auto rendered = render(view);
    SCOPED_TRACE(rendered);
    EXPECT_NE(rendered.find(expected), std::string::npos);
    view.show(snapshot, false);
    EXPECT_EQ(view.ActiveChild(), body); // Reloading does not replace the live body.
    EXPECT_FALSE(view.OnEvent(Event::Return));
    EXPECT_FALSE(view.OnEvent(Event::Character('x')));
    view.show(std::nullopt, true);
    EXPECT_FALSE(view.OnEvent(Event::ArrowDown));
    view.show(snapshot, false);
    EXPECT_EQ(view.ActiveChild(), body);
  };
  check(log.snapshot(), "Log body");
  EXPECT_FALSE(view.presentation().log_date.empty());
  EXPECT_NE(render(view).find("2026 / 11 / 23"), std::string::npos);
  EXPECT_NE(render(view).find("MONDAY"), std::string::npos);
  EXPECT_NE(render(view).find("Log title"), std::string::npos);
  check(document.snapshot(), "Document body");
  EXPECT_NE(render(view).find("Document title"), std::string::npos);
  EXPECT_EQ(render(view).find("MONDAY"), std::string::npos);
  EXPECT_TRUE(view.presentation().log_date.empty());
  check(todo.snapshot(), "Task notes");
  const auto todo_render = render(view);
  EXPECT_NE(todo_render.find("[ ] Todo title"), std::string::npos);
  EXPECT_NE(todo_render.find("Priority: High"), std::string::npos);
  EXPECT_NE(todo_render.find("1 / 1 completed"), std::string::npos);
  EXPECT_NE(todo_render.find("[x] First task"), std::string::npos);
  EXPECT_NE(todo_render.find("NOTES"), std::string::npos);
  check(log.snapshot(), "Log body");
}

TEST(TuiRecordPadViewTest, TitleAndBodyShareOneLocalCursorSurface) {
  using namespace folio;
  using namespace ftxui;
  core::TimestampContext time{core::Timestamp{std::chrono::seconds{1800000000}}, "UTC", {}};
  core::Log log{
      "Log title", "Body line\nLast line", time, {std::chrono::year{2026} / 11 / 23, "UTC", {}}};
  core::Document document{"Document title", "Body line\nLast line", time};
  core::Todo todo{"Todo title", "Notes", time};
  todo.add_checkbox("First task", time);
  RecordText::Cursor state;
  RecordPadView view(state);
  for (auto snapshot : {application::RecordSnapshot{log.snapshot()},
                        application::RecordSnapshot{document.snapshot()},
                        application::RecordSnapshot{todo.snapshot()}}) {
    state = {};
    view.show(snapshot, false);
    Screen screen(80, 24);
    Render(screen, view.Render());
    EXPECT_EQ(state.area, RecordText::Area::Title);
    EXPECT_EQ(screen.cursor().x, view.presentation().kind == "TODO" ? 4 : 0);
    EXPECT_EQ(screen.PixelAt(screen.cursor().x, screen.cursor().y).character,
              view.presentation().title.substr(0, 1));
    ASSERT_TRUE(view.OnEvent(Event::ArrowRight));
    EXPECT_EQ(state.position.x, 1);
    ASSERT_TRUE(view.OnEvent(Event::ArrowDown));
    EXPECT_EQ(state.area, RecordText::Area::Body);
    EXPECT_EQ(state.position, (TextViewState{1, 0}));
    ASSERT_TRUE(view.OnEvent(Event::ArrowUp));
    EXPECT_EQ(state.area, RecordText::Area::Title);
    EXPECT_EQ(state.position, (TextViewState{1, 0}));
    ASSERT_TRUE(view.OnEvent(Event::End));
    EXPECT_EQ(state.area, RecordText::Area::Body);
    ASSERT_TRUE(view.OnEvent(Event::Home));
    EXPECT_EQ(state, RecordText::Cursor{});
    const auto title_cursor = screen.cursor();
    Mouse click;
    click.button = Mouse::Left;
    click.motion = Mouse::Pressed;
    click.x = title_cursor.x + 2;
    click.y = title_cursor.y;
    EXPECT_FALSE(view.OnEvent(Event::Mouse("", click))); // Selection still receives the press.
    EXPECT_EQ(state.area, RecordText::Area::Title);
    EXPECT_EQ(state.position.x, 2);
    EXPECT_FALSE(view.OnEvent(Event::Character('x')));
  }
}

TEST(TuiRecordPadContentTest, ExplicitAddressWaitsForLoadedContentAndAppliesOnlyOnce) {
  using namespace folio;
  using namespace ftxui;
  core::TimestampContext time{core::Timestamp{std::chrono::seconds{1800000000}}, "UTC", {}};
  core::Document document{"Document title", "First line\nSecond line\nThird line", time};
  RecordText::Cursor state;
  TextViewState metadata;
  auto view = std::make_shared<RecordPadView>(state);
  int applied = 0, opened = 0;
  auto content = std::make_shared<RecordPadContent>(
      view, std::make_shared<TextView>(metadata), [&] { ++opened; }, [] {}, default_color_scheme(),
      navigation::description<RecordPadPage>().unit,
      [&](auto cursor) {
        ++applied;
        view->locate(cursor);
      });
  const RecordText::Cursor address{RecordText::Area::Body, {2, 1}};
  const auto destination =
      RecordPadPage::destination({core::RecordType::Document, document.id()}, address);
  content->location(destination);
  content->present({"DOCUMENT", "Root", "VIEW", false});
  EXPECT_EQ(applied, 0);
  view->show(application::RecordSnapshot{document.snapshot()}, false);
  content->present({"DOCUMENT", "Root", "VIEW", true});
  EXPECT_EQ(applied, 1);
  EXPECT_EQ(state, address);
  ASSERT_TRUE(content->OnEvent(Event::ArrowDown));
  EXPECT_EQ(state.position.y, 2);
  content->present({"DOCUMENT", "Root", "VIEW", true});
  EXPECT_EQ(applied, 1);
  EXPECT_EQ(state.position.y, 2);
  ASSERT_TRUE(content->OnEvent(Event::Tab)); // One stop, regardless of title/body position.
  ASSERT_TRUE(content->OnEvent(Event::Return));
  EXPECT_EQ(opened, 1);
  // No per-line objects or enumerated line anchors are needed; only Drawer is a structural action.
  const auto actions = content->navigation().children({destination, 2});
  ASSERT_EQ(actions.size(), 1u);
  EXPECT_EQ(actions.front().history_policy().forward, navigation::ForwardPolicy::Preserve);
  EXPECT_EQ(actions.front().source(), destination);
  EXPECT_EQ(actions.front().destination(),
            RecordPadPage::destination({core::RecordType::Document, document.id()}, true));
  auto invalid = destination;
  invalid[2] = content->navigation().anchor({{core::RecordType::Document, document.id()},
                                             RecordPadContent::Position::Part::Text,
                                             RecordText::Cursor{RecordText::Area::Body, {-1, 0}}});
  EXPECT_FALSE(content->navigation().visitable({invalid, 3}));
}

TEST(TuiRecordPadContentTest, TypeLayoutsKeepChromeVisibleAndControlsOutOfSelection) {
  using namespace folio;
  using namespace ftxui;
  core::TimestampContext time{core::Timestamp{std::chrono::seconds{1800000000}}, "UTC", {}};
  core::Log log{"A Quiet Evening",
                "# Raw source\n  * Original indentation",
                time,
                {std::chrono::year{2026} / 11 / 23, "UTC", {}}};
  core::Document document{"Document title", "# Document source", time};
  core::Todo todo{"Finish Folio", "Task notes", time};
  todo.add_checkbox("Design Viewer", time);
  RecordText::Cursor state;
  auto view = std::make_shared<RecordPadView>(state);
  TextViewState metadata_state;
  auto content = std::make_shared<RecordPadContent>(
      view, std::make_shared<TextView>(metadata_state), [] {}, [] {}, default_color_scheme(),
      record_unit);
  BottomBar status([&] { return content->status_columns(text("")); });
  for (auto snapshot : {application::RecordSnapshot{log.snapshot()},
                        application::RecordSnapshot{document.snapshot()},
                        application::RecordSnapshot{todo.snapshot()}}) {
    view->show(snapshot, false);
    const auto& fields = view->presentation();
    content->present({fields.kind, fields.context, "VIEW", true});
    for (int width : {80, 100, 120}) {
      Screen screen(width, 24);
      Selection selection(0, 0, width - 1, 23);
      std::string selected;
      auto layout =
          vbox({text(""), content->Render() | flex, unselectable(status.Render()), text("")});
      auto root =
          observe_selection(layout, [&](std::string value) { selected = std::move(value); });
      Render(screen, root.get(), selection);
      SCOPED_TRACE(screen.ToString());
      EXPECT_NE(screen.ToString().find(fields.title), std::string::npos);
      // The Page header and shared status survive a scrolling body.
      EXPECT_NE(screen.ToString().find("VIEW"), std::string::npos);
      EXPECT_NE(screen.ToString().find("Info"), std::string::npos);
      std::string status_line;
      for (int x = 0; x < width; ++x)
        status_line += screen.PixelAt(x, 22).character;
      EXPECT_EQ(status_line.find("[Info]"), std::string::npos);
      std::string header_line;
      for (int x = 0; x < width; ++x)
        header_line += screen.PixelAt(x, 1).character;
      EXPECT_NE(header_line.find("VIEW"), std::string::npos);
      EXPECT_NE(header_line.find("[Info]"), std::string::npos);
      EXPECT_NE(status_line.find(fields.kind), std::string::npos);
      EXPECT_NE(status_line.find("C-q Quit"), std::string::npos);
      std::string first_content;
      for (int x = 0; x < width; ++x)
        first_content += screen.PixelAt(x, 3).character;
      EXPECT_NE(first_content.find(fields.kind == "LOG" ? "2026 / 11 / 23" : fields.title),
                std::string::npos);
      EXPECT_NE(screen.ToString().find(fields.context), std::string::npos);
      EXPECT_EQ(selected.find("VIEW"), std::string::npos);
      EXPECT_EQ(selected.find("Info"), std::string::npos);
      EXPECT_NE(selected.find(fields.title), std::string::npos);
    }
  }
}

TEST(TuiRecordPadContentTest, HeaderInfoKeepsPageInputAndModalOwnership) {
  using namespace ftxui;
  TextViewState state;
  auto body = std::make_shared<TextView>(state);
  body->content("Source text");
  int opened = 0;
  auto content = std::make_shared<RecordPadContent>(
      body, std::make_shared<TextView>(state), [&] { ++opened; }, [] {}, default_color_scheme(),
      record_unit);
  content->present({"DOCUMENT", "Root", "VIEW", true});
  BottomBar status([&] { return content->status_columns(text("")); });
  auto draw = [&] {
    Screen screen(80, 24);
    Render(screen, vbox({content->Render() | flex, unselectable(status.Render())}));
    return screen.ToString();
  };
  const auto rendered = draw();
  ASSERT_NE(rendered.find("[Info]"), std::string::npos);
  EXPECT_EQ(rendered.find("[Info]"), rendered.rfind("[Info]"));
  Screen page_only(80, 24);
  Render(page_only, content->Render());
  EXPECT_NE(page_only.ToString().find("[Info]"), std::string::npos);
  Screen status_only(80, 1);
  Render(status_only, status.Render());
  EXPECT_EQ(status_only.ToString().find("[Info]"), std::string::npos);
  draw();
  body->TakeFocus();
  ASSERT_TRUE(content->OnEvent(Event::Tab));
  ASSERT_TRUE(content->OnEvent(Event::Return));
  EXPECT_EQ(opened, 1);
  content->show_alert("Notice", "Synthetic failure");
  draw();
  content->OnEvent(Event::Return); // Dismiss the alert, never activate Info underneath.
  EXPECT_EQ(opened, 1);
  content->metadata_open(true);
  draw();
  content->OnEvent(Event::Tab);
  content->OnEvent(Event::Return);
  EXPECT_EQ(opened, 1);
}

TEST(TuiRecordViewerTest, SourceSelectionExcludesControlsAndPreservesMarkdown) {
  using namespace ftxui;
  auto document = vbox({unselectable(text("SHELL")), text("# Heading"), text("  * source"),
                        unselectable(text("12 LINE NUMBER"))});
  Screen screen(40, 4);
  Selection selection(0, 0, 39, 3);
  std::string selected;
  auto root = observe_selection(document, [&](std::string value) { selected = std::move(value); });
  Render(screen, root.get(), selection);
  EXPECT_EQ(selected.find("SHELL"), std::string::npos);
  EXPECT_EQ(selected.find("LINE NUMBER"), std::string::npos);
  EXPECT_NE(selected.find("# Heading"), std::string::npos);
  EXPECT_NE(selected.find("  * source"), std::string::npos);
  EXPECT_NE(screen.ToString().find("SHELL"), std::string::npos);
}
TEST(TuiRecordViewerTest, CompletedSelectionCopiesOnlyEncodedTextAndEmptySelectionDoesNothing) {
  TuiShell shell({}, [] {});
  auto copy = [&](std::string_view selected) {
    std::ostringstream output;
    shell.copy_selection(selected, output);
    return output.str();
  };
  EXPECT_EQ(copy("hello"), "\033]52;c;aGVsbG8=\a");
  EXPECT_EQ(copy("\033\a"), "\033]52;c;Gwc=\a");
  EXPECT_EQ(copy("a"), "\033]52;c;YQ==\a");
  EXPECT_EQ(copy("abc"), "\033]52;c;YWJj\a");
  EXPECT_TRUE(copy("").empty());
}
TEST(TuiRecordViewerTest, AlertEscapeCancelsWithoutInvokingAnAction) {
  int cancelled = 0, invoked = 0;
  Alert alert("Couldn't open Record", "A synthetic failure.",
              {{"Dismiss", [&] { ++invoked; }, true}}, [&] { ++cancelled; });
  EXPECT_TRUE(alert.OnEvent(ftxui::Event::Escape));
  EXPECT_EQ(cancelled, 1);
  EXPECT_EQ(invoked, 0);
  EXPECT_TRUE(alert.OnEvent(ftxui::Event::Return));
  EXPECT_EQ(invoked, 1);
}
TEST(TuiRecordViewerTest, ReadOnlyTextScrollsAndClampsToChangedContent) {
  TextViewState state;
  TextView view(state);
  view.content("one\ntwo\nthree");
  EXPECT_TRUE(view.OnEvent(ftxui::Event::End));
  EXPECT_EQ(state.y, 2);
  view.content("short");
  EXPECT_EQ(state.y, 0);
  EXPECT_FALSE(view.OnEvent(ftxui::Event::Return));
  EXPECT_FALSE(view.OnEvent(ftxui::Event::Character('x')));
}

TEST(TuiRecordViewerTest, ReadOnlyTextDisplaysCursorAndMovesItWithArrowKeys) {
  using namespace ftxui;
  TextViewState state;
  TextView view(state);
  view.content("first line\nsecond line");
  auto render_cursor = [&] {
    Screen screen(20, 5);
    auto root = view.Render();
    Render(screen, root.get());
    return screen.cursor();
  };
  const auto initial = render_cursor();
  EXPECT_NE(initial.shape, Screen::Cursor::Hidden);
  EXPECT_TRUE(view.OnEvent(Event::ArrowRight));
  EXPECT_TRUE(view.OnEvent(Event::ArrowDown));
  const auto moved = render_cursor();
  EXPECT_NE(moved.shape, Screen::Cursor::Hidden);
  EXPECT_EQ(moved.x, initial.x + 1);
  EXPECT_EQ(moved.y, initial.y + 1);
  EXPECT_FALSE(view.OnEvent(Event::Character('x')));
}

TEST(TuiDrawerTest, OwnsLocalFocusAndRequestsClosureWithoutNavigation) {
  TextViewState state;
  auto content = std::make_shared<TextView>(state);
  content->content("first\nsecond\nthird");
  int close_requests = 0;
  Drawer drawer(content, [&] { ++close_requests; }, {"Details", "Return", 32, 70});
  drawer.focus_content();
  EXPECT_EQ(drawer.ActiveChild(), content);
  EXPECT_TRUE(drawer.OnEvent(ftxui::Event::ArrowDown));
  EXPECT_EQ(state.y, 1);
  EXPECT_TRUE(drawer.OnEvent(ftxui::Event::Tab));
  EXPECT_NE(drawer.ActiveChild(), content);
  EXPECT_TRUE(drawer.OnEvent(ftxui::Event::Return));
  EXPECT_EQ(close_requests, 1);
  EXPECT_TRUE(drawer.OnEvent(ftxui::Event::Escape));
  EXPECT_EQ(close_requests, 2);
  EXPECT_TRUE(drawer.OnEvent(ftxui::Event::TabReverse));
  EXPECT_EQ(drawer.ActiveChild(), content);
}

TEST(TuiDrawerTest, OverlayKeepsDocumentWidthAndRestrictsSelectionToPanel) {
  using namespace ftxui;
  TextViewState state;
  auto content = std::make_shared<TextView>(state);
  content->content("PANEL CONTENT");
  Box panel_box;
  auto body = Renderer(content, [&] { return content->Render() | reflect(panel_box); });
  Drawer drawer(body, [] {}, {"Details", "Return", 32, 70});
  for (int width : {60, 100}) {
    Box document_box;
    auto document = text("UNDERLYING DOCUMENT") | reflect(document_box);
    Screen screen(width, 12);
    Selection selection(0, 0, width - 1, 11);
    std::string selected;
    auto root = observe_selection(drawer.overlay(document),
                                  [&](std::string value) { selected = std::move(value); });
    Render(screen, root.get(), selection);
    EXPECT_EQ(document_box.x_min, 0);
    EXPECT_EQ(document_box.x_max, width - 1);
    EXPECT_EQ(panel_box.x_min, width < 70 ? 1 : width - 32 + 1);
    EXPECT_EQ(panel_box.x_max, width - 2);
    EXPECT_NE(selected.find("PANEL CONTENT"), std::string::npos);
    EXPECT_EQ(selected.find("UNDERLYING"), std::string::npos);
    EXPECT_EQ(selected.find("Return"), std::string::npos);
  }
}

TEST(TuiRecordMetadataTest, UsesDomainFieldsAndSeparateOriginalTimeContextsWithoutIds) {
  using namespace folio;
  using namespace ftxui;
  core::TimestampContext created{core::Timestamp{}, "Asia/Tokyo", "Creation place"};
  core::TimestampContext modified{core::Timestamp{}, "Europe/London", "Modification place"};
  core::Document document{"Understanding Model Predictive Control", "body", created};
  auto snapshot = document.snapshot();
  snapshot.common.modified = modified;
  snapshot.directory_id = core::Id::generate();
  snapshot.common.tags = {{"control"}, {"optimization"}, {"robotics"}, {"planning"}};
  RecordMetadata::State state;
  RecordMetadata metadata(state, default_color_scheme());
  metadata.show(application::RecordSnapshot{snapshot}, "Research");
  Screen screen(38, 40);
  Render(screen, metadata.Render());
  const auto text = screen.ToString();
  EXPECT_NE(text.find("PROPERTIES"), std::string::npos);
  EXPECT_NE(text.find("Research"), std::string::npos);
  EXPECT_NE(text.find("Predictive Control"), std::string::npos);
  EXPECT_NE(text.find("#control #optimization"), std::string::npos);
  EXPECT_NE(text.find("Asia/Tokyo"), std::string::npos);
  EXPECT_NE(text.find("Europe/London"), std::string::npos);
  EXPECT_NE(text.find("Creation place"), std::string::npos);
  EXPECT_NE(text.find("Modification place"), std::string::npos);
  EXPECT_EQ(text.find(snapshot.common.id.to_string()), std::string::npos);
  EXPECT_EQ(text.find(snapshot.directory_id->to_string()), std::string::npos);
  EXPECT_FALSE(metadata.OnEvent(Event::Return));
  EXPECT_FALSE(metadata.OnEvent(Event::Character('x')));
}

TEST(TuiRecordMetadataTest, TodoFieldsAndIndependentScrolling) {
  using namespace folio;
  using namespace ftxui;
  core::TimestampContext time{core::Timestamp{}, "UTC", {}};
  core::Todo todo{"Task", "Notes", time};
  todo.set_priority(core::TodoPriority::High, time);
  todo.set_due_date(core::DateContext{std::chrono::year{2026} / 11 / 30, "UTC", {}}, time);
  RecordMetadata::State state;
  RecordMetadata metadata(state, default_color_scheme());
  metadata.show(application::RecordSnapshot{todo.snapshot()});
  Screen full(40, 40);
  Render(full, metadata.Render());
  const auto text = full.ToString();
  EXPECT_NE(text.find("Pending"), std::string::npos);
  EXPECT_NE(text.find("High"), std::string::npos);
  EXPECT_NE(text.find("2026-11-30"), std::string::npos);
  EXPECT_NE(text.find("TAGS"), std::string::npos);
  EXPECT_NE(text.find("Root"), std::string::npos);
  Screen short_screen(40, 8);
  Render(short_screen, metadata.Render());
  EXPECT_TRUE(metadata.OnEvent(Event::End));
  Screen scrolled(40, 8);
  Render(scrolled, metadata.Render());
  EXPECT_GT(state.row, 0);
  EXPECT_NE(scrolled.ToString().find("MODIFIED"), std::string::npos)
      << scrolled.ToString() << " scroll=" << state.row;
  EXPECT_TRUE(metadata.OnEvent(Event::Home));
  EXPECT_EQ(state.row, 0);
}

TEST(TuiRecordPadContentTest, DrawerCoversHeaderWithoutChangingUnderlyingLayout) {
  using namespace ftxui;
  Box body_box;
  auto body = Renderer([&] {
    return paragraph("Underlying document keeps its original width") | reflect(body_box);
  });
  auto metadata = Renderer([] { return text("Only metadata"); });
  auto content = std::make_shared<RecordPadContent>(
      body, metadata, [] {}, [] {}, default_color_scheme(), record_unit);
  content->present({"DOCUMENT", "Root", "VIEW", true});
  for (int width : {48, 90}) {
    Screen closed(width, 20);
    Render(closed, content->Render());
    const auto before = body_box;
    content->metadata_open(true);
    Screen open(width, 20);
    Render(open, content->Render());
    EXPECT_EQ(body_box.x_min, before.x_min);
    EXPECT_EQ(body_box.x_max, before.x_max);
    EXPECT_EQ(body_box.y_min, before.y_min);
    EXPECT_EQ(body_box.y_max, before.y_max);
    EXPECT_NE(open.ToString().find("METADATA"), std::string::npos);
    // The panel covers the complete Page, including its header.
    EXPECT_EQ(open.PixelAt(width - 1, 0).background_color,
              default_color_scheme().surface_container_high());
    EXPECT_EQ(open.PixelAt(width - 1, 19).background_color,
              default_color_scheme().surface_container_high());
    content->metadata_open(false);
  }
}

TEST(TuiRecordMetadataTest, LongUnbrokenValuesWrapWithoutDroppingCharacters) {
  using namespace folio;
  core::TimestampContext time{core::Timestamp{}, "UTC", {}};
  core::Document document{std::string(90, 'Z'), "", time};
  RecordMetadata::State state;
  RecordMetadata metadata(state, default_color_scheme());
  metadata.show(application::RecordSnapshot{document.snapshot()});
  ftxui::Screen screen(38, 40);
  ftxui::Render(screen, metadata.Render());
  const auto text = screen.ToString();
  EXPECT_EQ(std::count(text.begin(), text.end(), 'Z'), 90) << text;
}

TEST(TuiRecordMetadataTest, LogUsesDateContextAndDoesNotInventDirectoryOrPrivateValue) {
  using namespace folio;
  core::TimestampContext time{core::Timestamp{}, "UTC", {}};
  core::Log log{"Log title",
                "",
                time,
                {std::chrono::year{2026} / 11 / 25, "Asia/Tokyo", "Log place"},
                core::Privacy::Protected};
  RecordMetadata::State state;
  RecordMetadata metadata(state, default_color_scheme());
  metadata.show(application::RecordSnapshot{log.snapshot()});
  ftxui::Screen screen(38, 40);
  ftxui::Render(screen, metadata.Render());
  const auto text = screen.ToString();
  EXPECT_NE(text.find("2026-11-25"), std::string::npos);
  EXPECT_NE(text.find("Asia/Tokyo"), std::string::npos);
  EXPECT_NE(text.find("Log place"), std::string::npos);
  EXPECT_NE(text.find("Protected"), std::string::npos);
  EXPECT_NE(text.find("TAGS"), std::string::npos);
  EXPECT_EQ(text.find("Directory"), std::string::npos);
  EXPECT_EQ(text.find("Private"), std::string::npos);
}

TEST(TuiRecordPadContentTest, TextAddressesAreChildrenAndResumeCannotReplaceAnExplicitChild) {
  using namespace folio;
  using Position = RecordPadContent::Position;
  auto content = std::make_shared<RecordPadContent>(
      ftxui::Renderer([] { return ftxui::text(""); }),
      ftxui::Renderer([] { return ftxui::text(""); }), [] {}, [] {}, default_color_scheme(),
      navigation::description<RecordPadPage>().unit);
  const application::RecordRef record{core::RecordType::Document, core::Id::generate()};
  const RecordText::Cursor cursor{RecordText::Area::Body, {2, 30}};
  const auto root = RecordPadPage::destination(record);
  const auto text = RecordPadPage::destination(record, cursor);
  ASSERT_EQ(root.size(), 2u);
  ASSERT_EQ(text.size(), 3u);
  EXPECT_EQ(root[1], text[1]);
  EXPECT_EQ(text[2].get_if<Position>()->part, Position::Part::Text);
  EXPECT_EQ(content->resume({root, 2}, cursor), text);
  EXPECT_FALSE(content->resume({text, 3}, {}));
  auto invalid = text;
  invalid[1] = content->navigation().anchor({record, Position::Part::Content, cursor});
  EXPECT_FALSE(content->navigation().visitable({invalid, 2}));
  EXPECT_FALSE(content->navigation().visitable({invalid, 3}));
  invalid = text;
  invalid[2] = content->navigation().anchor(
      {{core::RecordType::Document, core::Id::generate()}, Position::Part::Text, cursor});
  EXPECT_FALSE(content->navigation().visitable({invalid, 3}));
}

TEST(TuiDrawerTest, HeaderCloseControlStaysOnOneRow) {
  using namespace ftxui;
  auto body = Renderer([] { return text("FIRST METADATA ROW"); });
  Drawer drawer(body, [] {}, {"METADATA", "→", 42, 64});
  Screen screen(42, 14);
  Render(screen, drawer.overlay(text("Underlying content")));
  auto row = [&](int y) {
    std::string result;
    for (int x = 0; x < screen.dimx(); ++x)
      result += screen.PixelAt(x, y).character;
    return result;
  };
  EXPECT_NE(row(1).find("METADATA"), std::string::npos);
  EXPECT_NE(row(1).find("[ → ]"), std::string::npos);
  EXPECT_NE(row(3).find("FIRST METADATA ROW"), std::string::npos);
}

TEST(TuiDrawerTest, ClearedOverlayKeepsThemeForeground) {
  using namespace ftxui;
  auto body = Renderer([] { return text("Metadata values"); });
  const auto& scheme = default_color_scheme();
  Drawer drawer(body, [] {}, {"METADATA", "×", 42, 64}, scheme);
  Screen screen(85, 24);
  Render(screen, drawer.overlay(text("Underlying")) | color(scheme.on_surface()) |
                     bgcolor(scheme.surface()));
  EXPECT_EQ(screen.PixelAt(84, 0).foreground_color, scheme.on_surface());
  EXPECT_EQ(screen.PixelAt(44, 1).foreground_color, scheme.on_surface());
}

TEST(TuiRecordPadContentTest, LongMultilingualDocumentDoesNotObscureDrawerInTerminalOutput) {
  using namespace folio;
  using namespace ftxui;
  core::TimestampContext time{core::Timestamp{std::chrono::seconds{1800000000}}, "UTC", {}};
  std::string source;
  for (int i = 0; i < 100; ++i)
    source += "## 多语言 / Observations\n日本語の記録 / Le café refroidit\n\n";
  core::Log log{"Sample Log – 海边观测 / Coastal observation", source, time,
                core::DateContext{std::chrono::year{2026} / 11 / 25, "UTC", {}}};
  const application::RecordSnapshot snapshot{log.snapshot()};
  RecordText::Cursor cursor;
  RecordMetadata::State metadata_state;
  auto view = std::make_shared<RecordPadView>(cursor);
  auto metadata = std::make_shared<RecordMetadata>(metadata_state, default_color_scheme());
  view->show(snapshot, false);
  metadata->show(snapshot, {});
  auto content = std::make_shared<RecordPadContent>(
      view, metadata, [] {}, [] {}, default_color_scheme(), record_unit);
  content->present({"LOG", "2026-11-25", "VIEW", true});
  for (const auto [width, height] : {std::pair{85, 24}, std::pair{100, 40}}) {
    content->metadata_open(false);
    Screen screen(width, height);
    Render(screen, content->Render());
    screen.Clear();
    content->metadata_open(true);
    Render(screen, observe_selection(content->Render(), [](std::string) {}));
    EXPECT_EQ(screen.PixelAt(width - 1, 0).background_color,
              default_color_scheme().surface_container_high());
    EXPECT_EQ(screen.PixelAt(width - 1, height - 1).background_color,
              default_color_scheme().surface_container_high());
    EXPECT_NE(screen.ToString().find("METADATA"), std::string::npos);
    EXPECT_NE(screen.ToString().find("PROPERTIES"), std::string::npos);
  }
}
