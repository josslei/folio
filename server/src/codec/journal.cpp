#include "codec/journal.hpp"
#include <folio/core/types.hpp>
#include <sodium.h>
#include <algorithm>

namespace folio::codec::journal {
namespace {
using namespace recovery;
JournalError failure(JournalErrorCode code, std::string message) {
  return {code, std::move(message), {}, {}};
}
void integer(std::string& out, std::uint64_t value, unsigned count) {
  for (unsigned i = 0; i < count; ++i)
    out.push_back(static_cast<char>(value >> (8 * i)));
}
std::uint64_t read_integer(std::string_view bytes, std::size_t offset, unsigned count) {
  std::uint64_t value = 0;
  for (unsigned i = 0; i < count; ++i)
    value |= std::uint64_t{static_cast<unsigned char>(bytes[offset + i])} << (8 * i);
  return value;
}
std::string digest(std::string_view bytes) {
  core::ensure_sodium_initialized();
  std::string hash(32, '\0');
  crypto_generichash(reinterpret_cast<unsigned char*>(hash.data()), hash.size(),
                     reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size(), nullptr,
                     0);
  return hash;
}
bool valid_id(std::string_view id) {
  auto parsed = core::Id::parse(id);
  return parsed && parsed->to_string() == id;
}
} // namespace
recovery::JournalResult<std::string> header(std::string_view id, std::string_view key) {
  if (!valid_id(id) || key.empty() || key.size() > 256 || key.find('\0') != key.npos)
    return failure(JournalErrorCode::InvalidArgument, "Invalid Ticket header");
  std::string out{"FJTK"};
  integer(out, 2, 4);
  out += id;
  integer(out, key.size(), 2);
  out += key;
  out += digest(out);
  return out;
}
recovery::JournalResult<std::string> encode(const recovery::JournalEvent& event) {
  if (event.information.size() > max_information ||
      (event.sequence == 0 ? event.kind != EventKind::Open : event.kind == EventKind::Open) ||
      (event.kind == EventKind::Close && !event.information.empty()) ||
      static_cast<unsigned>(event.kind) > 2)
    return failure(JournalErrorCode::InvalidArgument, "Invalid Journal Event");
  std::string out{"FJEV"};
  integer(out, event.sequence, 8);
  integer(out, static_cast<unsigned>(event.kind), 1);
  integer(out, event.information.size(), 4);
  out += digest(out);
  out += event.information;
  out += digest(out);
  return out;
}
recovery::JournalResult<ValidPrefix> prefix(std::string_view bytes, std::string_view id) {
  if (bytes.size() > 16 * 1024 * 1024)
    return failure(JournalErrorCode::LimitExceeded, "Ticket byte limit");
  if (bytes.size() < 46) return failure(JournalErrorCode::Incomplete, "Incomplete Ticket header");
  if (bytes.substr(0, 4) != "FJTK")
    return failure(JournalErrorCode::Corrupt, "Invalid Ticket magic");
  if (read_integer(bytes, 4, 4) != 2)
    return failure(JournalErrorCode::Unsupported, "Unsupported Ticket version");
  const auto key_size = read_integer(bytes, 44, 2);
  if (!key_size || key_size > 256 || bytes.substr(8, 36) != id)
    return failure(JournalErrorCode::Corrupt, "Invalid Ticket identity or key length");
  const auto start = 46 + key_size + 32;
  if (bytes.size() < start)
    return failure(JournalErrorCode::Incomplete, "Incomplete Ticket header");
  if (bytes.substr(46 + key_size, 32) != digest(bytes.substr(0, 46 + key_size)))
    return failure(JournalErrorCode::Corrupt, "Ticket header integrity failure");
  const std::string key{bytes.substr(46, key_size)};
  if (key.find('\0') != key.npos) return failure(JournalErrorCode::Corrupt, "Invalid dispatch key");
  ValidPrefix result{{}, start, false};
  while (result.boundary < bytes.size()) {
    const auto tail = bytes.substr(result.boundary);
    const auto sequence = result.history.events.size();
    if (result.history.closed || sequence >= 4096)
      return failure(JournalErrorCode::Corrupt, "Information after Close or Event limit");
    // Recognize the expected header prefix before treating EOF as an interrupted write.
    std::string expected{"FJEV"};
    integer(expected, sequence, 8);
    const auto fixed = std::min<std::size_t>(tail.size(), expected.size());
    if (tail.substr(0, fixed) != std::string_view(expected).substr(0, fixed))
      return failure(JournalErrorCode::Corrupt, "Invalid Frame magic or sequence");
    if (tail.size() > 12) {
      const auto kind = static_cast<unsigned char>(tail[12]);
      if (kind > 2 || (sequence == 0 ? kind != 0 : kind == 0))
        return failure(JournalErrorCode::Corrupt, "Invalid Frame lifecycle");
    }
    if (tail.size() > 13) {
      const auto available_length =
          static_cast<unsigned>(std::min<std::size_t>(4, tail.size() - 13));
      const auto partial_length = read_integer(tail, 13, available_length);
      if (partial_length > max_information || (tail[12] == 2 && partial_length))
        return failure(JournalErrorCode::Corrupt, "Invalid partial Frame length");
    }
    if (tail.size() >= 17) {
      const auto length = read_integer(tail, 13, 4);
      if (length > max_information || (tail[12] == 2 && length))
        return failure(JournalErrorCode::Corrupt, "Invalid Frame length");
      const auto hash = digest(tail.substr(0, 17));
      const auto available = std::min<std::size_t>(32, tail.size() - 17);
      if (tail.substr(17, available) != std::string_view(hash).substr(0, available))
        return failure(JournalErrorCode::Corrupt, "Frame header integrity failure");
      if (tail.size() >= frame_header_bytes + length) {
        const auto body = tail.substr(0, frame_header_bytes + length);
        const auto payload_hash = digest(body);
        const auto available_hash = std::min<std::size_t>(32, tail.size() - body.size());
        if (tail.substr(body.size(), available_hash) !=
            std::string_view(payload_hash).substr(0, available_hash))
          return failure(JournalErrorCode::Corrupt, "Frame integrity failure");
      }
      if (tail.size() >= frame_overhead + length) {
        auto kind = static_cast<EventKind>(tail[12]);
        result.history.events.push_back({std::string(id), sequence, kind,
                                         sequence == 0 ? key : std::string{},
                                         std::string(tail.substr(frame_header_bytes, length))});
        result.history.closed = kind == EventKind::Close;
        result.boundary += frame_overhead + length;
        continue;
      }
    }
    if (sequence == 0) return failure(JournalErrorCode::Incomplete, "No complete Open Event");
    result.incomplete_tail = true;
    return result;
  }
  if (result.history.events.empty()) return failure(JournalErrorCode::Incomplete, "No Open Event");
  return result;
}
} // namespace folio::codec::journal
