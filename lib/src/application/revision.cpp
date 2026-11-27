#include <folio/application/revision.hpp>
#include <folio/core/types.hpp>
#include <sodium.h>
#include <cstdint>

namespace folio::application {
Revision entry_revision(std::string_view type, std::string_view bytes) {
  core::ensure_sodium_initialized();
  Revision result{};
  crypto_generichash_state state;
  crypto_generichash_init(&state, nullptr, 0, result.fingerprint.size());
  const auto append = [&](std::string_view value) {
    std::array<unsigned char, 8> length{};
    auto size = static_cast<std::uint64_t>(value.size());
    for (auto& byte : length) {
      byte = static_cast<unsigned char>(size & 0xff);
      size >>= 8;
    }
    crypto_generichash_update(&state, length.data(), length.size());
    crypto_generichash_update(&state, reinterpret_cast<const unsigned char*>(value.data()),
                              value.size());
  };
  append("folio-entry-revision-v1");
  append(type);
  append(bytes);
  crypto_generichash_final(&state, result.fingerprint.data(), result.fingerprint.size());
  return result;
}
} // namespace folio::application
