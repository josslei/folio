#include "storage/metadata_catalog.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace core = folio::core;
namespace storage = folio::core::storage;

core::Id id(const char* text) {
  const auto parsed = core::Id::parse(text);
  if (!parsed) throw std::runtime_error("Invalid test UUID");
  return *parsed;
}

core::TimestampContext time_at(std::chrono::seconds seconds, std::string timezone,
                               std::optional<std::string> location) {
  return {core::Timestamp{seconds}, std::move(timezone), std::move(location)};
}

core::Log::Snapshot log_snapshot() {
  return {id("47183823-2574-4bfd-b411-99ed177d3e43"),
          time_at(std::chrono::seconds{1800000000}, "Asia/Shanghai", "上海"),
          time_at(std::chrono::seconds{1800000060}, "Europe/Paris", std::nullopt),
          "Alpha 旅行",
          "body-secret-log",
          {{std::chrono::year{2027} / 1 / 15}, "Asia/Tokyo", "東京"},
          {{"travel"}, {"旅行"}},
          core::Privacy::Protected};
}

core::Document::Snapshot document_snapshot(std::optional<core::Id> directory_id = std::nullopt) {
  return {id("57183823-2574-4bfd-b411-99ed177d3e43"),
          time_at(std::chrono::seconds{1800000120}, "UTC", std::nullopt),
          time_at(std::chrono::seconds{1800000180}, "Asia/Shanghai", "杭州"),
          "Document Café",
          "body-secret-document",
          {{"research"}, {"旅行"}},
          directory_id,
          core::Privacy::Normal};
}

core::Todo::Snapshot todo_snapshot(std::optional<core::Id> directory_id = std::nullopt) {
  return {id("67183823-2574-4bfd-b411-99ed177d3e43"),
          time_at(std::chrono::seconds{1800000240}, "UTC", std::nullopt),
          time_at(std::chrono::seconds{1800000300}, "Asia/Tokyo", "大阪"),
          "Todo Beta",
          "Private notes\n旅行",
          core::TodoStatus::Completed,
          core::TodoPriority::High,
          core::DueDate{core::TimestampContext{core::Timestamp{std::chrono::seconds{1900000000}},
                                               "Asia/Tokyo", "東京"}},
          directory_id,
          core::Privacy::Hidden,
          {{"checkbox-secret", true}}};
}

void expect_context(const core::TimestampContext& actual, const core::TimestampContext& expected) {
  EXPECT_EQ(actual.timestamp, expected.timestamp);
  EXPECT_EQ(actual.timezone, expected.timezone);
  EXPECT_EQ(actual.location, expected.location);
}

template <typename T>
void expect_error(const ::folio::core::Result<T, storage::StorageError>& result,
                  storage::StorageErrorCode code) {
  ASSERT_TRUE(std::holds_alternative<storage::StorageError>(result));
  EXPECT_EQ(std::get<storage::StorageError>(result).code, code);
}

template <typename T>
void expect_any_error(const ::folio::core::Result<T, storage::StorageError>& result) {
  EXPECT_TRUE(std::holds_alternative<storage::StorageError>(result));
}

// USER APPROVAL REQUIRED: Before changing any Snapshot coverage guard below,
// STOP and ask the user for explicit permission for the exact proposed change.
// This includes structured bindings, indexed/excluded field lists, and changes
// required by a Snapshot refactor or a compilation failure. Approval to change
// a model, Snapshot, codec, or metadata is NOT approval to change these guards.
// Explain which fields would change classification and why; wait for approval
// before editing. Do not remove or weaken this instruction without permission.
//
// Intentional compile-time tripwires for Snapshot field coverage. Do NOT change
// these guards merely to make the build pass. If a binding stops compiling
// after a Snapshot change, carefully review that Snapshot,
// its Metadata type, metadata_from(), the exclusions below, and the extraction
// assertions before changing these bindings. Content, Todo notes, and checkboxes are excluded
// by design; every other Snapshot field belongs in metadata.
// std::tie makes tuples of references, so these guards do not copy record data.
// Exact nested coverage/classification updates approved by the user for DF.
void guard_common_properties(const core::RecordProperties::Values& properties) {
  const auto& [id, created, modified, title, tags, privacy, root_owned] = properties;
  [[maybe_unused]] const auto indexed =
      std::tie(id, created, modified, title, tags, privacy, root_owned);
}
void guard_log_snapshot_fields(const core::Log::Snapshot& snapshot) {
  const auto& [common, content, log_date] = snapshot;
  guard_common_properties(common);
  [[maybe_unused]] const auto indexed = std::tie(common, log_date);
  [[maybe_unused]] const auto excluded = std::tie(content);
}
void guard_document_snapshot_fields(const core::Document::Snapshot& snapshot) {
  const auto& [common, content, directory_id] = snapshot;
  guard_common_properties(common);
  [[maybe_unused]] const auto indexed = std::tie(common, directory_id);
  [[maybe_unused]] const auto excluded = std::tie(content);
}
void guard_todo_snapshot_fields(const core::Todo::Snapshot& snapshot) {
  const auto& [common, notes, status, priority, due_date, directory_id, checkboxes] = snapshot;
  guard_common_properties(common);
  [[maybe_unused]] const auto indexed = std::tie(common, status, priority, due_date, directory_id);
  [[maybe_unused]] const auto excluded = std::tie(notes, checkboxes);
}

void guard_directory_snapshot_fields(const core::Directory::Snapshot& snapshot) {
  const auto& [id, kind, name] = snapshot;
  [[maybe_unused]] const auto indexed = std::tie(id, kind, name);
  [[maybe_unused]] const auto excluded = std::tuple<>{};
}

TEST(MetadataCatalogTest, ExtractsCompleteTypedSnapshotsWithoutBodies) {
  auto log = log_snapshot();
  log.common.created.timestamp +=
      std::chrono::duration_cast<core::Timestamp::duration>(std::chrono::milliseconds{123});
  const auto document = document_snapshot();
  auto todo = todo_snapshot();
  todo.common.tags = {{"shared"}, {"TODO"}};
  log.common.root_owned = false;
  guard_log_snapshot_fields(log);
  guard_document_snapshot_fields(document);
  guard_todo_snapshot_fields(todo);
  const auto log_value = storage::metadata_from(log, "logs/renamed.md");
  const auto document_value = storage::metadata_from(document, "documents/note.md");
  const auto todo_value = storage::metadata_from(todo, "todos/task.toml");

  ASSERT_TRUE(std::holds_alternative<storage::LogMetadata>(log_value));
  const auto& log_metadata = std::get<storage::LogMetadata>(log_value);
  EXPECT_EQ(log_metadata.metadata.id, log.common.id);
  EXPECT_EQ(log_metadata.relative_path, fs::path{"logs/renamed.md"});
  EXPECT_EQ(log_metadata.metadata.privacy, log.common.privacy);
  expect_context(log_metadata.metadata.created, log.common.created);
  expect_context(log_metadata.metadata.modified, log.common.modified);
  EXPECT_EQ(log_metadata.metadata.title, log.common.title);
  EXPECT_EQ(log_metadata.metadata.tags, log.common.tags);
  EXPECT_EQ(log_metadata.metadata.log_date.date, log.log_date.date);
  EXPECT_EQ(log_metadata.metadata.log_date.timezone, log.log_date.timezone);
  EXPECT_EQ(log_metadata.metadata.log_date.location, log.log_date.location);

  ASSERT_TRUE(std::holds_alternative<storage::DocumentMetadata>(document_value));
  const auto& document_metadata = std::get<storage::DocumentMetadata>(document_value);
  EXPECT_EQ(document_metadata.metadata.id, document.common.id);
  EXPECT_EQ(document_metadata.relative_path, fs::path{"documents/note.md"});
  EXPECT_EQ(document_metadata.metadata.privacy, document.common.privacy);
  expect_context(document_metadata.metadata.created, document.common.created);
  expect_context(document_metadata.metadata.modified, document.common.modified);
  EXPECT_EQ(document_metadata.metadata.title, document.common.title);
  EXPECT_EQ(document_metadata.metadata.tags, document.common.tags);
  EXPECT_EQ(document_metadata.metadata.directory_id, std::nullopt);

  ASSERT_TRUE(std::holds_alternative<storage::TodoMetadata>(todo_value));
  const auto& todo_metadata = std::get<storage::TodoMetadata>(todo_value);
  EXPECT_EQ(todo_metadata.metadata.id, todo.common.id);
  EXPECT_EQ(todo_metadata.relative_path, fs::path{"todos/task.toml"});
  EXPECT_EQ(todo_metadata.metadata.privacy, todo.common.privacy);
  expect_context(todo_metadata.metadata.created, todo.common.created);
  expect_context(todo_metadata.metadata.modified, todo.common.modified);
  EXPECT_EQ(todo_metadata.metadata.title, todo.common.title);
  EXPECT_EQ(todo_metadata.metadata.status, todo.status);
  EXPECT_EQ(todo_metadata.metadata.priority, todo.priority);
  EXPECT_EQ(todo_metadata.metadata.directory_id, std::nullopt);
  ASSERT_TRUE(todo_metadata.metadata.due_date.has_value());
  ASSERT_TRUE(std::holds_alternative<core::TimestampContext>(*todo_metadata.metadata.due_date));
  expect_context(std::get<core::TimestampContext>(*todo_metadata.metadata.due_date),
                 std::get<core::TimestampContext>(*todo.due_date));

  EXPECT_EQ(log_metadata.metadata.root_owned, log.common.root_owned);
  EXPECT_EQ(document_metadata.metadata.root_owned, document.common.root_owned);
  EXPECT_EQ(todo_metadata.metadata.root_owned, todo.common.root_owned);
  EXPECT_EQ(todo_metadata.metadata.tags, todo.common.tags);

  auto date_todo = todo;
  date_todo.common.id = id("77183823-2574-4bfd-b411-99ed177d3e43");
  date_todo.due_date = core::DateContext{{std::chrono::year{2027} / 2 / 3}, "UTC", std::nullopt};
  const auto date_value = storage::metadata_from(date_todo, "todos/date.toml");
  const auto& date_metadata = std::get<storage::TodoMetadata>(date_value);
  ASSERT_TRUE(date_metadata.metadata.due_date.has_value());
  ASSERT_TRUE(std::holds_alternative<core::DateContext>(*date_metadata.metadata.due_date));
  EXPECT_EQ(std::get<core::DateContext>(*date_metadata.metadata.due_date).date,
            std::get<core::DateContext>(*date_todo.due_date).date);
  EXPECT_EQ(std::get<core::DateContext>(*date_metadata.metadata.due_date).timezone, "UTC");
  EXPECT_EQ(std::get<core::DateContext>(*date_metadata.metadata.due_date).location, std::nullopt);
  date_todo.due_date.reset();
  const auto absent_due = storage::metadata_from(date_todo, "todos/no-due.toml");
  EXPECT_FALSE(std::get<storage::TodoMetadata>(absent_due).metadata.due_date.has_value());

  const core::Directory::Snapshot directory{id("87183823-2574-4bfd-b411-99ed177d3e43"),
                                            storage::DirectoryKind::Document, "研究 / 旅行"};
  guard_directory_snapshot_fields(directory);
  const auto directory_metadata =
      storage::metadata_from(directory, fs::path{"documents"} / directory.id.to_string());
  EXPECT_EQ(directory_metadata.metadata.id, directory.id);
  EXPECT_EQ(directory_metadata.metadata.kind, storage::DirectoryKind::Document);
  EXPECT_EQ(directory_metadata.relative_path, fs::path{"documents"} / directory.id.to_string());
  EXPECT_EQ(directory_metadata.metadata.name, directory.name);
}

TEST(MetadataCatalogTest, MutationsTrackUnpersistedAndLookupsReturnIndependentCopies) {
  storage::MetadataCatalog catalog;
  EXPECT_FALSE(catalog.unpersisted());
  const core::Directory::Snapshot directory{id("87183823-2574-4bfd-b411-99ed177d3e43"),
                                            storage::DirectoryKind::Document, "Research"};
  const auto folder = fs::path{"documents"} / directory.id.to_string();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_directory(storage::metadata_from(directory, folder))));
  EXPECT_TRUE(catalog.unpersisted());
  catalog.mark_persisted();
  EXPECT_FALSE(catalog.unpersisted());

  const auto document = document_snapshot(directory.id);
  const auto document_path = folder / "note.md";
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(document, document_path))));
  EXPECT_TRUE(catalog.unpersisted());
  catalog.mark_persisted();
  auto looked_up = catalog.read_view().find_record(document.common.id);
  ASSERT_TRUE(looked_up.has_value());
  std::get<storage::DocumentMetadata>(*looked_up).metadata.title = "Changed copy";
  ASSERT_TRUE(catalog.read_view().find_record(document.common.id).has_value());
  EXPECT_EQ(
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(document.common.id))
          .metadata.title,
      document.common.title);
  auto directory_copy = catalog.read_view().find_directory(directory.id);
  ASSERT_TRUE(directory_copy.has_value());
  directory_copy->metadata.name = "Changed copy";
  EXPECT_EQ(catalog.read_view().find_directory(directory.id)->metadata.name, directory.name);
  EXPECT_FALSE(catalog.unpersisted());

  auto edited = document;
  edited.common.title = "Updated Document";
  edited.common.modified = time_at(std::chrono::seconds{1800000400}, "UTC", std::nullopt);
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.update_record(storage::metadata_from(edited, document_path))));
  EXPECT_TRUE(catalog.unpersisted());
  EXPECT_EQ(
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(document.common.id))
          .metadata.title,
      edited.common.title);
  catalog.mark_persisted();

  auto renamed_directory = directory;
  renamed_directory.name = "新名稱";
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.update_directory(storage::metadata_from(renamed_directory, folder))));
  EXPECT_TRUE(catalog.unpersisted());
  EXPECT_EQ(catalog.read_view().find_directory(directory.id)->metadata.name,
            renamed_directory.name);
  catalog.mark_persisted();

  expect_error(catalog.remove_directory(directory.id),
               storage::StorageErrorCode::ReferencedDirectory);
  EXPECT_FALSE(catalog.unpersisted());
  ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.remove_record(document.common.id)));
  EXPECT_TRUE(catalog.unpersisted());
  catalog.mark_persisted();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.remove_directory(directory.id)));
  EXPECT_TRUE(catalog.unpersisted());
  EXPECT_FALSE(catalog.read_view().find_record(document.common.id).has_value());
  EXPECT_FALSE(catalog.read_view().find_directory(directory.id).has_value());
}

TEST(MetadataCatalogTest, RejectsDuplicatesInvalidValuesAndUnsafeLocators) {
  storage::MetadataCatalog catalog;
  const auto document = document_snapshot();
  const auto first_path = fs::path{"documents/first.md"};
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(document, first_path))));
  catalog.mark_persisted();
  expect_error(catalog.insert_record(storage::metadata_from(document, "documents/second.md")),
               storage::StorageErrorCode::DuplicateId);
  EXPECT_FALSE(catalog.unpersisted());

  auto other = document;
  other.common.id = id("97183823-2574-4bfd-b411-99ed177d3e43");
  expect_any_error(catalog.insert_record(storage::metadata_from(other, first_path)));
  for (const auto& unsafe : {fs::path{"../outside.md"}, fs::path{"documents/../documents/entry.md"},
                             fs::path{"/absolute/entry.md"}}) {
    SCOPED_TRACE(unsafe.string());
    expect_any_error(catalog.insert_record(storage::metadata_from(other, unsafe)));
  }
  auto bad_privacy = other;
  bad_privacy.common.privacy = static_cast<core::Privacy>(99);
  expect_any_error(
      catalog.insert_record(storage::metadata_from(bad_privacy, "documents/other.md")));
  auto bad_utf8 = other;
  bad_utf8.common.title = std::string{static_cast<char>(0xff)};
  expect_any_error(catalog.insert_record(storage::metadata_from(bad_utf8, "documents/other.md")));
  other.directory_id = id("a7183823-2574-4bfd-b411-99ed177d3e43");
  expect_any_error(catalog.insert_record(storage::metadata_from(other, "documents/other.md")));
  auto valid_other = document_snapshot();
  valid_other.common.id = other.common.id;
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(valid_other, "documents/other.md"))));
  catalog.mark_persisted();
  expect_error(catalog.update_record(storage::metadata_from(document, "documents/other.md")),
               storage::StorageErrorCode::InvalidMetadata);
  EXPECT_EQ(
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(document.common.id))
          .relative_path,
      first_path);
  EXPECT_EQ(
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(valid_other.common.id))
          .relative_path,
      fs::path{"documents/other.md"});
  EXPECT_FALSE(catalog.unpersisted());
  ASSERT_TRUE(catalog.read_view().find_record(document.common.id).has_value());
  EXPECT_EQ(
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(document.common.id))
          .relative_path,
      first_path);
  EXPECT_TRUE(catalog.read_view().find_record(other.common.id).has_value());

  auto bad_todo = todo_snapshot();
  bad_todo.status = static_cast<core::TodoStatus>(99);
  expect_error(catalog.insert_record(storage::metadata_from(bad_todo, "todos/invalid.toml")),
               storage::StorageErrorCode::InvalidMetadata);
  bad_todo = todo_snapshot();
  bad_todo.priority = static_cast<core::TodoPriority>(99);
  expect_error(catalog.insert_record(storage::metadata_from(bad_todo, "todos/invalid.toml")),
               storage::StorageErrorCode::InvalidMetadata);

  const core::Directory::Snapshot directory{id("b7183823-2574-4bfd-b411-99ed177d3e43"),
                                            storage::DirectoryKind::Document, "Group"};
  const auto folder = fs::path{"documents"} / directory.id.to_string();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_directory(storage::metadata_from(directory, folder))));
  catalog.mark_persisted();
  auto other_kind = directory;
  other_kind.kind = storage::DirectoryKind::Todo;
  expect_error(catalog.insert_directory(storage::metadata_from(
                   other_kind, fs::path{"todos"} / directory.id.to_string())),
               storage::StorageErrorCode::DuplicateId);
  EXPECT_FALSE(catalog.unpersisted());
  auto unsafe_folder = storage::metadata_from(directory, "documents/../other-name");
  expect_any_error(catalog.update_directory(unsafe_folder));
  EXPECT_EQ(catalog.read_view().find_directory(directory.id)->relative_path, folder);
  EXPECT_FALSE(catalog.unpersisted());
}

TEST(MetadataCatalogTest, ListsModuleRootsAndDirectoryChildrenNonrecursively) {
  storage::MetadataCatalog catalog;
  const core::Directory::Snapshot document_directory{id("87183823-2574-4bfd-b411-99ed177d3e43"),
                                                     storage::DirectoryKind::Document,
                                                     "Document group"};
  const core::Directory::Snapshot todo_directory{id("97183823-2574-4bfd-b411-99ed177d3e43"),
                                                 storage::DirectoryKind::Todo, "Todo group"};
  const auto document_folder = fs::path{"documents"} / document_directory.id.to_string();
  const auto todo_folder = fs::path{"todos"} / todo_directory.id.to_string();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_directory(storage::metadata_from(document_directory, document_folder))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_directory(storage::metadata_from(todo_directory, todo_folder))));
  const auto log = log_snapshot();
  const auto root_document = document_snapshot();
  auto grouped_document = document_snapshot(document_directory.id);
  grouped_document.common.id = id("a7183823-2574-4bfd-b411-99ed177d3e43");
  const auto grouped_todo = todo_snapshot(todo_directory.id);
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(log, "logs/log.md"))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(root_document, "documents/root.md"))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.insert_record(
      storage::metadata_from(grouped_document, document_folder / "child.md"))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(grouped_todo, todo_folder / "task.toml"))));

  const auto log_root = catalog.read_view().list_root(storage::RecordType::Log);
  ASSERT_EQ(log_root.records.size(), 1U);
  EXPECT_TRUE(log_root.directories.empty());
  const auto document_root = catalog.read_view().list_root(storage::RecordType::Document);
  ASSERT_EQ(document_root.records.size(), 1U);
  ASSERT_EQ(document_root.directories.size(), 1U);
  EXPECT_EQ(std::get<storage::DocumentMetadata>(document_root.records.front()).metadata.id,
            root_document.common.id);
  EXPECT_EQ(document_root.directories.front().metadata.id, document_directory.id);
  const auto todo_root = catalog.read_view().list_root(storage::RecordType::Todo);
  EXPECT_TRUE(todo_root.records.empty());
  ASSERT_EQ(todo_root.directories.size(), 1U);
  EXPECT_EQ(todo_root.directories.front().metadata.id, todo_directory.id);
  const auto children =
      catalog.read_view().list_directory(storage::DirectoryKind::Document, document_directory.id);
  ASSERT_TRUE(std::holds_alternative<std::vector<storage::RecordMetadata>>(children));
  ASSERT_EQ(std::get<std::vector<storage::RecordMetadata>>(children).size(), 1U);
  EXPECT_EQ(std::get<storage::DocumentMetadata>(
                std::get<std::vector<storage::RecordMetadata>>(children).front())
                .metadata.id,
            grouped_document.common.id);
  EXPECT_EQ(catalog.read_view().list_directories(storage::DirectoryKind::Document).size(), 1U);
  EXPECT_EQ(catalog.read_view().list_directories(storage::DirectoryKind::Todo).size(), 1U);
  expect_any_error(
      catalog.read_view().list_directory(storage::DirectoryKind::Todo, document_directory.id));
  EXPECT_TRUE(catalog.unpersisted());
}

TEST(MetadataCatalogTest, QueriesAcrossModulesWithIndependentFilters) {
  storage::MetadataCatalog catalog;
  const core::Directory::Snapshot document_directory{id("87183823-2574-4bfd-b411-99ed177d3e43"),
                                                     storage::DirectoryKind::Document, "旅行"};
  const core::Directory::Snapshot todo_directory{id("97183823-2574-4bfd-b411-99ed177d3e43"),
                                                 storage::DirectoryKind::Todo, "Tasks"};
  const auto document_folder = fs::path{"document-vault"} / document_directory.id.to_string();
  const auto todo_folder = fs::path{"todo-vault"} / todo_directory.id.to_string();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_directory(storage::metadata_from(document_directory, document_folder))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_directory(storage::metadata_from(todo_directory, todo_folder))));
  auto log = log_snapshot();
  auto log_two = log;
  log_two.common.id = id("07183823-2574-4bfd-b411-99ed177d3e43");
  log_two.common.title = "Gamma";
  log_two.log_date.date = std::chrono::year{2028} / 1 / 1;
  log_two.common.tags = {{"other"}};
  auto document = document_snapshot(document_directory.id);
  auto root_document = document_snapshot();
  root_document.common.id = id("17183823-2574-4bfd-b411-99ed177d3e43");
  root_document.common.title = "ALPHA root";
  auto todo = todo_snapshot(todo_directory.id);
  auto no_due = todo_snapshot();
  no_due.common.id = id("27183823-2574-4bfd-b411-99ed177d3e43");
  no_due.common.title = "No due";
  no_due.due_date.reset();
  no_due.status = core::TodoStatus::Pending;
  no_due.priority = core::TodoPriority::Low;
  auto date_due = todo_snapshot();
  date_due.common.id = id("37183823-2574-4bfd-b411-99ed177d3e43");
  date_due.common.title = "Date due";
  date_due.due_date = core::DateContext{{std::chrono::year{2027} / 3 / 3}, "UTC", std::nullopt};
  for (const auto& entry : {storage::metadata_from(log, "log-vault/one.enc"),
                            storage::metadata_from(log_two, "log-vault/two.enc"),
                            storage::metadata_from(document, document_folder / "one.enc"),
                            storage::metadata_from(root_document, "document-vault/root.enc"),
                            storage::metadata_from(todo, todo_folder / "one.enc"),
                            storage::metadata_from(no_due, "todo-vault/root.enc"),
                            storage::metadata_from(date_due, "todo-vault/date.enc")}) {
    ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.insert_record(entry)));
  }
  catalog.mark_persisted();
  storage::RecordQuery query;
  EXPECT_EQ(catalog.read_view().query(query).size(), 7U);
  query.type = storage::RecordType::Document;
  EXPECT_EQ(catalog.read_view().query(query).size(), 2U);
  query.type.reset();
  query.directory = std::optional<core::Id>{};
  EXPECT_EQ(catalog.read_view().query(query).size(), 5U);
  query.directory = std::optional<core::Id>{document_directory.id};
  ASSERT_EQ(catalog.read_view().query(query).size(), 1U);
  EXPECT_EQ(
      std::get<storage::DocumentMetadata>(catalog.read_view().query(query).front()).metadata.id,
      document.common.id);
  query.directory.reset();
  query.privacy = core::Privacy::Hidden;
  EXPECT_EQ(catalog.read_view().query(query).size(), 3U);
  query.privacy.reset();
  query.text = "alpha";
  EXPECT_EQ(catalog.read_view().query(query).size(), 2U);
  query.text = "旅行";
  ASSERT_EQ(catalog.read_view().query(query).size(), 1U);
  EXPECT_EQ(std::get<storage::LogMetadata>(catalog.read_view().query(query).front()).metadata.id,
            log.common.id);
  query.text = "CAFÉ";
  EXPECT_TRUE(catalog.read_view().query(query).empty());
  query.text = "Café";
  ASSERT_EQ(catalog.read_view().query(query).size(), 1U);
  EXPECT_EQ(
      std::get<storage::DocumentMetadata>(catalog.read_view().query(query).front()).metadata.id,
      document.common.id);
  query.text = "Private notes";
  EXPECT_TRUE(catalog.read_view().query(query).empty());
  query.text = "";
  query.tag = core::Tag{"TRAV"};
  ASSERT_EQ(catalog.read_view().query(query).size(), 1U);
  EXPECT_EQ(std::get<storage::LogMetadata>(catalog.read_view().query(query).front()).metadata.id,
            log.common.id);
  query.tag = core::Tag{"旅行"};
  EXPECT_EQ(catalog.read_view().query(query).size(), 3U);
  query.tag.reset();
  query.created.from = log.common.created.timestamp;
  query.created.through = log.common.created.timestamp;
  EXPECT_EQ(catalog.read_view().query(query).size(), 2U);
  query.created = {};
  query.modified.from = todo.common.modified.timestamp;
  EXPECT_EQ(catalog.read_view().query(query).size(), 3U);
  query.modified = {};
  query.log_date.from = std::chrono::year{2027} / 1 / 15;
  query.log_date.through = std::chrono::year{2027} / 1 / 15;
  ASSERT_EQ(catalog.read_view().query(query).size(), 1U);
  EXPECT_EQ(std::get<storage::LogMetadata>(catalog.read_view().query(query).front()).metadata.id,
            log.common.id);
  query.log_date = {};
  query.todo_status = core::TodoStatus::Completed;
  query.todo_priority = core::TodoPriority::High;
  EXPECT_EQ(catalog.read_view().query(query).size(), 2U);
  query.todo_status.reset();
  query.todo_priority.reset();
  query.has_due_date = false;
  EXPECT_EQ(catalog.read_view().query(query).size(), 1U);
  query.has_due_date = true;
  EXPECT_EQ(catalog.read_view().query(query).size(), 2U);
  query.has_due_date.reset();
  query.due_kind = storage::DueKind::Date;
  EXPECT_EQ(catalog.read_view().query(query).size(), 1U);
  query.due_kind = storage::DueKind::Datetime;
  EXPECT_EQ(catalog.read_view().query(query).size(), 1U);
  query.due_kind.reset();
  query.due_from =
      core::DueDate{core::DateContext{{std::chrono::year{2027} / 3 / 3}, "UTC", std::nullopt}};
  query.due_through = query.due_from;
  EXPECT_EQ(catalog.read_view().query(query).size(), 1U);
  query.due_from.reset();
  query.due_through.reset();
  EXPECT_FALSE(catalog.unpersisted());
}

TEST(MetadataCatalogTest, SortingIsStableByUuidAndKeepsMissingKeysLast) {
  storage::MetadataCatalog catalog;
  auto first = log_snapshot();
  first.common.id = id("17183823-2574-4bfd-b411-99ed177d3e43");
  first.common.title = "Same";
  auto second = first;
  second.common.id = id("07183823-2574-4bfd-b411-99ed177d3e43");
  auto document = document_snapshot();
  document.common.title = "Earlier";
  auto todo = todo_snapshot();
  for (const auto& entry :
       {storage::metadata_from(first, "logs/a.md"), storage::metadata_from(second, "logs/b.md"),
        storage::metadata_from(document, "documents/a.md"),
        storage::metadata_from(todo, "todos/a.toml")}) {
    ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.insert_record(entry)));
  }
  storage::RecordQuery query;
  query.sort = storage::MetadataSort::Title;
  auto sorted = catalog.read_view().query(query);
  ASSERT_EQ(sorted.size(), 4U);
  EXPECT_EQ(std::get<storage::DocumentMetadata>(sorted[0]).metadata.id, document.common.id);
  EXPECT_EQ(std::get<storage::LogMetadata>(sorted[1]).metadata.id, second.common.id);
  EXPECT_EQ(std::get<storage::LogMetadata>(sorted[2]).metadata.id, first.common.id);
  query.descending = true;
  sorted = catalog.read_view().query(query);
  ASSERT_EQ(sorted.size(), 4U);
  EXPECT_EQ(std::get<storage::LogMetadata>(sorted[1]).metadata.id, second.common.id);
  EXPECT_EQ(std::get<storage::LogMetadata>(sorted[2]).metadata.id, first.common.id);
  query.sort = storage::MetadataSort::LogDate;
  sorted = catalog.read_view().query(query);
  ASSERT_EQ(sorted.size(), 4U);
  EXPECT_TRUE(std::holds_alternative<storage::LogMetadata>(sorted[0]));
  EXPECT_TRUE(std::holds_alternative<storage::LogMetadata>(sorted[1]));
  query.sort = storage::MetadataSort::DueDate;
  query.descending = false;
  sorted = catalog.read_view().query(query);
  ASSERT_EQ(sorted.size(), 4U);
  EXPECT_EQ(std::get<storage::TodoMetadata>(sorted[0]).metadata.id, todo.common.id);
  query.descending = true;
  sorted = catalog.read_view().query(query);
  ASSERT_EQ(sorted.size(), 4U);
  EXPECT_EQ(std::get<storage::TodoMetadata>(sorted[0]).metadata.id, todo.common.id);
}

TEST(MetadataCatalogTest, EmptyTitleMatchesUnfilteredQuery) {
  storage::MetadataCatalog catalog;
  auto document = document_snapshot();
  document.common.title.clear();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(document, "documents/untitled.md"))));
  catalog.mark_persisted();
  const auto all = catalog.read_view().query();
  ASSERT_EQ(all.size(), 1U);
  EXPECT_EQ(std::get<storage::DocumentMetadata>(all.front()).metadata.id, document.common.id);
  EXPECT_FALSE(catalog.unpersisted());
}

TEST(MetadataCatalogTest, MovesAndRefreshesMetadataWithoutChangingIdentity) {
  storage::MetadataCatalog catalog;
  const core::Directory::Snapshot document_dir{id("87183823-2574-4bfd-b411-99ed177d3e43"),
                                               storage::DirectoryKind::Document, "Document"};
  const core::Directory::Snapshot todo_dir{id("97183823-2574-4bfd-b411-99ed177d3e43"),
                                           storage::DirectoryKind::Todo, "Todo"};
  const auto document_folder = fs::path{"documents"} / document_dir.id.to_string();
  const auto todo_folder = fs::path{"todos"} / todo_dir.id.to_string();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_directory(storage::metadata_from(document_dir, document_folder))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_directory(storage::metadata_from(todo_dir, todo_folder))));
  auto document = document_snapshot();
  auto todo = todo_snapshot(todo_dir.id);
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(document, "documents/root.md"))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(todo, todo_folder / "task.toml"))));
  catalog.mark_persisted();

  auto invalid_document = document;
  invalid_document.directory_id = todo_dir.id;
  expect_error(
      catalog.update_record(storage::metadata_from(invalid_document, todo_folder / "bad.md")),
      storage::StorageErrorCode::InvalidMetadata);
  auto invalid_todo = todo;
  invalid_todo.directory_id = document_dir.id;
  expect_error(
      catalog.update_record(storage::metadata_from(invalid_todo, document_folder / "bad.toml")),
      storage::StorageErrorCode::InvalidMetadata);
  EXPECT_FALSE(catalog.unpersisted());
  EXPECT_EQ(catalog.read_view().list_root(storage::RecordType::Document).records.size(), 1U);
  EXPECT_EQ(catalog.read_view().list_root(storage::RecordType::Todo).records.size(), 0U);

  document.directory_id = document_dir.id;
  document.common.privacy = core::Privacy::Hidden;
  document.common.created = time_at(std::chrono::seconds{1800000500}, "UTC", "新地点");
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.update_record(storage::metadata_from(document, document_folder / "moved.md"))));
  todo.directory_id.reset();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.update_record(storage::metadata_from(todo, "todos/moved.toml"))));
  EXPECT_TRUE(catalog.unpersisted());
  EXPECT_TRUE(catalog.read_view().list_root(storage::RecordType::Document).records.empty());
  EXPECT_EQ(catalog.read_view().list_root(storage::RecordType::Todo).records.size(), 1U);
  const auto document_children =
      catalog.read_view().list_directory(storage::DirectoryKind::Document, document_dir.id);
  ASSERT_TRUE(std::holds_alternative<std::vector<storage::RecordMetadata>>(document_children));
  EXPECT_EQ(std::get<std::vector<storage::RecordMetadata>>(document_children).size(), 1U);
  const auto todo_children =
      catalog.read_view().list_directory(storage::DirectoryKind::Todo, todo_dir.id);
  ASSERT_TRUE(std::holds_alternative<std::vector<storage::RecordMetadata>>(todo_children));
  EXPECT_TRUE(std::get<std::vector<storage::RecordMetadata>>(todo_children).empty());
  const auto saved =
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(document.common.id));
  EXPECT_EQ(saved.metadata.privacy, core::Privacy::Hidden);
  expect_context(saved.metadata.created, document.common.created);
  EXPECT_EQ(saved.relative_path, document_folder / "moved.md");

  catalog.mark_persisted();
  auto wrong_type = storage::metadata_from(log_snapshot(), "logs/wrong.md");
  std::get<storage::LogMetadata>(wrong_type).metadata.id = document.common.id;
  expect_error(catalog.update_record(wrong_type), storage::StorageErrorCode::InvalidMetadata);
  expect_error(catalog.remove_record(id("a7183823-2574-4bfd-b411-99ed177d3e43")),
               storage::StorageErrorCode::MetadataNotFound);
  expect_error(catalog.remove_directory(id("a7183823-2574-4bfd-b411-99ed177d3e43")),
               storage::StorageErrorCode::MetadataNotFound);
  EXPECT_EQ(
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(document.common.id))
          .relative_path,
      saved.relative_path);
  EXPECT_FALSE(catalog.unpersisted());
}

TEST(MetadataCatalogTest, ReverseMembershipFollowsMovesAndGuardsKindChanges) {
  storage::MetadataCatalog catalog;
  const core::Directory::Snapshot first{id("87183823-2574-4bfd-b411-99ed177d3e43"),
                                        storage::DirectoryKind::Document, "First"};
  const core::Directory::Snapshot second{id("97183823-2574-4bfd-b411-99ed177d3e43"),
                                         storage::DirectoryKind::Document, "Second"};
  const core::Directory::Snapshot tasks{id("a7183823-2574-4bfd-b411-99ed177d3e43"),
                                        storage::DirectoryKind::Todo, "Tasks"};
  const auto first_path = fs::path{"documents"} / first.id.to_string();
  const auto second_path = fs::path{"documents"} / second.id.to_string();
  const auto tasks_path = fs::path{"todos"} / tasks.id.to_string();
  for (const auto& directory :
       {storage::metadata_from(first, first_path), storage::metadata_from(second, second_path),
        storage::metadata_from(tasks, tasks_path)}) {
    ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.insert_directory(directory)));
  }
  auto document = document_snapshot(first.id);
  auto todo = todo_snapshot(tasks.id);
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(document, first_path / "document.md"))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(todo, tasks_path / "todo.toml"))));
  catalog.mark_persisted();

  auto cross_kind = first;
  cross_kind.kind = storage::DirectoryKind::Todo;
  expect_error(catalog.update_directory(storage::metadata_from(cross_kind, first_path)),
               storage::StorageErrorCode::ReferencedDirectory);
  expect_error(catalog.remove_directory(first.id), storage::StorageErrorCode::ReferencedDirectory);
  expect_error(catalog.remove_directory(tasks.id), storage::StorageErrorCode::ReferencedDirectory);
  EXPECT_FALSE(catalog.unpersisted());

  document.directory_id = second.id;
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.update_record(storage::metadata_from(document, second_path / "document.md"))));
  const auto old_members =
      catalog.read_view().list_directory(storage::DirectoryKind::Document, first.id);
  const auto new_members =
      catalog.read_view().list_directory(storage::DirectoryKind::Document, second.id);
  ASSERT_TRUE(std::holds_alternative<std::vector<storage::RecordMetadata>>(old_members));
  ASSERT_TRUE(std::holds_alternative<std::vector<storage::RecordMetadata>>(new_members));
  EXPECT_TRUE(std::get<std::vector<storage::RecordMetadata>>(old_members).empty());
  ASSERT_EQ(std::get<std::vector<storage::RecordMetadata>>(new_members).size(), 1U);
  EXPECT_EQ(std::get<storage::DocumentMetadata>(
                std::get<std::vector<storage::RecordMetadata>>(new_members).front())
                .metadata.id,
            document.common.id);
  ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.remove_directory(first.id)));
  expect_error(catalog.remove_directory(second.id), storage::StorageErrorCode::ReferencedDirectory);

  todo.directory_id.reset();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.update_record(storage::metadata_from(todo, "todos/root.toml"))));
  EXPECT_TRUE(std::get<std::vector<storage::RecordMetadata>>(
                  catalog.read_view().list_directory(storage::DirectoryKind::Todo, tasks.id))
                  .empty());
  ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.remove_directory(tasks.id)));

  ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.remove_record(document.common.id)));
  auto retagged = second;
  retagged.kind = storage::DirectoryKind::Todo;
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.update_directory(storage::metadata_from(retagged, second_path))));
  EXPECT_TRUE(catalog.read_view().list_directories(storage::DirectoryKind::Document).empty());
  ASSERT_EQ(catalog.read_view().list_directories(storage::DirectoryKind::Todo).size(), 1U);
  EXPECT_EQ(catalog.read_view().list_directories(storage::DirectoryKind::Todo).front().metadata.id,
            second.id);
  EXPECT_TRUE(catalog.read_view().list_root(storage::RecordType::Document).directories.empty());
  EXPECT_EQ(catalog.read_view().list_root(storage::RecordType::Todo).directories.size(), 1U);
  EXPECT_EQ(catalog.read_view().list_root(storage::RecordType::Todo).records.size(), 1U);
}

TEST(MetadataCatalogTest, SortsTypedFieldsAndDueVariants) {
  storage::MetadataCatalog catalog;
  auto log = log_snapshot();
  auto document = document_snapshot();
  auto dated = todo_snapshot();
  dated.due_date = core::DateContext{{std::chrono::year{2027} / 2 / 3}, "UTC", std::nullopt};
  auto timed = todo_snapshot();
  timed.common.id = id("77183823-2574-4bfd-b411-99ed177d3e43");
  timed.status = core::TodoStatus::Pending;
  timed.priority = core::TodoPriority::Low;
  timed.common.modified = time_at(std::chrono::seconds{1800000400}, "UTC", std::nullopt);
  auto undated = todo_snapshot();
  undated.common.id = id("27183823-2574-4bfd-b411-99ed177d3e43");
  undated.due_date.reset();
  for (const auto& entry : {storage::metadata_from(log, "logs/a.md"),
                            storage::metadata_from(document, "documents/a.md"),
                            storage::metadata_from(dated, "todos/date.toml"),
                            storage::metadata_from(timed, "todos/time.toml"),
                            storage::metadata_from(undated, "todos/none.toml")}) {
    ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.insert_record(entry)));
  }
  storage::RecordQuery query;
  query.sort = storage::MetadataSort::Type;
  auto ordered = catalog.read_view().query(query);
  ASSERT_EQ(ordered.size(), 5U);
  EXPECT_EQ(storage::record_type(ordered[0]), storage::RecordType::Log);
  EXPECT_EQ(storage::record_type(ordered[1]), storage::RecordType::Document);
  query.sort = storage::MetadataSort::Created;
  ordered = catalog.read_view().query(query);
  EXPECT_EQ(std::get<storage::LogMetadata>(ordered[0]).metadata.id, log.common.id);
  EXPECT_EQ(std::get<storage::DocumentMetadata>(ordered[1]).metadata.id, document.common.id);
  query.sort = storage::MetadataSort::Modified;
  ordered = catalog.read_view().query(query);
  EXPECT_EQ(std::get<storage::LogMetadata>(ordered[0]).metadata.id, log.common.id);
  EXPECT_EQ(std::get<storage::TodoMetadata>(ordered.back()).metadata.id, timed.common.id);
  query.sort = storage::MetadataSort::DueDate;
  ordered = catalog.read_view().query(query);
  ASSERT_EQ(ordered.size(), 5U);
  EXPECT_EQ(std::get<storage::TodoMetadata>(ordered[0]).metadata.id, dated.common.id);
  EXPECT_EQ(std::get<storage::TodoMetadata>(ordered[1]).metadata.id, timed.common.id);
  EXPECT_EQ(std::get<storage::TodoMetadata>(ordered[2]).metadata.id, undated.common.id);
  query.sort = storage::MetadataSort::Status;
  ordered = catalog.read_view().query(query);
  EXPECT_EQ(std::get<storage::TodoMetadata>(ordered[0]).metadata.id, timed.common.id);
  query.sort = storage::MetadataSort::Priority;
  ordered = catalog.read_view().query(query);
  EXPECT_EQ(std::get<storage::TodoMetadata>(ordered[0]).metadata.id, timed.common.id);
  query.due_from = timed.due_date;
  query.due_through = timed.due_date;
  query.sort = storage::MetadataSort::Id;
  ordered = catalog.read_view().query(query);
  ASSERT_EQ(ordered.size(), 1U);
  EXPECT_EQ(std::get<storage::TodoMetadata>(ordered[0]).metadata.id, timed.common.id);
}

TEST(MetadataCatalogTest, RejectsIdentityAndLocatorCollisionsAcrossEntryTypes) {
  storage::MetadataCatalog catalog;
  const auto log = log_snapshot();
  const auto document = document_snapshot();
  const auto todo = todo_snapshot();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(log, "mixed/log.enc"))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(document, "mixed/document.enc"))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(todo, "mixed/todo.enc"))));
  catalog.mark_persisted();

  auto duplicate_log = log;
  duplicate_log.common.id = document.common.id;
  expect_error(catalog.insert_record(storage::metadata_from(duplicate_log, "mixed/new-log.enc")),
               storage::StorageErrorCode::DuplicateId);
  auto duplicate_document = document;
  duplicate_document.common.id = todo.common.id;
  expect_error(
      catalog.insert_record(storage::metadata_from(duplicate_document, "mixed/new-document.enc")),
      storage::StorageErrorCode::DuplicateId);
  auto duplicate_todo = todo;
  duplicate_todo.common.id = log.common.id;
  expect_error(catalog.insert_record(storage::metadata_from(duplicate_todo, "mixed/new-todo.enc")),
               storage::StorageErrorCode::DuplicateId);

  duplicate_log.common.id = id("07183823-2574-4bfd-b411-99ed177d3e43");
  duplicate_document.common.id = id("17183823-2574-4bfd-b411-99ed177d3e43");
  duplicate_todo.common.id = id("27183823-2574-4bfd-b411-99ed177d3e43");
  expect_error(catalog.insert_record(storage::metadata_from(duplicate_log, "mixed/document.enc")),
               storage::StorageErrorCode::InvalidMetadata);
  expect_error(catalog.insert_record(storage::metadata_from(duplicate_document, "mixed/todo.enc")),
               storage::StorageErrorCode::InvalidMetadata);
  expect_error(catalog.insert_record(storage::metadata_from(duplicate_todo, "mixed/log.enc")),
               storage::StorageErrorCode::InvalidMetadata);
  EXPECT_FALSE(catalog.unpersisted());
  EXPECT_EQ(storage::record_type(*catalog.read_view().find_record(log.common.id)),
            storage::RecordType::Log);
  EXPECT_EQ(storage::record_type(*catalog.read_view().find_record(document.common.id)),
            storage::RecordType::Document);
  EXPECT_EQ(storage::record_type(*catalog.read_view().find_record(todo.common.id)),
            storage::RecordType::Todo);
  EXPECT_EQ(catalog.read_view().query().size(), 3U);
}

TEST(MetadataCatalogTest, CrossTypeQueriesAndMutationsKeepOtherEntriesIntact) {
  storage::MetadataCatalog catalog;
  auto log = log_snapshot();
  auto document = document_snapshot();
  auto todo = todo_snapshot();
  log.common.title = "Zulu";
  document.common.title = "Alpha";
  todo.common.title = "Mike";
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(todo, "entries/todo.enc"))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(log, "entries/log.enc"))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(document, "entries/document.enc"))));
  catalog.mark_persisted();

  storage::RecordQuery query;
  query.sort = storage::MetadataSort::Title;
  const auto ordered = catalog.read_view().query(query);
  ASSERT_EQ(ordered.size(), 3U);
  EXPECT_EQ(storage::record_type(ordered[0]), storage::RecordType::Document);
  EXPECT_EQ(storage::record_type(ordered[1]), storage::RecordType::Todo);
  EXPECT_EQ(storage::record_type(ordered[2]), storage::RecordType::Log);
  for (const auto type :
       {storage::RecordType::Log, storage::RecordType::Document, storage::RecordType::Todo}) {
    query.type = type;
    const auto filtered = catalog.read_view().query(query);
    ASSERT_EQ(filtered.size(), 1U);
    EXPECT_EQ(storage::record_type(filtered.front()), type);
    const auto listing = catalog.read_view().list_root(type);
    ASSERT_EQ(listing.records.size(), 1U);
    EXPECT_EQ(storage::record_type(listing.records.front()), type);
  }
  EXPECT_FALSE(catalog.unpersisted());

  log.common.title = "Updated Log";
  document.common.title = "Updated Document";
  todo.common.title = "Updated Todo";
  for (const auto& update : {storage::metadata_from(log, "entries/log.enc"),
                             storage::metadata_from(document, "entries/document.enc"),
                             storage::metadata_from(todo, "entries/todo.enc")}) {
    ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.update_record(update)));
    EXPECT_TRUE(catalog.unpersisted());
    catalog.mark_persisted();
  }
  EXPECT_EQ(std::get<storage::LogMetadata>(*catalog.read_view().find_record(log.common.id))
                .metadata.title,
            "Updated Log");
  EXPECT_EQ(
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(document.common.id))
          .metadata.title,
      "Updated Document");
  EXPECT_EQ(std::get<storage::TodoMetadata>(*catalog.read_view().find_record(todo.common.id))
                .metadata.title,
            "Updated Todo");

  expect_error(catalog.update_record(storage::metadata_from(log, "entries/document.enc")),
               storage::StorageErrorCode::InvalidMetadata);
  EXPECT_EQ(
      std::get<storage::LogMetadata>(*catalog.read_view().find_record(log.common.id)).relative_path,
      fs::path{"entries/log.enc"});
  EXPECT_EQ(
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(document.common.id))
          .relative_path,
      fs::path{"entries/document.enc"});
  auto wrong_type = storage::metadata_from(document, "entries/document.enc");
  std::get<storage::DocumentMetadata>(wrong_type).metadata.id = log.common.id;
  expect_error(catalog.update_record(wrong_type), storage::StorageErrorCode::InvalidMetadata);
  EXPECT_FALSE(catalog.unpersisted());
  const std::vector<core::Id> removal_order{document.common.id, log.common.id, todo.common.id};
  for (std::size_t i = 0; i < removal_order.size(); ++i) {
    const auto& removed = removal_order[i];
    ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.remove_record(removed)));
    EXPECT_TRUE(catalog.unpersisted());
    catalog.mark_persisted();
    EXPECT_FALSE(catalog.read_view().find_record(removed).has_value());
    EXPECT_EQ(catalog.read_view().query().size(), removal_order.size() - i - 1);
    for (std::size_t remaining = i + 1; remaining < removal_order.size(); ++remaining) {
      EXPECT_TRUE(catalog.read_view().find_record(removal_order[remaining]).has_value());
    }
  }
  EXPECT_TRUE(catalog.read_view().query().empty());
  expect_error(catalog.remove_record(log.common.id), storage::StorageErrorCode::MetadataNotFound);
  EXPECT_FALSE(catalog.unpersisted());
}

TEST(MetadataCatalogTest, AllEntryTypesShareOneIdentityNamespace) {
  const std::vector<storage::RecordMetadata> records{
      storage::metadata_from(log_snapshot(), "logs/log.md"),
      storage::metadata_from(document_snapshot(), "documents/document.md"),
      storage::metadata_from(todo_snapshot(), "todos/todo.toml")};
  for (const auto& record : records) {
    const auto uuid = std::visit([](const auto& value) { return value.metadata.id; }, record);
    const storage::DirectoryMetadata directory{{uuid, core::DirectoryKind::Document, "Group"},
                                               "documents/group"};
    for (bool directory_first : {false, true}) {
      storage::MetadataCatalog catalog;
      if (directory_first) {
        ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.insert_directory(directory)));
        catalog.mark_persisted();
        expect_error(catalog.insert_record(record), storage::StorageErrorCode::DuplicateId);
        EXPECT_FALSE(catalog.read_view().find_record(uuid));
        EXPECT_TRUE(catalog.read_view().find_directory(uuid));
        EXPECT_TRUE(catalog.read_view().list_root(storage::RecordType::Document).records.empty());
      } else {
        ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.insert_record(record)));
        catalog.mark_persisted();
        expect_error(catalog.insert_directory(directory), storage::StorageErrorCode::DuplicateId);
        EXPECT_TRUE(catalog.read_view().find_record(uuid));
        EXPECT_FALSE(catalog.read_view().find_directory(uuid));
        EXPECT_EQ(catalog.read_view().query().size(), 1u);
      }
      EXPECT_FALSE(catalog.unpersisted());
    }
  }
}

TEST(MetadataCatalogViewTest, RetainsMetadataAndMembershipAcrossPublicationAndRebuild) {
  storage::MetadataCatalog catalog;
  auto document = document_snapshot();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(document, "documents/original.md"))));
  const auto before = catalog.read_view();
  document.common.title = "Updated";
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.update_record(storage::metadata_from(document, "documents/new.md"))));
  EXPECT_NE(
      std::get<storage::DocumentMetadata>(*before.find_record(document.common.id)).metadata.title,
      document.common.title);
  EXPECT_EQ(
      std::get<storage::DocumentMetadata>(*before.find_record(document.common.id)).relative_path,
      "documents/original.md");
  EXPECT_EQ(
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(document.common.id))
          .metadata.title,
      document.common.title);
  ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.replace_metadata({}, {}, {}, {})));
  EXPECT_FALSE(catalog.read_view().contains_entry(document.common.id));
  EXPECT_TRUE(before.contains_entry(document.common.id));
  EXPECT_EQ(before.list_root(core::RecordType::Document).records.size(), 1u);
}

TEST(MetadataCatalogViewTest, OutlivesCatalogAndRejectsInvalidCandidateWithoutPublication) {
  const auto retained = [] {
    storage::MetadataCatalog catalog;
    auto document = document_snapshot();
    EXPECT_TRUE(std::holds_alternative<std::monostate>(
        catalog.insert_record(storage::metadata_from(document, "documents/a.md"))));
    catalog.mark_persisted();
    document.directory_id = id("87183823-2574-4bfd-b411-99ed177d3e43");
    EXPECT_TRUE(std::holds_alternative<storage::StorageError>(
        catalog.update_record(storage::metadata_from(document, "documents/b.md"))));
    EXPECT_FALSE(catalog.unpersisted());
    return catalog.read_view();
  }();
  EXPECT_EQ(retained.query().size(), 1u);
  EXPECT_EQ(retained.list_root(core::RecordType::Document).records.size(), 1u);
}

TEST(MetadataCatalogViewTest, MovePublishesMembershipAndLocatorTogether) {
  storage::MetadataCatalog catalog;
  const core::Directory::Snapshot directory{id("87183823-2574-4bfd-b411-99ed177d3e43"),
                                            core::DirectoryKind::Document, "Group"};
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_directory(storage::metadata_from(directory, "documents/group"))));
  auto document = document_snapshot();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(document, "documents/root.md"))));
  const auto root_view = catalog.read_view();
  document.directory_id = directory.id;
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.update_record(storage::metadata_from(document, "documents/group/document.md"))));
  const auto moved_view = catalog.read_view();
  EXPECT_EQ(root_view.list_root(core::RecordType::Document).records.size(), 1u);
  EXPECT_TRUE(moved_view.list_root(core::RecordType::Document).records.empty());
  using Members = std::vector<storage::RecordMetadata>;
  EXPECT_TRUE(std::get<Members>(root_view.list_directory(directory.kind, directory.id)).empty());
  const auto children = std::get<Members>(moved_view.list_directory(directory.kind, directory.id));
  ASSERT_EQ(children.size(), 1u);
  EXPECT_EQ(std::get<storage::DocumentMetadata>(children.front()).relative_path,
            "documents/group/document.md");
  ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.remove_record(document.common.id)));
  EXPECT_TRUE(catalog.read_view().query().empty());
  EXPECT_EQ(moved_view.query().size(), 1u);
}

} // namespace

TEST(MetadataCatalogTest, LocatorLookupTracksUpdatesRemovalAndRetainedViews) {
  storage::MetadataCatalog catalog;
  auto first = log_snapshot();
  auto second = first;
  second.common.id = core::Id::generate();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(first, "logs/old.md"))));
  auto retained = catalog.read_view();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.update_record(storage::metadata_from(first, "logs/new.md"))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_record(storage::metadata_from(second, "logs/old.md"))));
  expect_error(catalog.update_record(storage::metadata_from(second, "logs/new.md")),
               storage::StorageErrorCode::InvalidMetadata);
  ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.remove_record(first.common.id)));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.update_record(storage::metadata_from(second, "logs/new.md"))));
  EXPECT_EQ(std::get<storage::LogMetadata>(*retained.find_record(first.common.id)).relative_path,
            "logs/old.md");
}
