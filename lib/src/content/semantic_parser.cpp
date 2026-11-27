#include <folio/content/semantic_parser.hpp>
#include <cmark.h>

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <string>

namespace folio::content {
namespace {
bool hex(char c) {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
std::optional<core::CompositionType> type(std::string_view value) {
  constexpr std::array<std::string_view, 5> names{"log", "document", "todo", "event", "habit"};
  for (unsigned index = 0; index != names.size(); ++index)
    if (value == names[index]) return static_cast<core::CompositionType>(index);
  return {};
}
bool inline_form(std::string_view text) {
  if (text.empty() || text.front() != '[') return false;
  unsigned depth = 0;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '\\') {
      ++i;
      continue;
    }
    if (text[i] == '[') ++depth;
    if (text[i] == ']' && --depth == 0) return i + 1 < text.size() && text[i + 1] == '(';
  }
  return false;
}
} // namespace

ParseResult parse(std::string_view source, ParseLimits limits) {
  ParseResult result;
  const auto diagnostic = [&](DiagnosticCode code, SourceRange range,
                              std::optional<core::Id> target = std::nullopt) {
    if (result.diagnostics.size() < std::max(std::size_t{1}, limits.diagnostics))
      result.diagnostics.push_back({code, range, std::move(target)});
  };
  if (source.size() > limits.source_bytes) {
    diagnostic(DiagnosticCode::ResourceLimit, {0, source.size()});
    return result;
  }
  using Node = std::unique_ptr<cmark_node, decltype(&cmark_node_free)>;
  Node document{cmark_parse_document(source.data(), source.size(), CMARK_OPT_DEFAULT),
                cmark_node_free};
  if (!document) throw std::bad_alloc{};
  std::vector<std::size_t> lines{0};
  for (std::size_t index = 0; index < source.size(); ++index) {
    if (source[index] == '\r') {
      if (index + 1 < source.size() && source[index + 1] == '\n') ++index;
      lines.push_back(index + 1);
    } else if (source[index] == '\n')
      lines.push_back(index + 1);
  }
  const auto offset = [&](int line, int column) -> std::optional<std::size_t> {
    if (line <= 0 || column <= 0 || static_cast<std::size_t>(line) > lines.size()) return {};
    const auto value = lines[line - 1] + static_cast<std::size_t>(column - 1);
    if (value > source.size()) return {};
    return value;
  };
  using Iter = std::unique_ptr<cmark_iter, decltype(&cmark_iter_free)>;
  Iter iter{cmark_iter_new(document.get()), cmark_iter_free};
  if (!iter) throw std::bad_alloc{};
  while (const auto event = cmark_iter_next(iter.get())) {
    if (event == CMARK_EVENT_DONE) break;
    if (event != CMARK_EVENT_ENTER) continue;
    auto* node = cmark_iter_get_node(iter.get());
    const auto kind = cmark_node_get_type(node);
    if (kind != CMARK_NODE_LINK && kind != CMARK_NODE_IMAGE) continue;
    const std::string_view uri = cmark_node_get_url(node);
    if (!uri.starts_with("folio://")) continue;
    const auto question = uri.find('?');
    if (question == uri.npos) continue;
    const auto query = uri.substr(question + 1);
    // Only the reserved ownership subset belongs to this initial grammar.
    bool owning = false;
    for (std::size_t start = 0; start <= query.size();) {
      const auto end = query.find('&', start);
      const auto part = query.substr(start, end == query.npos ? query.npos : end - start);
      if (part == "rel=owned" || part.starts_with("rel=owned#")) owning = true;
      if (end == query.npos) break;
      start = end + 1;
    }
    if (!owning) continue;
    auto begin = offset(cmark_node_get_start_line(node), cmark_node_get_start_column(node));
    auto last = offset(cmark_node_get_end_line(node), cmark_node_get_end_column(node));
    if (!begin || !last || *last < *begin || *last >= source.size()) {
      diagnostic(DiagnosticCode::InvalidSourcePosition, {0, source.size()});
      continue;
    }
    const SourceRange range{*begin, *last + 1};
    if (kind == CMARK_NODE_IMAGE ||
        !inline_form(source.substr(range.begin, range.end - range.begin))) {
      diagnostic(DiagnosticCode::UnsupportedOwnershipForm, range);
      continue;
    }
    const auto slash = uri.find('/', 8);
    const auto record_type = type(uri.substr(8, std::min(slash, question) - 8));
    bool valid = record_type.has_value() && uri.find('#') == uri.npos;
    for (std::size_t i = 8; i < question; ++i) {
      if (uri[i] == '%') {
        if (i + 2 >= question || !hex(uri[i + 1]) || !hex(uri[i + 2]))
          valid = false;
        else
          i += 2;
      } else if (static_cast<unsigned char>(uri[i]) <= 0x20)
        valid = false;
    }
    std::optional<core::Id> target;
    bool seen_id = false, seen_rel = false;
    for (std::size_t start = 0; start <= query.size();) {
      const auto end = query.find('&', start);
      const auto part = query.substr(start, end == query.npos ? query.npos : end - start);
      if (part.starts_with("id=")) {
        if (seen_id) valid = false;
        seen_id = true;
        target = core::Id::parse(part.substr(3));
      } else if (part == "rel=owned") {
        if (seen_rel) valid = false;
        seen_rel = true;
      } else
        valid = false;
      if (end == query.npos) break;
      start = end + 1;
    }
    if (!valid || !target)
      diagnostic(DiagnosticCode::InvalidOwnershipUri, range, target);
    else if (result.ownership.size() >= limits.expressions) {
      diagnostic(DiagnosticCode::ResourceLimit, range);
      break;
    } else
      result.ownership.push_back({*target, *record_type, range});
  }
  return result;
}
} // namespace folio::content
