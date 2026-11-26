#include "tui/pages/record_pad/content/memo_content.hpp"
#include <ftxui/dom/elements.hpp>

namespace folio::tui {
MemoContent::MemoContent(RecordText::Cursor& state) : RecordText(state) {}
void MemoContent::show(const core::Memo::Snapshot& snapshot) {
  RecordText::source(snapshot.title, snapshot.content);
}
ftxui::Element MemoContent::OnRender() {
  using namespace ftxui;
  auto body =
      vbox({title() | bold, unselectable(separator()), text(""), RecordText::body() | flex});
  return body | flex;
}
} // namespace folio::tui
