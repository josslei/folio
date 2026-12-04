#pragma once
#include <cstddef>
#include <filesystem>
#include <string>
#include <system_error>
#include <variant>

namespace folio::io {
enum class ReadErrorCode { IoError, LimitExceeded };
struct ReadError {
  ReadErrorCode code;
  std::filesystem::path path;
  std::string message;
  std::error_code system_error;
};
// Owns opaque bytes; std::string supplies storage only, with no text decoding.
// The caller supplies confinement/symlink policy and a maximum byte count.
std::variant<std::string, ReadError> read_file(const std::filesystem::path& path,
                                               std::size_t max_bytes);
} // namespace folio::io
