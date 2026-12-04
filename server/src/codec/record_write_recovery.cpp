#include "codec/record_write_recovery.hpp"
#include <folio/io/path.hpp>
#include <sodium.h>
#include <set>
#include <charconv>
namespace folio::codec::record_write_recovery {
namespace {
Error invalid() {
  return {core::storage::codec::CodecErrorCode::InvalidField, "record-write",
          "Invalid Record write context"};
}
std::string hex(const application::Revision& revision) {
  char encoded[65];
  sodium_bin2hex(encoded, sizeof(encoded), revision.fingerprint.data(),
                 revision.fingerprint.size());
  return encoded;
}
std::optional<application::Revision> revision(std::string_view bytes) {
  application::Revision value{};
  std::size_t count = 0;
  if (bytes.size() != 64 ||
      sodium_hex2bin(value.fingerprint.data(), value.fingerprint.size(), bytes.data(), bytes.size(),
                     nullptr, &count, nullptr) ||
      count != 32 || hex(value) != bytes)
    return {};
  return value;
}
} // namespace
std::string_view dispatch_key(const Information& info) {
  return info.directory ? directory_create_key : info.base ? save_key : create_key;
}
core::Result<std::string, Error> encode(const Information& info) {
  if (info.type != core::RecordType::Log && info.type != core::RecordType::Document &&
      info.type != core::RecordType::Todo)
    return invalid();
  toml::table table{{"version", 1},
                    {"id", info.id.to_string()},
                    {"type", info.type == core::RecordType::Log        ? "log"
                             : info.type == core::RecordType::Document ? "document"
                                                                       : "todo"},
                    {"path", info.path.generic_string()},
                    {"base", info.base ? hex(*info.base) : ""},
                    {"intended", hex(info.intended)},
                    {"owner", info.owner ? info.owner->to_string() : ""},
                    {"artifact", info.artifact.to_string()}};
  if (info.directory) table.insert("directory", true);
  auto encoded = core::storage::codec::serialize_toml(table);
  if (auto* error = std::get_if<Error>(&encoded)) return *error;
  auto checked = decode(std::get<std::string>(encoded));
  if (auto* error = std::get_if<Error>(&checked)) return *error;
  return std::get<std::string>(encoded);
}
core::Result<Information, Error> decode(std::string_view bytes) {
  if (bytes.size() > 64 * 1024) return invalid();
  auto parsed = core::storage::codec::parse_toml(bytes);
  if (auto* error = std::get_if<Error>(&parsed)) return *error;
  const auto& table = std::get<toml::table>(parsed);
  std::set<std::string_view> fields{"version", "id",       "type",  "path",
                                    "base",    "intended", "owner", "artifact"};
  const bool directory = table["directory"].value<bool>().value_or(false);
  if (directory) fields.insert("directory");
  if (table.size() != fields.size() || table["version"].value<int>() != 1) return invalid();
  for (const auto& [key, node] : table)
    if (!fields.contains(key.str())) return invalid();
  auto id = table["id"].value<std::string>(), path = table["path"].value<std::string>(),
       base = table["base"].value<std::string>(), intended = table["intended"].value<std::string>(),
       owner = table["owner"].value<std::string>(),
       artifact = table["artifact"].value<std::string>();
  const auto type = table["type"].value<std::string>();
  if (!id || !path || !base || !intended || !owner || !artifact || !type) return invalid();
  auto identity = core::Id::parse(*id), allocation = core::Id::parse(*artifact);
  auto target = revision(*intended);
  if (!identity || !allocation || !target) return invalid();
  if (*type != "log" && *type != "document" && *type != "todo") return invalid();
  const auto kind = *type == "log"        ? core::RecordType::Log
                    : *type == "document" ? core::RecordType::Document
                                          : core::RecordType::Todo;
  std::filesystem::path locator(*path);
  if (locator.empty() || locator.is_absolute() || io::has_nul(locator) ||
      locator != locator.lexically_normal())
    return invalid();
  for (const auto& component : locator)
    if (component == "." || component == "..") return invalid();
  std::optional<application::Revision> original;
  std::optional<core::Id> parent;
  if (!base->empty()) {
    original = revision(*base);
    if (!original) return invalid();
  }
  if (!owner->empty()) {
    parent = core::Id::parse(*owner);
    if (!parent) return invalid();
  }
  if (directory && (kind == core::RecordType::Log || original || parent ||
                    locator != std::filesystem::path(
                                   kind == core::RecordType::Document ? "documents" : "todos") /
                                   identity->to_string() / ".folio-dir.toml"))
    return invalid();
  return Information{*identity, kind, locator, original, *target, parent, *allocation, directory};
}
core::Result<std::string, Error> encode_envelope(const Information& info, std::string_view bytes) {
  auto context = encode(info);
  if (auto* error = std::get_if<Error>(&context)) return *error;
  const auto module = info.directory                            ? "directory"
                      : info.type == core::RecordType::Log      ? "logs"
                      : info.type == core::RecordType::Document ? "documents"
                                                                : "todos";
  if (application::entry_revision(module, bytes) != info.intended) return invalid();
  const auto& encoded = std::get<std::string>(context);
  const auto prefix = std::string("FOLIO-RECORD-WRITE-1\n") + std::to_string(encoded.size()) + "\n";
  const auto body = encoded + std::string(bytes);
  return prefix + hex(application::entry_revision("record-write-envelope", prefix + body)) + "\n" +
         body;
}
core::Result<Envelope, Error> decode_envelope(std::string_view bytes) {
  constexpr std::string_view magic = "FOLIO-RECORD-WRITE-1\n";
  if (!bytes.starts_with(magic)) return invalid();
  auto end = bytes.find('\n', magic.size());
  if (end == std::string_view::npos || end - magic.size() > 6) return invalid();
  std::size_t count = 0;
  auto number = bytes.substr(magic.size(), end - magic.size());
  auto parsed = std::from_chars(number.data(), number.data() + number.size(), count);
  if (parsed.ec != std::errc{} || parsed.ptr != number.data() + number.size() ||
      count > 64 * 1024 || count == 0 || std::to_string(count) != number ||
      bytes.size() < end + 66 + count || bytes[end + 65] != '\n')
    return invalid();
  const auto body = bytes.substr(end + 66);
  if (hex(application::entry_revision("record-write-envelope",
                                      std::string(bytes.substr(0, end + 1)) + std::string(body))) !=
      bytes.substr(end + 1, 64))
    return invalid();
  auto decoded = decode(body.substr(0, count));
  if (auto* error = std::get_if<Error>(&decoded)) return *error;
  auto info = std::get<Information>(std::move(decoded));
  const auto module = info.directory                            ? "directory"
                      : info.type == core::RecordType::Log      ? "logs"
                      : info.type == core::RecordType::Document ? "documents"
                                                                : "todos";
  if (application::entry_revision(module, body.substr(count)) != info.intended) return invalid();
  return Envelope{std::move(info), std::string(body.substr(count))};
}

} // namespace folio::codec::record_write_recovery
