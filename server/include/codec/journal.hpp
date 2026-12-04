#pragma once
#include "recovery/journal.hpp"

namespace folio::codec::journal {
inline constexpr std::size_t max_information = 1024 * 1024;
inline constexpr std::size_t max_event_bytes = max_information + 81;
inline constexpr std::size_t frame_header_bytes = 49;
inline constexpr std::size_t frame_overhead = frame_header_bytes + 32;
struct ValidPrefix {
  recovery::TicketHistory history;
  std::size_t boundary;
  bool incomplete_tail;
};
/// Version 2 Ticket header: identity and dispatch key occur only once.
[[nodiscard]] recovery::JournalResult<std::string> header(std::string_view id,
                                                          std::string_view key);
/// Self-delimiting Frame; identity/key are supplied by the Ticket header on decode.
[[nodiscard]] recovery::JournalResult<std::string> encode(const recovery::JournalEvent& event);
/// Validate one bounded file. Only recognizable short final Frames are incomplete;
/// malformed or checksum-invalid complete information is never disposable.
[[nodiscard]] recovery::JournalResult<ValidPrefix> prefix(std::string_view bytes,
                                                          std::string_view id);
} // namespace folio::codec::journal
