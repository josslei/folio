#include "tui/pages/record_pad/content/document_content.hpp"
#include <ftxui/dom/elements.hpp>

namespace folio::tui {
DocumentContent::DocumentContent(RecordText::Cursor& state) : RecordText(state) {}
void DocumentContent::show(const core::Document::Snapshot& snapshot) {
  RecordText::source(snapshot.common.title, snapshot.content);
}
ftxui::Element DocumentContent::OnRender() {
  using namespace ftxui;
  auto body =
      vbox({title() | bold, unselectable(separator()), text(""), RecordText::body() | flex});
  return body | flex;
}
} // namespace folio::tui
