#include "tui/shell/tui_shell.hpp"
#include "tui/pages/browser/browser_page.hpp"
#include "tui/pages/record_pad/record_pad_page.hpp"
#include "tui/components/text_view.hpp"
#include <ftxui/component/event.hpp>
#include <ftxui/screen/terminal.hpp>
#include <ostream>
namespace folio::tui {
template <> const navigation::Description& navigation::description<TuiShell>() {
  static const auto description = navigation::NavigableComponent::describe<TuiShell>();
  return description;
}
namespace {
std::string clipboard_sequence(std::string_view text) {
  constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string result = "\033]52;c;";
  for (std::size_t i = 0; i < text.size(); i += 3) {
    const auto a = static_cast<unsigned char>(text[i]);
    const auto b = i + 1 < text.size() ? static_cast<unsigned char>(text[i + 1]) : 0;
    const auto c = i + 2 < text.size() ? static_cast<unsigned char>(text[i + 2]) : 0;
    result += alphabet[a >> 2];
    result += alphabet[((a & 3) << 4) | (b >> 4)];
    result += i + 1 < text.size() ? alphabet[((b & 15) << 2) | (c >> 6)] : '=';
    result += i + 2 < text.size() ? alphabet[c & 63] : '=';
  }
  return result + '\a';
}

constexpr int minimum_width = 80;
constexpr int minimum_height = 24;
bool too_small() {
  const auto size = ftxui::Terminal::Size();
  return size.dimx < minimum_width || size.dimy < minimum_height;
}
} // namespace
TuiShell::TuiShell(ftxui::Component page, std::function<void()> quit, const ColorScheme& scheme,
                   std::shared_ptr<UiServices> services, navigation::Location initial_location,
                   std::function<ftxui::Element()> global_status)
    : navigation::NavigableComponent(folio::tui::navigation::description<TuiShell>()),
      preservation_(services ? services->preservation : std::make_shared<StatePreservation>()),
      services_(std::move(services)), scheme_(scheme), page_(std::move(page)),
      active_page_(std::dynamic_pointer_cast<Page>(page_)),
      global_status_(std::move(global_status)), quit_(std::move(quit)),
      bottom_bar_(std::make_shared<BottomBar>(
          [this] {
            auto columns = active_page_ ? active_page_->status_columns() : BottomBar::Columns{};
            if (global_status_)
              if (auto notice = global_status_()) columns.push_back({std::move(notice), 0});
            return columns;
          },
          scheme)) {
  if (page_ && !active_page_) throw std::invalid_argument("Shell requires the Page contract");
  if (page_) Add(page_);
  browser_page_ = std::dynamic_pointer_cast<BrowserPage>(page_);
  Add(bottom_bar_);
  initialize_navigation(std::move(initial_location));
}
TuiShell::TuiShell(BrowserQueryController& queries, std::function<void()> wake,
                   std::function<void()> quit, const ColorScheme& scheme,
                   application::BackendConnectionHandle* backend,
                   std::function<ftxui::Element()> global_status)
    : TuiShell(ftxui::Component{}, std::move(quit), scheme, {}, {}, std::move(global_status)) {
  services_ = std::make_shared<UiServices>(queries, std::move(wake), scheme, preservation_);
  services_->backend = backend;
  initialize_navigation(BrowserPage::initial_location());
}
void TuiShell::initialize_navigation(navigation::Location initial_location) {
  if (services_) {
    if (initial_location.empty()) initial_location = BrowserPage::initial_location();
    navigation_.emplace(
        *this, std::move(initial_location),
        [this](const navigation::Location& location) {
          ftxui::Component active =
              location.front().is<BrowserPage>()
                  ? std::static_pointer_cast<ftxui::ComponentBase>(browser_page_)
                  : std::static_pointer_cast<ftxui::ComponentBase>(record_pad_);
          if (!active) throw std::logic_error("Resolved Page is not retained");
          auto contract = std::dynamic_pointer_cast<Page>(active);
          if (!contract) throw std::logic_error("Resolved component has no Page contract");
          if (page_ != active) {
            if (page_) page_->Detach();
            page_ = std::move(active);
            active_page_ = std::move(contract);
            Add(page_);
          }
          if (auto browser = std::dynamic_pointer_cast<BrowserPage>(page_)) {
            browser->set_navigation_manager(navigation_ ? &*navigation_ : nullptr);
            browser->navigation_changed(location);
          } else if (record_pad_) {
            record_pad_->bind(navigation_ ? &*navigation_ : nullptr);
            record_pad_->navigation_changed(location);
          }
        },
        services_.get());
    auto* browser = dynamic_cast<BrowserPage*>(page_.get());
    if (!browser) {
      if (record_pad_) record_pad_->bind(&*navigation_);
      return;
    }
    browser->set_navigation_manager(&*navigation_);
    // Exact Section Root activation already focuses its TopBar section.
  }
}
TuiShell::~TuiShell() {
  if (browser_page_) browser_page_->set_navigation_manager(nullptr);
  if (record_pad_) record_pad_->bind(nullptr);
}

std::shared_ptr<navigation::INavigable> TuiShell::resolve_child(const navigation::Anchor& child,
                                                                const navigation::Context&) const {
  if (child.is<BrowserPage>()) return browser_page_;
  if (child.is<RecordPadPage>()) return record_pad_;
  return {};
}
void TuiShell::host(const std::shared_ptr<navigation::INavigable>& destination,
                    const navigation::Context& context) {
  if (context.path.empty()) throw std::logic_error("Shell cannot host an empty path");
  if (context.path.front().is<RecordPadPage>()) {
    auto candidate = std::dynamic_pointer_cast<RecordPadPage>(destination);
    if (!candidate) throw std::logic_error("Record factory returned another Page");
    record_pad_ = std::move(candidate);
    return;
  }
  if (!context.path.front().is<BrowserPage>())
    throw std::logic_error("Shell cannot host this Page");
  auto candidate = std::dynamic_pointer_cast<BrowserPage>(destination);
  if (!candidate)
    candidate = std::dynamic_pointer_cast<BrowserPage>(
        context.path.front().construct(services_.get(), destination));
  if (!candidate) throw std::logic_error("Browser factory returned an empty page");
  browser_page_ = std::move(candidate);
}
void TuiShell::copy_selection(std::string_view selected, std::ostream& output) const {
  if (!selected.empty()) output << clipboard_sequence(selected) << std::flush;
}
void TuiShell::invalidate_record(std::optional<core::Id> id) {
  if (record_pad_) record_pad_->invalidate(id);
}
void TuiShell::process_completion() {
  if (record_pad_) record_pad_->process_completion();
  if (page_ == browser_page_ && browser_page_) browser_page_->reconcile_navigation();
}

ftxui::Element TuiShell::OnRender() {
  using namespace ftxui;
  auto page_content =
      too_small() ? vbox({text("Terminal too small") | hcenter, text("Minimum: 80 x 24") | hcenter,
                          text("Resize to continue") | hcenter}) |
                        center
                  : (page_ == record_pad_ ? page_->Render() : unselectable(page_->Render()));
  auto content = hbox({unselectable(text(" ")), page_content | flex, unselectable(text(" "))});
  // Reserved Shell navigation row (Back / Forward / contextual Back).
  // Page content follows immediately; controls remain deferred.
  return vbox({text(""), content | flex, unselectable(bottom_bar_->Render()), text("")}) |
         bgcolor(scheme_.surface()) | color(scheme_.on_surface());
}
bool TuiShell::OnEvent(ftxui::Event event) {
  if (event == ftxui::Event::CtrlQ) {
    quit_();
    return true;
  }
  // Keep the hosted page and its cursor intact while it is not visible.
  if (too_small()) return false;
  if (event == ftxui::Event::Escape) {
    if (page_ == record_pad_ && record_pad_) {
      if (record_pad_->contextual_back()) return true;
      // Existing Record contextual return uses exact History, not structural Up.
      // TODO(ALERT-03): Closing/preservation cleanup needs an agreed lifecycle.
      if (navigation_) navigation_->history_back();
    } else if (navigation_)
      navigation_->contextual_back();
    return true;
  }
  return ComponentBase::OnEvent(event);
}
} // namespace folio::tui
