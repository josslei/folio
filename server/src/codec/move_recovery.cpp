#include "codec/move_recovery.hpp"
#include <folio/io/path.hpp>
#include <sodium.h>
#include <set>

namespace folio::codec::move_recovery {
namespace {
namespace native = core::storage::codec;
Error invalid(std::string message) {
  return {native::CodecErrorCode::InvalidField, "move", std::move(message)};
}
std::string hex(const application::Revision& revision) {
  char encoded[65];
  sodium_bin2hex(encoded, sizeof(encoded), revision.fingerprint.data(),
                 revision.fingerprint.size());
  return encoded;
}
std::optional<application::Revision> revision(std::string_view text) {
  application::Revision value{};
  std::size_t count = 0;
  if (text.size() != 64 ||
      sodium_hex2bin(value.fingerprint.data(), value.fingerprint.size(), text.data(), text.size(),
                     nullptr, &count, nullptr) != 0 ||
      count != 32 || hex(value) != text)
    return {};
  return value;
}
bool safe(const std::filesystem::path& path) {
  if (path.empty() || path.is_absolute() || io::has_nul(path) || path != path.lexically_normal())
    return false;
  for (const auto& component : path)
    if (component == "." || component == "..") return false;
  return true;
}
} // namespace
core::Result<std::string, Error> encode(const Information& info) {
  if (info.modified.timezone.empty()) return invalid("Empty Modification Context timezone");
  try {
    toml::table table{{"version", 1},
                      {"id", info.id.to_string()},
                      {"type", info.type == core::RecordType::Document ? "document" : "todo"},
                      {"source", info.source ? info.source->to_string() : ""},
                      {"destination", info.destination ? info.destination->to_string() : ""},
                      {"source_path", info.source_path.generic_string()},
                      {"destination_path", info.destination_path.generic_string()},
                      {"source_revision", hex(info.source_revision)},
                      {"destination_revision", hex(info.destination_revision)},
                      {"modified", native::to_toml(info.modified)},
                      {"expected", info.expected ? hex(*info.expected) : ""},
                      {"staging_identity", info.staging_identity.to_string()},
                      {"owner", info.owner ? info.owner->to_string() : ""}};
    if (info.type != core::RecordType::Document && info.type != core::RecordType::Todo)
      return invalid("Invalid Move type");
    auto encoded = native::serialize_toml(table);
    if (auto* error = std::get_if<Error>(&encoded)) return *error;
    const auto& bytes = std::get<std::string>(encoded);
    auto checked = decode(bytes);
    if (auto* error = std::get_if<Error>(&checked)) return *error;
    return bytes;
  } catch (const std::invalid_argument& error) {
    return invalid(error.what());
  }
}
core::Result<Information, Error> decode(std::string_view bytes) {
  if (bytes.size() > max_bytes) return invalid("Move payload exceeds its representation bound");
  auto parsed = native::parse_toml(bytes);
  if (auto* error = std::get_if<Error>(&parsed)) return *error;
  const auto& table = std::get<toml::table>(parsed);
  const std::set<std::string_view> fields{"version",
                                          "id",
                                          "type",
                                          "source",
                                          "destination",
                                          "source_path",
                                          "destination_path",
                                          "source_revision",
                                          "destination_revision",
                                          "modified",
                                          "expected",
                                          "staging_identity",
                                          "owner"};
  if (table.size() != fields.size()) return invalid("Incomplete or extended Move payload");
  for (const auto& [name, value] : table) {
    (void)value;
    if (!fields.contains(name.str())) return invalid("Unsupported Move payload field");
  }
  if (table["version"].value<std::int64_t>() != 1)
    return Error{native::CodecErrorCode::UnsupportedSchemaVersion, "move.version",
                 "Unsupported Move version"};
  auto text = [&](std::string_view field) { return table[field].value<std::string>(); };
  auto id_text = text("id"), type_text = text("type"), source_text = text("source"),
       target_text = text("destination"), source_path = text("source_path"),
       target_path = text("destination_path"), source_hash = text("source_revision"),
       target_hash = text("destination_revision"), expected_text = text("expected"),
       stage_text = text("staging_identity"), owner_text = text("owner");
  if (!id_text || !type_text || !source_text || !target_text || !source_path || !target_path ||
      !source_hash || !target_hash || !expected_text || !stage_text || !owner_text ||
      !table["modified"].node())
    return invalid("Missing or mistyped Move context");
  auto canonical_id = [](const std::string& text) -> std::optional<core::Id> {
    auto id = core::Id::parse(text);
    return id && id->to_string() == text ? id : std::nullopt;
  };
  auto id = canonical_id(*id_text), stage = canonical_id(*stage_text),
       owner = canonical_id(*owner_text);
  auto source = canonical_id(*source_text), target = canonical_id(*target_text);
  auto base = revision(*source_hash), destination = revision(*target_hash);
  auto expected = revision(*expected_text);
  if (!id || !stage || (!owner_text->empty() && !owner) || (!source_text->empty() && !source) ||
      (!target_text->empty() && !target) || source == target || !base || !destination ||
      (!expected_text->empty() && !expected) || (expected && *expected != *base) ||
      (*type_text != "document" && *type_text != "todo"))
    return invalid("Invalid Move authorization/context");
  const auto* modified_table = table["modified"].as_table();
  if (!modified_table) return invalid("Invalid Modification Context");
  for (const auto& [name, value] : *modified_table) {
    (void)value;
    if (name.str() != "timestamp" && name.str() != "timezone" && name.str() != "location")
      return invalid("Unsupported Modification Context field");
  }
  auto modified = native::timestamp_context_from_toml(*modified_table);
  if (auto* error = std::get_if<Error>(&modified)) return *error;
  std::filesystem::path from{*source_path}, to{*target_path};
  if (!safe(from) || !safe(to) || from.filename() != to.filename())
    return invalid("Unsafe Move locator");
  auto placement_path = [&](const std::optional<core::Id>& directory) {
    std::filesystem::path path{*type_text == "document" ? "documents" : "todos"};
    if (directory) path /= directory->to_string();
    return path / from.filename();
  };
  if (from != placement_path(source) || to != placement_path(target) ||
      from.extension() != (*type_text == "document" ? ".md" : ".toml") ||
      from.filename() == ".folio-dir.toml")
    return invalid("Move locators disagree with logical placement");
  return Information{*id,
                     *type_text == "document" ? core::RecordType::Document : core::RecordType::Todo,
                     source,
                     target,
                     std::move(from),
                     std::move(to),
                     *base,
                     *destination,
                     std::get<core::TimestampContext>(std::move(modified)),
                     expected,
                     *stage,
                     owner};
}
} // namespace folio::codec::move_recovery
