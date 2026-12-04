#include "move_test_helpers.hpp"
#include <folio/persistence/persistence.hpp>
#include "error_test_helpers.hpp"
#include "storage/codec.hpp"
#include "storage/normal_repository.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <system_error>
#include <variant>

namespace {

namespace fs = std::filesystem;
namespace core = folio::core;
namespace storage = folio::core::storage;

class TemporaryDirectory {
public:
  TemporaryDirectory() {
    for (unsigned int attempt = 0; attempt < 100; ++attempt) {
      const auto candidate =
          fs::temp_directory_path() / ("folio-repository-test-" + core::Id::generate().to_string());
      if (fs::create_directory(candidate)) {
        path_ = fs::canonical(candidate);
        return;
      }
    }
    throw std::runtime_error("Could not reserve a temporary test directory");
  }

  ~TemporaryDirectory() {
    std::error_code ignored;
    fs::remove_all(path_, ignored);
  }

  TemporaryDirectory(const TemporaryDirectory&) = delete;
  TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

  const fs::path& path() const { return path_; }

private:
  fs::path path_;
};

class NormalRepositoryTest : public testing::Test {
protected:
  TemporaryDirectory temporary;
  fs::path root = temporary.path() / "normal";
  storage::NormalRepository repository{root};
};

core::Id id(const char* text) {
  const auto parsed = core::Id::parse(text);
  if (!parsed) throw std::runtime_error("Invalid test ID");
  return *parsed;
}

core::TimestampContext created() {
  return {core::Timestamp{std::chrono::seconds{1800000000}}, "Asia/Shanghai", std::string{"上海"}};
}

core::TimestampContext modified() {
  return {core::Timestamp{std::chrono::seconds{1800000060}}, "Europe/Paris", std::string{"Paris"}};
}

core::Log::Snapshot log_snapshot() {
  return {id("47183823-2574-4bfd-b411-99ed177d3e43"),
          created(),
          created(),
          "Journal 旅行",
          "first line\n+++\nlast line",
          {{std::chrono::year{2026} / 10 / 25}, "Asia/Shanghai", "上海"},
          {{"daily"}, {"旅行"}},
          core::Privacy::Normal};
}

core::Document::Snapshot document_snapshot() {
  return {id("55183823-2574-4bfd-b411-99ed177d3e43"),
          created(),
          created(),
          "Document café",
          std::string{"body\0with nul", 13},
          {{"research"}, {"筆記"}},
          std::nullopt,
          core::Privacy::Normal};
}

core::Todo::Snapshot todo_snapshot() {
  return {id("67183823-2574-4bfd-b411-99ed177d3e43"),
          created(),
          created(),
          "Plan trip",
          "First line\n第二行 — café",
          core::TodoStatus::Pending,
          core::TodoPriority::High,
          core::DueDate{core::DateContext{
              {std::chrono::year{2027} / 1 / 2}, "Asia/Tokyo", std::string{"Tokyo"}}},
          std::nullopt,
          core::Privacy::Normal,
          {{"Book train", true}, {"Reserve hotel", false}}};
}

std::string read_bytes(const fs::path& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) throw std::runtime_error("Could not open test file");
  return {std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
}

void write_bytes(const fs::path& path, const std::string& bytes) {
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  ASSERT_TRUE(output.is_open());
  output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  output.close();
  ASSERT_FALSE(output.fail());
}

using folio::testing::diagnostic;
template <class T, class... Errors> void expect_error(const std::variant<T, Errors...>& result) {
  EXPECT_FALSE(std::holds_alternative<T>(result));
}
template <class T, class... Errors, class Code>
void expect_error_code(const std::variant<T, Errors...>& result, Code code) {
  ASSERT_FALSE(std::holds_alternative<T>(result));
  std::visit(
      [&](const auto& value) {
        using Value = std::decay_t<decltype(value)>;
        if constexpr (!std::is_same_v<Value, T>) EXPECT_EQ(diagnostic(value).code, code);
      },
      result);
}
template <class T, class... Errors>
bool operation_succeeded(const std::variant<T, Errors...>& result) {
  if (std::holds_alternative<T>(result)) return true;
  std::visit(
      [](const auto& value) {
        using Value = std::decay_t<decltype(value)>;
        if constexpr (!std::is_same_v<Value, T>) {
          const auto error = diagnostic(value);
          ADD_FAILURE() << error.path << ": " << error.message;
        }
      },
      result);
  return false;
}

void expect_context(const core::TimestampContext& actual, const core::TimestampContext& expected) {
  EXPECT_EQ(actual.timestamp, expected.timestamp);
  EXPECT_EQ(actual.timezone, expected.timezone);
  EXPECT_EQ(actual.location, expected.location);
}

void expect_log(const core::Log::Snapshot& actual, const core::Log::Snapshot& expected) {
  EXPECT_EQ(actual.common.id, expected.common.id);
  expect_context(actual.common.created, expected.common.created);
  expect_context(actual.common.modified, expected.common.modified);
  EXPECT_EQ(actual.common.title, expected.common.title);
  EXPECT_EQ(actual.content, expected.content);
  EXPECT_EQ(actual.log_date.date, expected.log_date.date);
  EXPECT_EQ(actual.log_date.timezone, expected.log_date.timezone);
  EXPECT_EQ(actual.log_date.location, expected.log_date.location);
  EXPECT_EQ(actual.common.tags, expected.common.tags);
  EXPECT_EQ(actual.common.privacy, expected.common.privacy);
}

void expect_document(const core::Document::Snapshot& actual,
                     const core::Document::Snapshot& expected) {
  EXPECT_EQ(actual.common.id, expected.common.id);
  expect_context(actual.common.created, expected.common.created);
  expect_context(actual.common.modified, expected.common.modified);
  EXPECT_EQ(actual.common.title, expected.common.title);
  EXPECT_EQ(actual.content, expected.content);
  EXPECT_EQ(actual.common.tags, expected.common.tags);
  EXPECT_EQ(actual.directory_id, expected.directory_id);
  EXPECT_EQ(actual.common.privacy, expected.common.privacy);
}

void expect_todo(const core::Todo::Snapshot& actual, const core::Todo::Snapshot& expected) {
  EXPECT_EQ(actual.common.id, expected.common.id);
  expect_context(actual.common.created, expected.common.created);
  expect_context(actual.common.modified, expected.common.modified);
  EXPECT_EQ(actual.common.title, expected.common.title);
  EXPECT_EQ(actual.notes, expected.notes);
  EXPECT_EQ(actual.status, expected.status);
  EXPECT_EQ(actual.priority, expected.priority);
  ASSERT_EQ(actual.due_date.has_value(), expected.due_date.has_value());
  if (actual.due_date) {
    ASSERT_EQ(actual.due_date->index(), expected.due_date->index());
    if (std::holds_alternative<core::DateContext>(*actual.due_date)) {
      const auto& actual_date = std::get<core::DateContext>(*actual.due_date);
      const auto& expected_date = std::get<core::DateContext>(*expected.due_date);
      EXPECT_EQ(actual_date.date, expected_date.date);
      EXPECT_EQ(actual_date.timezone, expected_date.timezone);
      EXPECT_EQ(actual_date.location, expected_date.location);
    } else {
      const auto& actual_time = std::get<core::TimestampContext>(*actual.due_date);
      const auto& expected_time = std::get<core::TimestampContext>(*expected.due_date);
      expect_context(actual_time, expected_time);
    }
  }
  EXPECT_EQ(actual.directory_id, expected.directory_id);
  EXPECT_EQ(actual.common.privacy, expected.common.privacy);
  ASSERT_EQ(actual.checkboxes.size(), expected.checkboxes.size());
  for (std::size_t index = 0; index < actual.checkboxes.size(); ++index) {
    EXPECT_EQ(actual.checkboxes[index].content, expected.checkboxes[index].content);
    EXPECT_EQ(actual.checkboxes[index].completed, expected.checkboxes[index].completed);
  }
}

TEST_F(NormalRepositoryTest, CreatesLoadsUpdatesAndReloadsCompleteLogSnapshot) {
  auto original = log_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_log(original)));
  const auto first = repository.load_log(original.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Log::Snapshot>(first));
  expect_log(std::get<core::Log::Snapshot>(first), original);

  const auto before = repository.locate_record(storage::RecordType::Log, original.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(before));
  EXPECT_EQ(std::get<fs::path>(before).parent_path(), fs::path{"logs"});
  const auto canonical_name = storage::normal_record_filename(
      storage::RecordType::Log, original.common.id, original.common.created.timestamp);
  ASSERT_TRUE(std::holds_alternative<std::string>(canonical_name));
  EXPECT_EQ(std::get<fs::path>(before).filename(), std::get<std::string>(canonical_name));
  original.common.modified = modified();
  original.common.title = "Edited journal";
  original.content = "updated\r\nbody";
  original.log_date = {{std::chrono::year{2026} / 11 / 1}, "UTC", std::nullopt};
  original.common.tags = {{"edited"}};
  ASSERT_TRUE(operation_succeeded(repository.update_log(original)));
  const auto second = repository.load_log(original.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Log::Snapshot>(second));
  expect_log(std::get<core::Log::Snapshot>(second), original);
  const auto after = repository.locate_record(storage::RecordType::Log, original.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(after));
  EXPECT_EQ(std::get<fs::path>(after), std::get<fs::path>(before));
}

TEST_F(NormalRepositoryTest, CreatesLoadsUpdatesAndReloadsCompleteDocumentSnapshot) {
  auto original = document_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_document(original)));
  const auto first = repository.load_document(original.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(first));
  expect_document(std::get<core::Document::Snapshot>(first), original);

  const auto before = repository.locate_record(storage::RecordType::Document, original.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(before));
  EXPECT_EQ(std::get<fs::path>(before).parent_path(), fs::path{"documents"});
  const auto canonical_name = storage::normal_record_filename(
      storage::RecordType::Document, original.common.id, original.common.created.timestamp);
  ASSERT_TRUE(std::holds_alternative<std::string>(canonical_name));
  EXPECT_EQ(std::get<fs::path>(before).filename(), std::get<std::string>(canonical_name));
  original.common.modified = modified();
  original.common.title = "Edited document";
  original.content = "new content";
  original.common.tags = {{"updated"}};
  ASSERT_TRUE(operation_succeeded(repository.update_document(original)));
  const auto second = repository.load_document(original.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(second));
  expect_document(std::get<core::Document::Snapshot>(second), original);
  const auto after = repository.locate_record(storage::RecordType::Document, original.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(after));
  EXPECT_EQ(std::get<fs::path>(after), std::get<fs::path>(before));
}

TEST_F(NormalRepositoryTest, CreatesLoadsUpdatesAndReloadsCompleteTodoSnapshot) {
  auto original = todo_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_todo(original)));
  const auto first = repository.load_todo(original.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Todo::Snapshot>(first));
  expect_todo(std::get<core::Todo::Snapshot>(first), original);

  const auto before = repository.locate_record(storage::RecordType::Todo, original.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(before));
  EXPECT_EQ(std::get<fs::path>(before).parent_path(), fs::path{"todos"});
  const auto canonical_name = storage::normal_record_filename(
      storage::RecordType::Todo, original.common.id, original.common.created.timestamp);
  ASSERT_TRUE(std::holds_alternative<std::string>(canonical_name));
  EXPECT_EQ(std::get<fs::path>(before).filename(), std::get<std::string>(canonical_name));
  original.common.modified = modified();
  original.common.title = "Complete trip plan";
  original.notes = "Updated notes\n旅行";
  original.status = core::TodoStatus::Completed;
  original.priority = core::TodoPriority::Medium;
  original.due_date = core::TimestampContext{core::Timestamp{std::chrono::seconds{1900000000}},
                                             "UTC", std::nullopt};
  original.checkboxes.push_back({"Pack", false});
  ASSERT_TRUE(operation_succeeded(repository.update_todo(original)));
  const auto second = repository.load_todo(original.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Todo::Snapshot>(second));
  expect_todo(std::get<core::Todo::Snapshot>(second), original);
  const auto after = repository.locate_record(storage::RecordType::Todo, original.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(after));
  EXPECT_EQ(std::get<fs::path>(after), std::get<fs::path>(before));

  original.common.title.clear();
  original.notes.clear();
  ASSERT_TRUE(operation_succeeded(repository.update_todo(original)));
  const auto emptied = repository.load_todo(original.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Todo::Snapshot>(emptied));
  expect_todo(std::get<core::Todo::Snapshot>(emptied), original);
}

TEST_F(NormalRepositoryTest, SuppliedLogPathBypassesUnrelatedMalformedEntry) {
  auto log = log_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_log(log)));
  const auto locator = repository.locate_record(storage::RecordType::Log, log.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(locator));
  const auto path = root / std::get<fs::path>(locator);
  const auto malformed_path = root / "logs" / "unrelated.md";
  ASSERT_NO_FATAL_FAILURE(write_bytes(malformed_path, "not a Markdown entry"));

  expect_error(repository.load_log(log.common.id));
  expect_error(repository.update_log(log));
  const auto loaded = repository.load_log(log.common.id, std::get<fs::path>(locator));
  ASSERT_TRUE(std::holds_alternative<core::Log::Snapshot>(loaded));
  expect_log(std::get<core::Log::Snapshot>(loaded), log);
  expect_error(repository.load_log(log.common.id, fs::path{"logs/unrelated.md"}));

  const auto original_bytes = read_bytes(path);
  auto changed_identity = log;
  changed_identity.common.created = modified();
  expect_error(repository.update_log(changed_identity, std::get<fs::path>(locator)));
  EXPECT_EQ(read_bytes(path), original_bytes);

  log.common.title = "Updated through exact path";
  log.common.modified = modified();
  ASSERT_TRUE(operation_succeeded(repository.update_log(log, std::get<fs::path>(locator))));
  const auto reloaded = repository.load_log(log.common.id, std::get<fs::path>(locator));
  ASSERT_TRUE(std::holds_alternative<core::Log::Snapshot>(reloaded));
  expect_log(std::get<core::Log::Snapshot>(reloaded), log);
  EXPECT_EQ(read_bytes(malformed_path), "not a Markdown entry");
  EXPECT_TRUE(fs::is_regular_file(path));
}

TEST_F(NormalRepositoryTest, SuppliedDocumentPathRejectsStaleAndUnsafeLocators) {
  auto first = document_snapshot();
  auto second = document_snapshot();
  second.common.id = id("a7183823-2574-4bfd-b411-99ed177d3e43");
  second.common.title = "Other document";
  ASSERT_TRUE(operation_succeeded(repository.create_document(first)));
  ASSERT_TRUE(operation_succeeded(repository.create_document(second)));
  const auto first_locator =
      repository.locate_record(storage::RecordType::Document, first.common.id);
  const auto second_locator =
      repository.locate_record(storage::RecordType::Document, second.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(first_locator));
  ASSERT_TRUE(std::holds_alternative<fs::path>(second_locator));
  const auto first_path = root / std::get<fs::path>(first_locator);
  const auto second_path = root / std::get<fs::path>(second_locator);
  const auto first_bytes = read_bytes(first_path);
  const auto second_bytes = read_bytes(second_path);

  expect_error_code(repository.load_document(first.common.id, std::get<fs::path>(second_locator)),
                    storage::StorageErrorCode::StaleLocator);
  expect_error_code(repository.load_document(first.common.id, fs::path{"documents/missing.md"}),
                    storage::StorageErrorCode::StaleLocator);
  first.common.title = "Must not overwrite another entry";
  expect_error_code(repository.update_document(first, std::get<fs::path>(second_locator)),
                    storage::StorageErrorCode::StaleLocator);
  expect_error_code(repository.update_document(first, fs::path{"documents/missing.md"}),
                    storage::StorageErrorCode::StaleLocator);
  EXPECT_EQ(read_bytes(first_path), first_bytes);
  EXPECT_EQ(read_bytes(second_path), second_bytes);

  for (const auto& unsafe :
       {fs::path{"../outside.md"}, fs::path{"documents/../documents/missing.md"},
        fs::path{"logs/other.md"}, second_path}) {
    SCOPED_TRACE(unsafe.string());
    expect_error_code(repository.load_document(first.common.id, unsafe),
                      folio::persistence::FileErrorCode::InvalidPath);
    expect_error_code(repository.update_document(first, unsafe),
                      folio::persistence::FileErrorCode::InvalidPath);
  }

  const auto outside = temporary.path() / "outside.md";
  ASSERT_NO_FATAL_FAILURE(write_bytes(outside, "outside original"));
  const auto link = root / "documents" / "link.md";
  std::error_code ec;
  fs::create_symlink(outside, link, ec);
  if (ec) GTEST_SKIP() << "Cannot create a symbolic link: " << ec.message();
  expect_error_code(repository.load_document(first.common.id, fs::path{"documents/link.md"}),
                    folio::persistence::FileErrorCode::InvalidPath);
  expect_error_code(repository.update_document(first, fs::path{"documents/link.md"}),
                    folio::persistence::FileErrorCode::InvalidPath);
  EXPECT_EQ(read_bytes(outside), "outside original");
  EXPECT_EQ(read_bytes(first_path), first_bytes);
  EXPECT_EQ(read_bytes(second_path), second_bytes);
}

TEST_F(NormalRepositoryTest, SuppliedDocumentPathValidatesDirectoryMetadata) {
  const core::Directory::Snapshot directory{id("e7183823-2574-4bfd-b411-99ed177d3e43"),
                                            storage::DirectoryKind::Document, "Research"};
  ASSERT_TRUE(operation_succeeded(
      repository.create_directory(storage::DirectoryKind::Document, directory)));
  auto document = document_snapshot();
  document.directory_id = directory.id;
  ASSERT_TRUE(operation_succeeded(repository.create_document(document)));
  const auto locator = repository.locate_record(storage::RecordType::Document, document.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(locator));
  const auto relative = std::get<fs::path>(locator);
  EXPECT_EQ(relative.parent_path(), fs::path{"documents"} / directory.id.to_string());
  const auto path = root / relative;
  const auto metadata = path.parent_path() / ".folio-dir.toml";
  const auto first = repository.load_document(document.common.id, relative);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(first));
  expect_document(std::get<core::Document::Snapshot>(first), document);

  document.common.title = "Updated within Directory";
  document.common.modified = modified();
  ASSERT_TRUE(operation_succeeded(repository.update_document(document, relative)));
  const auto updated = repository.load_document(document.common.id, relative);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(updated));
  expect_document(std::get<core::Document::Snapshot>(updated), document);
  const auto bytes_before_metadata_failure = read_bytes(path);

  ASSERT_TRUE(fs::remove(metadata));
  const auto failed_load = repository.load_document(document.common.id, relative);
  ASSERT_TRUE(std::holds_alternative<folio::persistence::FileError>(failed_load));
  EXPECT_EQ(std::get<folio::persistence::FileError>(failed_load).code,
            folio::persistence::FileErrorCode::IoError);
  EXPECT_EQ(std::get<folio::persistence::FileError>(failed_load).system_error,
            std::errc::no_such_file_or_directory);
  document.common.title = "Must not persist without Directory metadata";
  const auto failed_update = repository.update_document(document, relative);
  ASSERT_TRUE(std::holds_alternative<storage::RepositoryMutationError>(failed_update));
  EXPECT_NE(diagnostic(std::get<storage::RepositoryMutationError>(failed_update)).code,
            storage::StorageErrorCode::StaleLocator);
  EXPECT_EQ(read_bytes(path), bytes_before_metadata_failure);
}

TEST_F(NormalRepositoryTest, SuppliedTodoPathBypassesUnrelatedDuplicateId) {
  auto todo = todo_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_todo(todo)));
  const auto locator = repository.locate_record(storage::RecordType::Todo, todo.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(locator));
  const auto todo_path = root / std::get<fs::path>(locator);

  auto unrelated = document_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_document(unrelated)));
  const auto unrelated_locator =
      repository.locate_record(storage::RecordType::Document, unrelated.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(unrelated_locator));
  const auto unrelated_path = root / std::get<fs::path>(unrelated_locator);
  const auto duplicate_path = root / "documents" / "duplicate.md";
  fs::copy_file(unrelated_path, duplicate_path);
  const auto unrelated_bytes = read_bytes(unrelated_path);

  expect_error_code(repository.load_todo(todo.common.id), storage::StorageErrorCode::DuplicateId);
  expect_error_code(repository.update_todo(todo), storage::StorageErrorCode::DuplicateId);
  const auto loaded = repository.load_todo(todo.common.id, std::get<fs::path>(locator));
  ASSERT_TRUE(std::holds_alternative<core::Todo::Snapshot>(loaded));
  expect_todo(std::get<core::Todo::Snapshot>(loaded), todo);

  todo.common.title = "Updated through exact Todo path";
  todo.notes = "Updated exact notes\nCafé";
  todo.common.modified = modified();
  ASSERT_TRUE(operation_succeeded(repository.update_todo(todo, std::get<fs::path>(locator))));
  const auto reloaded = repository.load_todo(todo.common.id, std::get<fs::path>(locator));
  ASSERT_TRUE(std::holds_alternative<core::Todo::Snapshot>(reloaded));
  expect_todo(std::get<core::Todo::Snapshot>(reloaded), todo);
  EXPECT_TRUE(fs::is_regular_file(todo_path));
  EXPECT_EQ(read_bytes(unrelated_path), unrelated_bytes);
  EXPECT_EQ(read_bytes(duplicate_path), unrelated_bytes);
}

TEST_F(NormalRepositoryTest, DirectoryMetadataPreservesUnicodeNameAndPhysicalUuid) {
  core::Directory::Snapshot directory{id("78183823-2574-4bfd-b411-99ed177d3e43"),
                                      storage::DirectoryKind::Document, "旅行 / 筆記"};
  ASSERT_TRUE(operation_succeeded(
      repository.create_directory(storage::DirectoryKind::Document, directory)));
  const auto folder = root / "documents" / directory.id.to_string();
  EXPECT_TRUE(fs::is_directory(folder));
  EXPECT_TRUE(fs::is_regular_file(folder / ".folio-dir.toml"));
  for (const unsigned char byte : folder.filename().string())
    EXPECT_LT(byte, 128);
  const auto loaded = repository.load_directory(storage::DirectoryKind::Document, directory.id);
  ASSERT_TRUE(std::holds_alternative<core::Directory::Snapshot>(loaded));
  EXPECT_EQ(std::get<core::Directory::Snapshot>(loaded).id, directory.id);
  EXPECT_EQ(std::get<core::Directory::Snapshot>(loaded).kind, directory.kind);
  EXPECT_EQ(std::get<core::Directory::Snapshot>(loaded).name, directory.name);

  ASSERT_TRUE(operation_succeeded(
      repository.rename_directory(storage::DirectoryKind::Document, directory.id, "新名稱 café")));
  const auto renamed = repository.load_directory(storage::DirectoryKind::Document, directory.id);
  ASSERT_TRUE(std::holds_alternative<core::Directory::Snapshot>(renamed));
  EXPECT_EQ(std::get<core::Directory::Snapshot>(renamed).kind, directory.kind);
  EXPECT_EQ(std::get<core::Directory::Snapshot>(renamed).name, "新名稱 café");
  EXPECT_TRUE(fs::is_directory(folder));
}

TEST_F(NormalRepositoryTest, DirectoryKindMismatchAndLegacyReadsUseModuleContext) {
  core::Directory::Snapshot directory{id("f7183823-2574-4bfd-b411-99ed177d3e43"),
                                      storage::DirectoryKind::Todo, "Kind check"};
  expect_error_code(repository.create_directory(storage::DirectoryKind::Document, directory),
                    storage::StorageErrorCode::InvalidMetadata);
  EXPECT_FALSE(fs::exists(root / "documents" / directory.id.to_string()));

  directory.kind = storage::DirectoryKind::Document;
  ASSERT_TRUE(operation_succeeded(
      repository.create_directory(storage::DirectoryKind::Document, directory)));
  const auto metadata = root / "documents" / directory.id.to_string() / ".folio-dir.toml";
  const auto decoded = storage::codec::parse_toml(read_bytes(metadata));
  ASSERT_TRUE(std::holds_alternative<toml::table>(decoded));
  auto legacy = std::get<toml::table>(decoded);
  legacy.erase("kind");
  const auto legacy_bytes = storage::codec::serialize_toml(legacy);
  ASSERT_TRUE(std::holds_alternative<std::string>(legacy_bytes));
  ASSERT_NO_FATAL_FAILURE(write_bytes(metadata, std::get<std::string>(legacy_bytes)));
  const auto loaded = repository.load_directory(storage::DirectoryKind::Document, directory.id);
  ASSERT_TRUE(std::holds_alternative<core::Directory::Snapshot>(loaded));
  EXPECT_EQ(std::get<core::Directory::Snapshot>(loaded).kind, storage::DirectoryKind::Document);
  EXPECT_EQ(std::get<core::Directory::Snapshot>(loaded).name, directory.name);

  legacy.insert_or_assign("kind", "Todo");
  const auto conflicting_bytes = storage::codec::serialize_toml(legacy);
  ASSERT_TRUE(std::holds_alternative<std::string>(conflicting_bytes));
  ASSERT_NO_FATAL_FAILURE(write_bytes(metadata, std::get<std::string>(conflicting_bytes)));
  expect_error_code(repository.load_directory(storage::DirectoryKind::Document, directory.id),
                    storage::StorageErrorCode::CodecError);
  expect_error_code(repository.rename_directory(storage::DirectoryKind::Document, directory.id,
                                                "Must not rename"),
                    storage::StorageErrorCode::CodecError);
  EXPECT_EQ(read_bytes(metadata), std::get<std::string>(conflicting_bytes));
}

TEST_F(NormalRepositoryTest, LegacyTodoDirectoryUsesTrustedModuleContext) {
  const core::Directory::Snapshot directory{id("f8183823-2574-4bfd-b411-99ed177d3e43"),
                                            storage::DirectoryKind::Todo, "旧任务"};
  ASSERT_TRUE(
      operation_succeeded(repository.create_directory(storage::DirectoryKind::Todo, directory)));
  const auto metadata = root / "todos" / directory.id.to_string() / ".folio-dir.toml";
  const auto decoded = storage::codec::parse_toml(read_bytes(metadata));
  ASSERT_TRUE(std::holds_alternative<toml::table>(decoded));
  auto legacy = std::get<toml::table>(decoded);
  legacy.erase("kind");
  const auto legacy_bytes = storage::codec::serialize_toml(legacy);
  ASSERT_TRUE(std::holds_alternative<std::string>(legacy_bytes));
  ASSERT_NO_FATAL_FAILURE(write_bytes(metadata, std::get<std::string>(legacy_bytes)));
  const auto loaded = repository.load_directory(storage::DirectoryKind::Todo, directory.id);
  ASSERT_TRUE(std::holds_alternative<core::Directory::Snapshot>(loaded));
  EXPECT_EQ(std::get<core::Directory::Snapshot>(loaded).kind, storage::DirectoryKind::Todo);
  EXPECT_EQ(std::get<core::Directory::Snapshot>(loaded).name, directory.name);
}

TEST_F(NormalRepositoryTest, MovesDocumentAndTodoBetweenRootAndDirectories) {
  const core::Directory::Snapshot document_directory{id("88183823-2574-4bfd-b411-99ed177d3e43"),
                                                     storage::DirectoryKind::Document,
                                                     "Document folder"};
  const core::Directory::Snapshot todo_directory{id("98183823-2574-4bfd-b411-99ed177d3e43"),
                                                 storage::DirectoryKind::Todo, "Todo folder"};
  const core::Directory::Snapshot second_document_directory{
      id("a9183823-2574-4bfd-b411-99ed177d3e43"), storage::DirectoryKind::Document,
      "Second document folder"};
  ASSERT_TRUE(operation_succeeded(
      repository.create_directory(storage::DirectoryKind::Document, document_directory)));
  ASSERT_TRUE(operation_succeeded(
      repository.create_directory(storage::DirectoryKind::Document, second_document_directory)));
  ASSERT_TRUE(operation_succeeded(
      repository.create_directory(storage::DirectoryKind::Todo, todo_directory)));
  auto document = document_snapshot();
  auto todo = todo_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_document(document)));
  ASSERT_TRUE(operation_succeeded(repository.create_todo(todo)));
  const auto document_before =
      repository.locate_record(storage::RecordType::Document, document.common.id);
  const auto todo_before = repository.locate_record(storage::RecordType::Todo, todo.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(document_before));
  ASSERT_TRUE(std::holds_alternative<fs::path>(todo_before));

  ASSERT_TRUE(operation_succeeded(
      storage::move_document(repository, document.common.id, document_directory.id, modified())));
  ASSERT_TRUE(operation_succeeded(
      storage::move_todo(repository, todo.common.id, todo_directory.id, modified())));
  const auto document_in_folder =
      repository.locate_record(storage::RecordType::Document, document.common.id);
  const auto todo_in_folder = repository.locate_record(storage::RecordType::Todo, todo.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(document_in_folder));
  ASSERT_TRUE(std::holds_alternative<fs::path>(todo_in_folder));
  EXPECT_EQ(std::get<fs::path>(document_in_folder).parent_path(),
            fs::path{"documents"} / document_directory.id.to_string());
  EXPECT_EQ(std::get<fs::path>(todo_in_folder).parent_path(),
            fs::path{"todos"} / todo_directory.id.to_string());
  EXPECT_EQ(std::get<fs::path>(document_in_folder).filename(),
            std::get<fs::path>(document_before).filename());
  EXPECT_EQ(std::get<fs::path>(todo_in_folder).filename(),
            std::get<fs::path>(todo_before).filename());
  document.directory_id = document_directory.id;
  todo.directory_id = todo_directory.id;
  document.common.modified = modified();
  todo.common.modified = modified();
  const auto loaded_document = repository.load_document(document.common.id);
  const auto loaded_todo = repository.load_todo(todo.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(loaded_document));
  ASSERT_TRUE(std::holds_alternative<core::Todo::Snapshot>(loaded_todo));
  expect_document(std::get<core::Document::Snapshot>(loaded_document), document);
  expect_todo(std::get<core::Todo::Snapshot>(loaded_todo), todo);

  ASSERT_TRUE(operation_succeeded(storage::move_document(
      repository, document.common.id, second_document_directory.id, modified())));
  const auto document_in_second_folder =
      repository.locate_record(storage::RecordType::Document, document.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(document_in_second_folder));
  EXPECT_EQ(std::get<fs::path>(document_in_second_folder).parent_path(),
            fs::path{"documents"} / second_document_directory.id.to_string());
  EXPECT_EQ(std::get<fs::path>(document_in_second_folder).filename(),
            std::get<fs::path>(document_before).filename());
  document.directory_id = second_document_directory.id;
  const auto document_after_second_move = repository.load_document(document.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(document_after_second_move));
  expect_document(std::get<core::Document::Snapshot>(document_after_second_move), document);

  ASSERT_TRUE(operation_succeeded(
      storage::move_document(repository, document.common.id, std::nullopt, modified())));
  ASSERT_TRUE(operation_succeeded(
      storage::move_todo(repository, todo.common.id, std::nullopt, modified())));
  const auto document_after =
      repository.locate_record(storage::RecordType::Document, document.common.id);
  const auto todo_after = repository.locate_record(storage::RecordType::Todo, todo.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(document_after));
  ASSERT_TRUE(std::holds_alternative<fs::path>(todo_after));
  EXPECT_EQ(std::get<fs::path>(document_after), std::get<fs::path>(document_before));
  EXPECT_EQ(std::get<fs::path>(todo_after), std::get<fs::path>(todo_before));
}

TEST_F(NormalRepositoryTest, RejectsDuplicateIdsAndDuplicatePhysicalPaths) {
  auto document = document_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_document(document)));
  expect_error(repository.create_document(document));
  auto log = log_snapshot();
  log.common.id = document.common.id;
  expect_error(repository.create_log(log));
  const auto loaded = repository.load_document(document.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(loaded));
  expect_document(std::get<core::Document::Snapshot>(loaded), document);
}

TEST_F(NormalRepositoryTest, RejectsDuplicateIdInAnotherPhysicalDirectory) {
  const core::Directory::Snapshot directory{id("b8183823-2574-4bfd-b411-99ed177d3e43"),
                                            storage::DirectoryKind::Document, "Research"};
  ASSERT_TRUE(operation_succeeded(
      repository.create_directory(storage::DirectoryKind::Document, directory)));
  const auto document = document_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_document(document)));
  const auto locator = repository.locate_record(storage::RecordType::Document, document.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(locator));
  const auto original = root / std::get<fs::path>(locator);
  const auto duplicate = root / "documents" / directory.id.to_string() / original.filename();
  fs::copy_file(original, duplicate);
  expect_error(repository.locate_record(storage::RecordType::Document, document.common.id));
  expect_error(repository.load_document(document.common.id));
  EXPECT_EQ(read_bytes(original), read_bytes(duplicate));
}

TEST_F(NormalRepositoryTest, UnrelatedDuplicateStoredIdBlocksOtherEntry) {
  auto original = document_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_document(original)));
  const auto original_locator =
      repository.locate_record(storage::RecordType::Document, original.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(original_locator));
  const auto original_path = root / std::get<fs::path>(original_locator);
  const auto original_bytes = read_bytes(original_path);

  auto duplicate = document_snapshot();
  duplicate.common.id = id("b7183823-2574-4bfd-b411-99ed177d3e43");
  duplicate.common.title = "Unrelated duplicate";
  const auto encoded = core::storage::codec::serialize_markdown(duplicate);
  ASSERT_TRUE(std::holds_alternative<std::string>(encoded));
  const auto first_name = storage::normal_record_filename(
      storage::RecordType::Document, duplicate.common.id, duplicate.common.created.timestamp);
  ASSERT_TRUE(std::holds_alternative<std::string>(first_name));
  const auto first_path = root / "documents" / std::get<std::string>(first_name);
  const auto second_path = root / "documents" / "unrelated-renamed.md";
  ASSERT_NO_FATAL_FAILURE(write_bytes(first_path, std::get<std::string>(encoded)));
  fs::copy_file(first_path, second_path);

  const auto located = repository.locate_record(storage::RecordType::Document, original.common.id);
  ASSERT_TRUE(std::holds_alternative<storage::StorageError>(located));
  EXPECT_EQ(std::get<storage::StorageError>(located).code, storage::StorageErrorCode::DuplicateId);
  const auto loaded = repository.load_document(original.common.id);
  ASSERT_TRUE(std::holds_alternative<storage::StorageError>(loaded));
  EXPECT_EQ(std::get<storage::StorageError>(loaded).code, storage::StorageErrorCode::DuplicateId);
  original.common.title = "Must not update while another ID is duplicated";
  expect_error(repository.update_document(original));
  auto third = document_snapshot();
  third.common.id = id("c7183823-2574-4bfd-b411-99ed177d3e43");
  expect_error(repository.create_document(third));
  EXPECT_EQ(read_bytes(original_path), original_bytes);
  EXPECT_EQ(read_bytes(first_path), read_bytes(second_path));
}

TEST_F(NormalRepositoryTest, StoredIdSurvivesRenamedFilenameUpdateAndMove) {
  const core::Directory::Snapshot directory{id("b9183823-2574-4bfd-b411-99ed177d3e43"),
                                            storage::DirectoryKind::Document, "Destination"};
  ASSERT_TRUE(operation_succeeded(
      repository.create_directory(storage::DirectoryKind::Document, directory)));
  auto stored = document_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_document(stored)));
  const auto original_locator =
      repository.locate_record(storage::RecordType::Document, stored.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(original_locator));
  const auto original_path = root / std::get<fs::path>(original_locator);
  const auto original_bytes = read_bytes(original_path);

  const auto filename_id = id("c9183823-2574-4bfd-b411-99ed177d3e43");
  const auto other_name = storage::normal_record_filename(
      storage::RecordType::Document, filename_id, stored.common.created.timestamp);
  ASSERT_TRUE(std::holds_alternative<std::string>(other_name));
  const auto mismatched_path = original_path.parent_path() / std::get<std::string>(other_name);
  fs::rename(original_path, mismatched_path);
  ASSERT_FALSE(fs::exists(original_path));
  ASSERT_EQ(read_bytes(mismatched_path), original_bytes);

  const auto located = repository.locate_record(storage::RecordType::Document, stored.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(located));
  EXPECT_EQ(root / std::get<fs::path>(located), mismatched_path);
  const auto known_path =
      repository.locate_record(storage::RecordType::Document, std::get<fs::path>(located));
  ASSERT_TRUE(std::holds_alternative<fs::path>(known_path));
  EXPECT_EQ(std::get<fs::path>(known_path), std::get<fs::path>(located));
  const auto loaded = repository.load_document(stored.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(loaded));
  expect_document(std::get<core::Document::Snapshot>(loaded), stored);
  expect_error(repository.locate_record(storage::RecordType::Document, filename_id));
  expect_error(repository.load_document(filename_id));

  expect_error(repository.create_document(stored));
  auto nominal = document_snapshot();
  nominal.common.id = filename_id;
  expect_error(repository.create_document(nominal));
  EXPECT_EQ(read_bytes(mismatched_path), original_bytes);

  stored.common.title = "Updated through stored ID";
  stored.common.modified = modified();
  ASSERT_TRUE(operation_succeeded(repository.update_document(stored)));
  const auto after_update =
      repository.locate_record(storage::RecordType::Document, stored.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(after_update));
  EXPECT_EQ(root / std::get<fs::path>(after_update), mismatched_path);
  const auto updated = repository.load_document(stored.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(updated));
  expect_document(std::get<core::Document::Snapshot>(updated), stored);

  ASSERT_TRUE(operation_succeeded(
      storage::move_document(repository, stored.common.id, directory.id, modified())));
  stored.directory_id = directory.id;
  const auto moved = repository.locate_record(storage::RecordType::Document, stored.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(moved));
  EXPECT_EQ(std::get<fs::path>(moved).filename(), mismatched_path.filename());
  EXPECT_EQ(std::get<fs::path>(moved).parent_path(),
            fs::path{"documents"} / directory.id.to_string());
  const auto moved_snapshot = repository.load_document(stored.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(moved_snapshot));
  expect_document(std::get<core::Document::Snapshot>(moved_snapshot), stored);
  EXPECT_FALSE(fs::exists(original_path));
  EXPECT_FALSE(fs::exists(mismatched_path));

  const auto moved_path = root / std::get<fs::path>(moved);
  const auto arbitrary_path = moved_path.parent_path() / ".notes.tmp-draft.md";
  fs::rename(moved_path, arbitrary_path);
  const auto arbitrary_locator =
      repository.locate_record(storage::RecordType::Document, stored.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(arbitrary_locator));
  EXPECT_EQ(root / std::get<fs::path>(arbitrary_locator), arbitrary_path);
  const auto known_arbitrary = repository.locate_record(storage::RecordType::Document,
                                                        std::get<fs::path>(arbitrary_locator));
  ASSERT_TRUE(std::holds_alternative<fs::path>(known_arbitrary));
  EXPECT_EQ(std::get<fs::path>(known_arbitrary), std::get<fs::path>(arbitrary_locator));
  const auto arbitrary_loaded = repository.load_document(stored.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(arbitrary_loaded));
  expect_document(std::get<core::Document::Snapshot>(arbitrary_loaded), stored);

  stored.common.title = "Updated after basename changed";
  ASSERT_TRUE(operation_succeeded(repository.update_document(stored)));
  const auto after_rename_update =
      repository.locate_record(storage::RecordType::Document, stored.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(after_rename_update));
  EXPECT_EQ(root / std::get<fs::path>(after_rename_update), arbitrary_path);
  const auto updated_after_rename = repository.load_document(stored.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(updated_after_rename));
  expect_document(std::get<core::Document::Snapshot>(updated_after_rename), stored);

  const auto duplicate_path = arbitrary_path.parent_path() / "duplicate.md";
  fs::copy_file(arbitrary_path, duplicate_path);
  expect_error(repository.locate_record(storage::RecordType::Document, stored.common.id));
  expect_error(repository.load_document(stored.common.id));
  EXPECT_EQ(read_bytes(arbitrary_path), read_bytes(duplicate_path));
}

TEST_F(NormalRepositoryTest, OldIdCannotOverwriteDifferentEntryAtSamePath) {
  auto original = document_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_document(original)));
  const auto locator = repository.locate_record(storage::RecordType::Document, original.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(locator));
  const auto path = root / std::get<fs::path>(locator);

  auto injected = document_snapshot();
  injected.common.id = id("c7183823-2574-4bfd-b411-99ed177d3e43");
  injected.common.title = "Different stored ID";
  const auto encoded = core::storage::codec::serialize_markdown(injected);
  ASSERT_TRUE(std::holds_alternative<std::string>(encoded));
  const auto injected_bytes = std::get<std::string>(encoded);
  ASSERT_NO_FATAL_FAILURE(write_bytes(path, injected_bytes));

  expect_error(repository.locate_record(storage::RecordType::Document, original.common.id));
  expect_error(repository.load_document(original.common.id));
  const auto by_stored_id =
      repository.locate_record(storage::RecordType::Document, injected.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(by_stored_id));
  EXPECT_EQ(std::get<fs::path>(by_stored_id), std::get<fs::path>(locator));
  const auto by_known_path =
      repository.locate_record(storage::RecordType::Document, std::get<fs::path>(locator));
  ASSERT_TRUE(std::holds_alternative<fs::path>(by_known_path));
  EXPECT_EQ(std::get<fs::path>(by_known_path), std::get<fs::path>(locator));
  const auto loaded = repository.load_document(injected.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(loaded));
  expect_document(std::get<core::Document::Snapshot>(loaded), injected);
  original.common.title = "Must not overwrite";
  original.common.modified = modified();
  expect_error(repository.update_document(original));
  expect_error(repository.create_document(injected));
  expect_error(repository.create_document(original));
  EXPECT_EQ(read_bytes(path), injected_bytes);
}

TEST_F(NormalRepositoryTest, IgnoresNonformalFilesAndRejectsThemAsKnownPaths) {
  const auto document = document_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_document(document)));
  const auto locator = repository.locate_record(storage::RecordType::Document, document.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(locator));
  const auto formal_path = root / std::get<fs::path>(locator);
  const auto formal_bytes = read_bytes(formal_path);
  const auto duplicate_text_path = root / "documents" / "copied-entry.txt";
  const auto malformed_text_path = root / "documents" / "malformed.txt";
  ASSERT_NO_FATAL_FAILURE(write_bytes(duplicate_text_path, formal_bytes));
  ASSERT_NO_FATAL_FAILURE(write_bytes(malformed_text_path, "not valid TOML or Markdown"));

  const auto still_located =
      repository.locate_record(storage::RecordType::Document, document.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(still_located));
  EXPECT_EQ(std::get<fs::path>(still_located), std::get<fs::path>(locator));
  const auto loaded = repository.load_document(document.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(loaded));
  expect_document(std::get<core::Document::Snapshot>(loaded), document);
  expect_error(repository.locate_record(storage::RecordType::Document,
                                        fs::path{"documents/copied-entry.txt"}));
  expect_error(
      repository.locate_record(storage::RecordType::Document, fs::path{"documents/malformed.txt"}));

  auto other = document_snapshot();
  other.common.id = id("d7183823-2574-4bfd-b411-99ed177d3e43");
  ASSERT_TRUE(operation_succeeded(repository.create_document(other)));
  EXPECT_EQ(read_bytes(formal_path), formal_bytes);
  EXPECT_EQ(read_bytes(duplicate_text_path), formal_bytes);
  EXPECT_EQ(read_bytes(malformed_text_path), "not valid TOML or Markdown");
}

TEST_F(NormalRepositoryTest, RejectsMissingOrInvalidDirectoryMetadataAndReferences) {
  const core::Directory::Snapshot directory{id("a8183823-2574-4bfd-b411-99ed177d3e43"),
                                            storage::DirectoryKind::Document, "Research"};
  auto document = document_snapshot();
  document.directory_id = directory.id;
  expect_error(repository.create_document(document));
  ASSERT_TRUE(operation_succeeded(
      repository.create_directory(storage::DirectoryKind::Document, directory)));
  const auto metadata = root / "documents" / directory.id.to_string() / ".folio-dir.toml";
  const auto original_metadata = read_bytes(metadata);
  ASSERT_TRUE(fs::remove(metadata));
  expect_error(repository.load_directory(storage::DirectoryKind::Document, directory.id));
  expect_error(repository.create_document(document));
  ASSERT_NO_FATAL_FAILURE(write_bytes(metadata, "schema_version = 1\nname = 'missing id'\n"));
  expect_error(repository.load_directory(storage::DirectoryKind::Document, directory.id));
  expect_error(repository.create_document(document));
  auto wrong_id_metadata = original_metadata;
  const auto id_position = wrong_id_metadata.find(directory.id.to_string());
  ASSERT_NE(id_position, std::string::npos);
  wrong_id_metadata.replace(id_position, directory.id.to_string().size(),
                            "c8183823-2574-4bfd-b411-99ed177d3e43");
  ASSERT_NO_FATAL_FAILURE(write_bytes(metadata, wrong_id_metadata));
  expect_error(repository.load_directory(storage::DirectoryKind::Document, directory.id));
  expect_error(repository.create_document(document));
  ASSERT_NO_FATAL_FAILURE(write_bytes(metadata, original_metadata));
  ASSERT_TRUE(operation_succeeded(repository.create_document(document)));
  const auto loaded = repository.load_document(document.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(loaded));
  EXPECT_EQ(std::get<core::Document::Snapshot>(loaded).directory_id, directory.id);

  const auto locator = repository.locate_record(storage::RecordType::Document, document.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(locator));
  const auto entry_path = root / std::get<fs::path>(locator);
  const auto entry_bytes = read_bytes(entry_path);
  ASSERT_NO_FATAL_FAILURE(write_bytes(metadata, wrong_id_metadata));
  expect_error(repository.load_directory(storage::DirectoryKind::Document, directory.id));
  expect_error(repository.locate_record(storage::RecordType::Document, document.common.id));
  expect_error(repository.load_document(document.common.id));
  expect_error(repository.rename_directory(storage::DirectoryKind::Document, directory.id,
                                           "Must not rename"));
  auto other_document = document_snapshot();
  other_document.common.id = id("f9183823-2574-4bfd-b411-99ed177d3e43");
  other_document.directory_id.reset();
  expect_error(repository.create_document(other_document));
  EXPECT_EQ(read_bytes(entry_path), entry_bytes);
  EXPECT_EQ(read_bytes(metadata), wrong_id_metadata);
}

TEST_F(NormalRepositoryTest, RejectsDirectoryReferenceFromWrongEntryModule) {
  const core::Directory::Snapshot todo_directory{id("d8183823-2574-4bfd-b411-99ed177d3e43"),
                                                 storage::DirectoryKind::Todo, "Todo only"};
  ASSERT_TRUE(operation_succeeded(
      repository.create_directory(storage::DirectoryKind::Todo, todo_directory)));
  auto document = document_snapshot();
  document.directory_id = todo_directory.id;
  expect_error(repository.create_document(document));
  EXPECT_FALSE(fs::exists(root / "documents" / todo_directory.id.to_string()));
}

TEST_F(NormalRepositoryTest, RejectsMalformedEntryWithoutReplacingItsBytes) {
  auto todo = todo_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_todo(todo)));
  const auto locator = repository.locate_record(storage::RecordType::Todo, todo.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(locator));
  const auto path = root / std::get<fs::path>(locator);
  const std::string malformed = "schema_version = 1\ninvalid = [";
  ASSERT_NO_FATAL_FAILURE(write_bytes(path, malformed));
  expect_error(repository.load_todo(todo.common.id));
  todo.common.title = "Must not overwrite malformed source";
  expect_error(repository.update_todo(todo));
  EXPECT_EQ(read_bytes(path), malformed);
}

TEST_F(NormalRepositoryTest, RejectsTraversalAndSymbolicLinkEscape) {
  expect_error(repository.locate_record(storage::RecordType::Document, fs::path{"../outside.md"}));
  expect_error(repository.locate_record(storage::RecordType::Document,
                                        fs::path{"documents/../logs/entry.md"}));

  const auto outside = temporary.path() / "outside";
  ASSERT_TRUE(fs::create_directory(outside));
  ASSERT_TRUE(fs::create_directory(root));
  std::error_code ec;
  fs::create_directory_symlink(outside, root / "documents", ec);
  if (ec) GTEST_SKIP() << "Cannot create a directory symlink: " << ec.message();
  expect_error(repository.create_document(document_snapshot()));
  EXPECT_TRUE(fs::is_empty(outside));
}

TEST_F(NormalRepositoryTest, RejectsSymbolicLinkEntry) {
  auto document = document_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_document(document)));
  const auto locator = repository.locate_record(storage::RecordType::Document, document.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(locator));
  const auto entry_path = root / std::get<fs::path>(locator);
  const auto outside_file = temporary.path() / "outside.md";
  ASSERT_NO_FATAL_FAILURE(write_bytes(outside_file, "outside original"));
  const auto saved_entry = read_bytes(entry_path);
  ASSERT_TRUE(fs::remove(entry_path));
  std::error_code ec;
  fs::create_symlink(outside_file, entry_path, ec);
  if (ec) GTEST_SKIP() << "Cannot create a file symlink: " << ec.message();
  expect_error(repository.load_document(document.common.id));
  document.common.title = "Must not escape";
  expect_error(repository.update_document(document));
  EXPECT_EQ(read_bytes(outside_file), "outside original");
  EXPECT_EQ(read_bytes(entry_path), "outside original");
  EXPECT_NE(saved_entry, read_bytes(outside_file));
}

TEST_F(NormalRepositoryTest, RejectsSymbolicLinkChildDirectory) {
  const core::Directory::Snapshot directory{id("e8183823-2574-4bfd-b411-99ed177d3e43"),
                                            storage::DirectoryKind::Document, "Child"};
  ASSERT_TRUE(operation_succeeded(
      repository.create_directory(storage::DirectoryKind::Document, directory)));
  const auto child = root / "documents" / directory.id.to_string();
  const auto outside_child = temporary.path() / "outside-child";
  fs::rename(child, outside_child);
  std::error_code ec;
  fs::create_directory_symlink(outside_child, child, ec);
  if (ec) GTEST_SKIP() << "Cannot create a directory symlink: " << ec.message();
  auto another_document = document_snapshot();
  another_document.common.id = id("f8183823-2574-4bfd-b411-99ed177d3e43");
  another_document.directory_id = directory.id;
  expect_error(repository.create_document(another_document));
  std::set<fs::path> outside_names;
  for (const auto& item : fs::directory_iterator(outside_child)) {
    outside_names.insert(item.path().filename());
  }
  EXPECT_EQ(outside_names, std::set<fs::path>{".folio-dir.toml"});
}

TEST_F(NormalRepositoryTest, FailedAtomicUpdatePreservesExistingBytesAndSnapshot) {
  auto document = document_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_document(document)));
  const auto locator = repository.locate_record(storage::RecordType::Document, document.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(locator));
  const auto path = root / std::get<fs::path>(locator);
  const auto original_bytes = read_bytes(path);
  const auto pending = path.parent_path() / ("." + path.filename().string() + ".tmp-" +
                                             core::Id::generate().to_string());
  ASSERT_NO_FATAL_FAILURE(write_bytes(pending, original_bytes));
  const auto while_pending =
      repository.locate_record(storage::RecordType::Document, document.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(while_pending));
  EXPECT_EQ(std::get<fs::path>(while_pending), std::get<fs::path>(locator));
  const auto loaded_while_pending = repository.load_document(document.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(loaded_while_pending));
  expect_document(std::get<core::Document::Snapshot>(loaded_while_pending), document);
  document.common.title = "Should not persist";
  document.content = "new body";
  document.common.modified = modified();
  expect_error(repository.update_document(document));
  EXPECT_EQ(read_bytes(path), original_bytes);
  EXPECT_EQ(read_bytes(pending), original_bytes);
  std::set<fs::path> siblings;
  for (const auto& item : fs::directory_iterator(path.parent_path())) {
    siblings.insert(item.path().filename());
  }
  EXPECT_EQ(siblings, (std::set<fs::path>{path.filename(), pending.filename()}));
  const auto loaded = repository.load_document(document.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(loaded));
  EXPECT_EQ(std::get<core::Document::Snapshot>(loaded).common.title, "Document café");
}

TEST_F(NormalRepositoryTest, CompatibleExtensionsLoadButCannotBeRewritten) {
  const auto log = log_snapshot();
  const auto document = document_snapshot();
  const auto todo = todo_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_log(log)));
  ASSERT_TRUE(operation_succeeded(repository.create_document(document)));
  ASSERT_TRUE(operation_succeeded(repository.create_todo(todo)));
  for (const auto type :
       {core::RecordType::Log, core::RecordType::Document, core::RecordType::Todo}) {
    const auto entry_id = type == core::RecordType::Log        ? log.common.id
                          : type == core::RecordType::Document ? document.common.id
                                                               : todo.common.id;
    const auto located = repository.locate_record(type, entry_id);
    ASSERT_TRUE(std::holds_alternative<fs::path>(located));
    const auto locator = std::get<fs::path>(located);
    const auto path = root / locator;
    auto text = read_bytes(path);
    // Place the extension in the document's top-level table for either format.
    text.insert(type == core::RecordType::Todo ? 0 : 4, "future_property = true\n");
    ASSERT_NO_FATAL_FAILURE(write_bytes(path, text));
    std::variant<std::monostate, storage::RepositoryMutationError> result;
    if (type == core::RecordType::Log) {
      EXPECT_TRUE(
          std::holds_alternative<core::Log::Snapshot>(repository.load_log(log.common.id, locator)));
      result = repository.update_log(log, locator);
    } else if (type == core::RecordType::Document) {
      EXPECT_TRUE(std::holds_alternative<core::Document::Snapshot>(
          repository.load_document(document.common.id, locator)));
      result = repository.update_document(document, locator);
      expect_error_code(storage::move_document(repository, document.common.id, std::nullopt,
                                               modified(), {}, locator),
                        storage::StorageErrorCode::WriteProtected);
    } else {
      EXPECT_TRUE(std::holds_alternative<core::Todo::Snapshot>(
          repository.load_todo(todo.common.id, locator)));
      result = repository.update_todo(todo, locator);
      expect_error_code(
          storage::move_todo(repository, todo.common.id, std::nullopt, modified(), {}, locator),
          storage::StorageErrorCode::WriteProtected);
    }
    expect_error_code(result, storage::StorageErrorCode::WriteProtected);
    const auto& error = std::get<storage::RepositoryMutationError>(result);
    EXPECT_EQ(error.stage, storage::MutationFailureStage::BeforeAuthoritativeChange);
    EXPECT_EQ(error.evidence.write, storage::PersistenceObservation::NotAttempted);
    EXPECT_EQ(read_bytes(path), text);
  }
}

TEST_F(NormalRepositoryTest, DirectoryExtensionProtectsRenameAndPreservesBytes) {
  const core::Directory::Snapshot directory{core::Id::generate(), core::DirectoryKind::Document,
                                            "Work"};
  ASSERT_TRUE(operation_succeeded(repository.create_directory(directory.kind, directory)));
  const auto path = root / "documents" / directory.id.to_string() / ".folio-dir.toml";
  const auto text = "future_property = true\n" + read_bytes(path);
  ASSERT_NO_FATAL_FAILURE(write_bytes(path, text));
  EXPECT_TRUE(std::holds_alternative<core::Directory::Snapshot>(
      repository.load_directory(directory.kind, directory.id)));
  expect_error_code(repository.rename_directory(directory.kind, directory.id, "New name"),
                    storage::StorageErrorCode::WriteProtected);
  EXPECT_EQ(read_bytes(path), text);
}

TEST_F(NormalRepositoryTest, DifferentVersionWithSupportedFieldsCanBeLoadedAndUpdated) {
  auto document = document_snapshot();
  ASSERT_TRUE(operation_succeeded(repository.create_document(document)));
  const auto located = repository.locate_record(core::RecordType::Document, document.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(located));
  const auto locator = std::get<fs::path>(located);
  const auto path = root / locator;
  auto text = read_bytes(path);
  const auto version = text.find("schema_version = 1");
  ASSERT_NE(version, std::string::npos);
  text.replace(version, std::string{"schema_version = 1"}.size(), "schema_version = 2");
  ASSERT_NO_FATAL_FAILURE(write_bytes(path, text));
  EXPECT_TRUE(std::holds_alternative<core::Document::Snapshot>(
      repository.load_document(document.common.id, locator)));
  document.common.title = "Updated";
  ASSERT_TRUE(operation_succeeded(repository.update_document(document, locator)));
  EXPECT_NE(read_bytes(path).find("schema_version = 1"), std::string::npos);
}

} // namespace
