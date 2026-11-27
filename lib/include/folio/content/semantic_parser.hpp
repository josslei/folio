#pragma once

#include <folio/core/composition.hpp>
#include <folio/core/types.hpp>
#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

namespace folio::content {

struct SourceRange {
  std::size_t begin;
  std::size_t end;
  bool operator==(const SourceRange&) const = default;
};
enum class DiagnosticCode {
  InvalidOwnershipUri,
  UnsupportedOwnershipForm,
  ResourceLimit,
  InvalidSourcePosition
};
struct Diagnostic {
  DiagnosticCode code;
  SourceRange source;
  std::optional<core::Id> target;
};
// Ownership is resolved by the caller; parsing never generates/executes Commands.
struct OwnershipDeclaration {
  core::Id target;
  core::CompositionType type;
  SourceRange source;
};
struct ParseResult {
  std::vector<OwnershipDeclaration> ownership;
  std::vector<Diagnostic> diagnostics;
};
struct ParseLimits {
  std::size_t expressions = 4096;
  std::size_t diagnostics = 128;
  std::size_t source_bytes = 64 * 1024 * 1024;
};
// Ranges address this exact UTF-8 content field, not serialized TOML escaping.
[[nodiscard]] ParseResult parse(std::string_view source, ParseLimits limits = {});

} // namespace folio::content
