#include "tui/pages/record_pad/record_metadata.hpp"
#include "frontend/time/date_time.hpp"
#include <ftxui/component/event.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/string.hpp>
#include <algorithm>
#include <type_traits>

namespace folio::tui {
namespace {
// paragraph wraps at spaces but clips a single overlong token. Split only those
// tokens at glyph boundaries, then leave ordinary wrapping to paragraph.
class MetadataValue final : public ftxui::Node {
public:
  explicit MetadataValue(std::string value)
      : Node({ftxui::paragraph(value)}), value_(std::move(value)) {}
  void SetBox(ftxui::Box box) override {
    const int width = std::max(1, box.x_max - box.x_min + 1);
    if (width != width_) {
      width_ = width;
      changed_ = true;
      std::string wrapped;
      int token_width = 0;
      for (const auto& glyph : ftxui::Utf8ToGlyphs(value_)) {
        if (glyph.empty()) continue; // Continuation cell of a wide glyph.
        const int cells = ftxui::string_width(glyph);
        if (glyph == " " || glyph == "\n")
          token_width = 0;
        else {
          if (token_width + cells > width) {
            wrapped += '\n';
            token_width = 0;
          }
          token_width += cells;
        }
        wrapped += glyph;
      }
      children_[0] = ftxui::paragraph(wrapped);
      children_[0]->ComputeRequirement();
    }
    Node::SetBox(box);
    children_[0]->SetBox(box);
  }
  void Check(Status* status) override {
    Node::Check(status);
    status->need_iteration |= changed_;
    changed_ = false;
  }

private:
  std::string value_;
  int width_ = 0;
  bool changed_ = false;
};

// reflect() records the clipped visible box during Render. Scroll bounds need
// the complete laid-out document height, including offscreen wrapped rows.
class DocumentHeight final : public ftxui::Node {
public:
  DocumentHeight(ftxui::Element child, int& rows) : Node({std::move(child)}), rows_(rows) {}
  void SetBox(ftxui::Box box) override {
    Node::SetBox(box);
    rows_ = std::max(1, box.y_max - box.y_min + 1);
    children_[0]->SetBox(box);
  }

private:
  int& rows_;
};
} // namespace

RecordMetadata::RecordMetadata(State& state, const ColorScheme& scheme)
    : state_(state), scheme_(scheme) {}

void RecordMetadata::show(const std::optional<application::RecordSnapshot>& snapshot,
                          const std::optional<std::string>& directory_name) {
  sections_.clear();
  if (!snapshot) return;
  std::visit(
      [&](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        Section properties{"PROPERTIES", {{"Title", value.common.title}}, {}};
        auto field = [&](std::string label, std::string text) {
          properties.fields.emplace_back(std::move(label), std::move(text));
        };
        if constexpr (std::is_same_v<T, core::Log::Snapshot>) {
          field("Log Date", application::time::date_text(value.log_date.date).value_or("—"));
          field("Timezone", value.log_date.timezone);
          field("Location", value.log_date.location.value_or("—"));
        } else {
          field("Directory", value.directory_id ? directory_name.value_or("—") : "Root");
        }
        if constexpr (std::is_same_v<T, core::Todo::Snapshot>) {
          field("Status", value.status == core::TodoStatus::Completed ? "Completed" : "Pending");
          const char* priority = "None";
          switch (value.priority) {
          case core::TodoPriority::None:
            break;
          case core::TodoPriority::Low:
            priority = "Low";
            break;
          case core::TodoPriority::Medium:
            priority = "Medium";
            break;
          case core::TodoPriority::High:
            priority = "High";
            break;
          }
          field("Priority", priority);
          std::string due = "—";
          if (value.due_date)
            std::visit(
                [&](const auto& context) {
                  if constexpr (std::is_same_v<std::decay_t<decltype(context)>, core::DateContext>)
                    due = application::time::date_text(context.date).value_or("—");
                },
                *value.due_date);
          field("Due Date", due);
          if (value.due_date)
            std::visit(
                [&](const auto& context) {
                  field("Timezone", context.timezone);
                  field("Location", context.location.value_or("—"));
                },
                *value.due_date);
        }
        field("Privacy", value.common.privacy == core::Privacy::Normal      ? "Normal"
                         : value.common.privacy == core::Privacy::Protected ? "Protected"
                                                                            : "Hidden");
        sections_.push_back(std::move(properties));
        if constexpr (requires { value.common.tags; }) {
          Section tags{"TAGS", {}, {}};
          for (const auto& tag : value.common.tags)
            tags.tags.push_back("#" + tag.value);
          sections_.push_back(std::move(tags));
        }
        auto context = [&](std::string heading, const core::TimestampContext& time) {
          // TODO(TIME-02): Shared Frontend timezone conversion must precede displaying
          // a clock time beside its original timezone. Do not substitute OS-local time.
          sections_.push_back({std::move(heading),
                               {{"Time", "—"},
                                {"Timezone", time.timezone},
                                {"Location", time.location.value_or("—")}},
                               {}});
        };
        context("CREATED", value.common.created);
        context("MODIFIED", value.common.modified);
      },
      *snapshot);
}

bool RecordMetadata::OnEvent(ftxui::Event event) {
  if (sections_.empty()) return false;
  int step = 0;
  if (event == ftxui::Event::ArrowDown)
    step = 1;
  else if (event == ftxui::Event::ArrowUp)
    step = -1;
  else if (event == ftxui::Event::PageDown)
    step = std::max(1, viewport_.y_max - viewport_.y_min);
  else if (event == ftxui::Event::PageUp)
    step = -std::max(1, viewport_.y_max - viewport_.y_min);
  else if (event == ftxui::Event::Home)
    state_.row = 0;
  else if (event == ftxui::Event::End)
    state_.row = std::max(0, rows_ - 1);
  else if (event.is_mouse() && viewport_.Contain(event.mouse().x, event.mouse().y)) {
    if (event.mouse().button == ftxui::Mouse::WheelDown)
      step = 3;
    else if (event.mouse().button == ftxui::Mouse::WheelUp)
      step = -3;
    else
      return false;
    TakeFocus();
  } else
    return false;
  state_.row = std::clamp(state_.row + step, 0, std::max(0, rows_ - 1));
  return true;
}

ftxui::Element RecordMetadata::OnRender() {
  using namespace ftxui;
  if (sections_.empty()) return text("Metadata unavailable.");
  Elements content{text("")};
  for (const auto& section : sections_) {
    if (content.size() > 1) content.push_back(text(""));
    content.push_back(text(section.title) | bold | color(scheme_.primary()));
    for (const auto& [label, value] : section.fields) {
      // Native hbox/paragraph composition negotiates wrapped row heights. ColumnLayout
      // clips cells and does not currently negotiate reflow heights, so it is unsuitable here.
      content.push_back(
          hbox({text(label) | color(scheme_.text_muted()) | size(WIDTH, EQUAL, 10),
                std::make_shared<MetadataValue>(value.empty() ? "—" : value) | flex}));
    }
    if (section.title == "TAGS") {
      Elements tags;
      for (const auto& tag : section.tags)
        tags.push_back(std::make_shared<MetadataValue>(tag + " ") | color(scheme_.secondary()));
      content.push_back(tags.empty() ? text("—") : hflow(std::move(tags)));
    }
  }
  return (std::make_shared<DocumentHeight>(vbox(std::move(content)), rows_) |
          focusPosition(0, state_.row) | vscroll_indicator | yframe | flex) |
         reflect(viewport_);
}
} // namespace folio::tui
