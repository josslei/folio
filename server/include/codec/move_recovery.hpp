#pragma once
#include "storage/normal_repository.hpp"
#include "storage/codec.hpp"

namespace folio::codec::move_recovery {
inline constexpr std::string_view dispatch_key = "folio.normal.record-move.v1";
inline constexpr std::size_t max_bytes = 64 * 1024;
using Information = core::storage::NormalRepository::MoveInformation;
using Error = core::storage::codec::CodecError;
/// Versioned business payload, opaque to Journal. Contains authorization/context
/// and exact-byte fingerprints, never Record contents or runtime receipt identity.
[[nodiscard]] core::Result<std::string, Error> encode(const Information& information);
/// Strict bounded decoding; unsupported versions/fields and unsafe paths fail.
[[nodiscard]] core::Result<Information, Error> decode(std::string_view bytes);
} // namespace folio::codec::move_recovery
