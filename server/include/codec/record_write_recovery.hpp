#pragma once
#include "storage/normal_repository.hpp"
#include "storage/codec.hpp"

namespace folio::codec::record_write_recovery {
inline constexpr std::string_view save_key = "folio.normal.record-save.v1";
inline constexpr std::string_view create_key = "folio.normal.record-create.v1";
inline constexpr std::string_view directory_create_key = "folio.normal.directory-create.v1";
/// Stable dispatch association for the exact protected native write kind.
std::string_view dispatch_key(const core::storage::NormalRepository::WriteInformation& info);
using Information = core::storage::NormalRepository::WriteInformation;
struct Envelope {
  Information information;
  std::string bytes;
};
using Error = core::storage::codec::CodecError;
/// Strict versioned context; Record bytes are protected separately, never in logs.
[[nodiscard]] core::Result<std::string, Error> encode(const Information& information);
[[nodiscard]] core::Result<Information, Error> decode(std::string_view bytes);
/// Self-contained activation representation, independent of Journal registration.
[[nodiscard]] core::Result<std::string, Error> encode_envelope(const Information& information,
                                                               std::string_view bytes);
[[nodiscard]] core::Result<Envelope, Error> decode_envelope(std::string_view bytes);
} // namespace folio::codec::record_write_recovery
