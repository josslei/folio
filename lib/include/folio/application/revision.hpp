#pragma once

#include <array>
#include <cstddef>
#include <string_view>

namespace folio::application {

struct Revision {
  std::array<unsigned char, 32> fingerprint;
  bool operator==(const Revision&) const = default;
};
// State equality, not chronological history, authorization or proof of execution.
[[nodiscard]] Revision entry_revision(std::string_view type, std::string_view bytes);
} // namespace folio::application
