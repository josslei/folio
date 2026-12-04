#include <folio/persistence/persistence.hpp>
#include "error_test_helpers.hpp"
#include "storage/index_codec.hpp"
#include "storage/codec.hpp"
#include "storage/metadata_catalog.hpp"
#include "storage/normal_repository.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace {
namespace fs = std::filesystem;
namespace core = folio::core;
namespace storage = folio::core::storage;

class CatalogRebuildTest : public testing::Test {
protected:
  CatalogRebuildTest() {
    bool reserved = false;
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
      sandbox = fs::temp_directory_path() /
                ("folio-catalog-rebuild-test-" + core::Id::generate().to_string());
      if (fs::create_directory(sandbox)) {
        reserved = true;
        break;
      }
    }
    if (!reserved) throw std::runtime_error("Could not reserve test directory");
    sandbox = fs::canonical(sandbox);
    root = sandbox / "normal";
  }
  ~CatalogRebuildTest() override {
    std::error_code ignored;
    fs::remove_all(sandbox, ignored);
  }
  fs::path sandbox;
  fs::path root;

  static core::Id id(const char* value) {
    const auto parsed = core::Id::parse(value);
    if (!parsed) throw std::runtime_error("Invalid test UUID");
    return *parsed;
  }
  static core::TimestampContext when() {
    return {core::Timestamp{std::chrono::duration_cast<core::Timestamp::duration>(
                std::chrono::seconds{1800000000} + std::chrono::nanoseconds{123456000})},
            "Asia/Shanghai", "上海"};
  }
  static core::Log::Snapshot log() {
    return {id("17183823-2574-4bfd-b411-99ed177d3e43"),
            when(),
            when(),
            "旅程 Log",
            "private body",
            {{std::chrono::year{2027} / 2 / 3}, "UTC", "東京"},
            {{"daily"}, {"旅行"}},
            core::Privacy::Normal};
  }
  static core::Document::Snapshot document(std::optional<core::Id> directory = std::nullopt) {
    return {id("27183823-2574-4bfd-b411-99ed177d3e43"),
            when(),
            when(),
            "Café Document",
            "private body",
            {{"research"}},
            directory,
            core::Privacy::Normal};
  }
  static core::Todo::Snapshot todo(std::optional<core::Id> directory = std::nullopt) {
    return {id("37183823-2574-4bfd-b411-99ed177d3e43"),
            when(),
            when(),
            "計画 Todo",
            "private notes",
            core::TodoStatus::Pending,
            core::TodoPriority::High,
            core::DueDate{core::TimestampContext{core::Timestamp{std::chrono::seconds{1900000000}},
                                                 "UTC", std::nullopt}},
            directory,
            core::Privacy::Normal,
            {{"Book train", false}}};
  }
  static core::Directory::Snapshot document_directory() {
    return {id("47183823-2574-4bfd-b411-99ed177d3e43"), core::DirectoryKind::Document,
            "研究 / Café"};
  }
  static core::Directory::Snapshot todo_directory() {
    return {id("57183823-2574-4bfd-b411-99ed177d3e43"), core::DirectoryKind::Todo, "任务"};
  }
  static std::string bytes(const fs::path& file) {
    std::ifstream stream(file, std::ios::binary);
    if (!stream) throw std::runtime_error("Could not read test file");
    return {std::istreambuf_iterator<char>{stream}, std::istreambuf_iterator<char>{}};
  }
  static void write(const fs::path& file, const std::string& content) {
    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    ASSERT_TRUE(stream.is_open());
    stream.write(content.data(), static_cast<std::streamsize>(content.size()));
    stream.close();
    ASSERT_FALSE(stream.fail());
  }
  static void replace_in_file(const fs::path& file, const std::string& from,
                              const std::string& to) {
    auto text = bytes(file);
    const auto position = text.find(from);
    ASSERT_NE(position, std::string::npos);
    text.replace(position, from.size(), to);
    ASSERT_NO_FATAL_FAILURE(write(file, text));
  }
  static void error_code(const storage::StorageResult<storage::NormalRepositoryScanResult>& result,
                         auto code) {
    ASSERT_FALSE(std::holds_alternative<storage::NormalRepositoryScanResult>(result));
    std::visit(
        [&](const auto& value) {
          using Value = std::decay_t<decltype(value)>;
          if constexpr (!std::is_same_v<Value, storage::NormalRepositoryScanResult>)
            EXPECT_EQ(folio::testing::diagnostic(value).code, code);
        },
        result);
  }
};

TEST_F(CatalogRebuildTest, MissingRootEnumeratesEmptyWithoutWritingAnything) {
  storage::NormalRepository repository{root};
  const auto result = repository.scan();
  ASSERT_TRUE(std::holds_alternative<storage::NormalRepositoryScanResult>(result));
  const auto& inventory = std::get<storage::NormalRepositoryScanResult>(result);
  EXPECT_TRUE(inventory.logs.empty());
  EXPECT_TRUE(inventory.documents.empty());
  EXPECT_TRUE(inventory.todos.empty());
  EXPECT_TRUE(inventory.directories.empty());
  EXPECT_TRUE(inventory.diagnostics.empty());
  EXPECT_FALSE(fs::exists(root));
  ASSERT_TRUE(fs::create_directory(root));
  const auto existing = repository.scan();
  ASSERT_TRUE(std::holds_alternative<storage::NormalRepositoryScanResult>(existing));
  EXPECT_TRUE(std::get<storage::NormalRepositoryScanResult>(existing).logs.empty());
  EXPECT_TRUE(std::get<storage::NormalRepositoryScanResult>(existing).documents.empty());
  EXPECT_TRUE(std::get<storage::NormalRepositoryScanResult>(existing).todos.empty());
  EXPECT_TRUE(std::get<storage::NormalRepositoryScanResult>(existing).directories.empty());
  EXPECT_TRUE(fs::is_empty(root));
}

TEST_F(CatalogRebuildTest, EnumeratesCompleteMetadataAndActualRenamedLocators) {
  storage::NormalRepository repository{root};
  const auto md = document_directory();
  const auto td = todo_directory();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      repository.create_directory(core::DirectoryKind::Document, md)));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      repository.create_directory(core::DirectoryKind::Todo, td)));
  const auto l = log();
  const auto m = document(md.id);
  const auto t = todo(td.id);
  auto root_document = document();
  root_document.common.id = id("67183823-2574-4bfd-b411-99ed177d3e43");
  auto root_todo = todo();
  root_todo.common.id = id("77183823-2574-4bfd-b411-99ed177d3e43");
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_log(l)));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_document(m)));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_todo(t)));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_document(root_document)));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_todo(root_todo)));
  const auto root_document_path =
      repository.locate_record(storage::RecordType::Document, root_document.common.id);
  const auto root_todo_path =
      repository.locate_record(storage::RecordType::Todo, root_todo.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(root_document_path));
  ASSERT_TRUE(std::holds_alternative<fs::path>(root_todo_path));
  const auto log_locator = repository.locate_record(storage::RecordType::Log, l.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(log_locator));
  const fs::path renamed_log{"logs/manual-name.md"};
  fs::rename(root / std::get<fs::path>(log_locator), root / renamed_log);
  const auto document_locator =
      repository.locate_record(storage::RecordType::Document, m.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(document_locator));
  const fs::path renamed_document =
      fs::path{"documents"} / md.id.to_string() / "draft.tmp-not-atomic.md";
  fs::rename(root / std::get<fs::path>(document_locator), root / renamed_document);
  const auto todo_locator = repository.locate_record(storage::RecordType::Todo, t.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(todo_locator));
  const fs::path renamed_todo = fs::path{"todos"} / td.id.to_string() / "manual.toml";
  fs::rename(root / std::get<fs::path>(todo_locator), root / renamed_todo);
  const auto before_log = bytes(root / renamed_log);
  const auto before_document = bytes(root / renamed_document);
  const auto before_todo = bytes(root / renamed_todo);
  const auto before_document_directory =
      bytes(root / "documents" / md.id.to_string() / ".folio-dir.toml");
  const auto before_todo_directory = bytes(root / "todos" / td.id.to_string() / ".folio-dir.toml");

  const auto result = repository.scan();
  ASSERT_TRUE(std::holds_alternative<storage::NormalRepositoryScanResult>(result));
  const auto& inventory = std::get<storage::NormalRepositoryScanResult>(result);
  ASSERT_EQ(inventory.logs.size(), 1U);
  ASSERT_EQ(inventory.documents.size(), 2U);
  ASSERT_EQ(inventory.todos.size(), 2U);
  ASSERT_EQ(inventory.directories.size(), 2U);
  EXPECT_TRUE(inventory.diagnostics.empty());
  storage::MetadataCatalog catalog;
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.replace_metadata({inventory.logs.begin(), inventory.logs.end()},
                               {inventory.documents.begin(), inventory.documents.end()},
                               {inventory.todos.begin(), inventory.todos.end()},
                               {inventory.directories.begin(), inventory.directories.end()})));
  EXPECT_TRUE(catalog.unpersisted());
  storage::MetadataCatalog expected;
  ASSERT_TRUE(std::holds_alternative<std::monostate>(expected.insert_directory(
      storage::metadata_from(md, fs::path{"documents"} / md.id.to_string()))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(expected.insert_directory(
      storage::metadata_from(td, fs::path{"todos"} / td.id.to_string()))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      expected.insert_record(storage::metadata_from(l, renamed_log))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      expected.insert_record(storage::metadata_from(m, renamed_document))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      expected.insert_record(storage::metadata_from(t, renamed_todo))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(expected.insert_record(
      storage::metadata_from(root_document, std::get<fs::path>(root_document_path)))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(expected.insert_record(
      storage::metadata_from(root_todo, std::get<fs::path>(root_todo_path)))));
  const auto encoded_actual = storage::index_codec::encode_index(catalog);
  const auto encoded_expected = storage::index_codec::encode_index(expected);
  ASSERT_TRUE(std::holds_alternative<std::string>(encoded_actual));
  ASSERT_TRUE(std::holds_alternative<std::string>(encoded_expected));
  EXPECT_EQ(std::get<std::string>(encoded_actual), std::get<std::string>(encoded_expected));
  const auto loaded_log = catalog.read_view().find_record(l.common.id);
  ASSERT_TRUE(loaded_log.has_value());
  const auto& log_metadata = std::get<storage::LogMetadata>(*loaded_log);
  EXPECT_EQ(log_metadata.relative_path, renamed_log);
  EXPECT_EQ(log_metadata.metadata.title, l.common.title);
  EXPECT_EQ(log_metadata.metadata.tags, l.common.tags);
  EXPECT_EQ(log_metadata.metadata.created.timestamp, l.common.created.timestamp);
  EXPECT_EQ(log_metadata.metadata.created.timezone, l.common.created.timezone);
  EXPECT_EQ(log_metadata.metadata.created.location, l.common.created.location);
  EXPECT_EQ(log_metadata.metadata.log_date.date, l.log_date.date);
  const auto loaded_document = catalog.read_view().find_record(m.common.id);
  ASSERT_TRUE(loaded_document.has_value());
  const auto& document_metadata = std::get<storage::DocumentMetadata>(*loaded_document);
  EXPECT_EQ(document_metadata.relative_path, renamed_document);
  EXPECT_EQ(document_metadata.metadata.directory_id, md.id);
  EXPECT_EQ(document_metadata.metadata.title, m.common.title);
  const auto loaded_todo = catalog.read_view().find_record(t.common.id);
  ASSERT_TRUE(loaded_todo.has_value());
  const auto& todo_metadata = std::get<storage::TodoMetadata>(*loaded_todo);
  EXPECT_EQ(todo_metadata.relative_path, renamed_todo);
  EXPECT_EQ(todo_metadata.metadata.directory_id, td.id);
  EXPECT_EQ(todo_metadata.metadata.title, t.common.title);
  EXPECT_EQ(todo_metadata.metadata.status, t.status);
  EXPECT_EQ(todo_metadata.metadata.priority, t.priority);
  EXPECT_EQ(todo_metadata.metadata.due_date.has_value(), t.due_date.has_value());
  EXPECT_EQ(catalog.read_view().list_root(storage::RecordType::Log).records.size(), 1U);
  EXPECT_EQ(catalog.read_view().list_root(storage::RecordType::Document).directories.size(), 1U);
  EXPECT_EQ(catalog.read_view().list_root(storage::RecordType::Todo).directories.size(), 1U);
  EXPECT_EQ(catalog.read_view().list_root(storage::RecordType::Document).records.size(), 1U);
  EXPECT_EQ(catalog.read_view().list_root(storage::RecordType::Todo).records.size(), 1U);
  EXPECT_EQ(std::get<std::vector<storage::RecordMetadata>>(
                catalog.read_view().list_directory(core::DirectoryKind::Document, md.id))
                .size(),
            1U);
  EXPECT_EQ(std::get<std::vector<storage::RecordMetadata>>(
                catalog.read_view().list_directory(core::DirectoryKind::Todo, td.id))
                .size(),
            1U);
  EXPECT_EQ(bytes(root / renamed_log), before_log);
  EXPECT_EQ(bytes(root / renamed_document), before_document);
  EXPECT_EQ(bytes(root / renamed_todo), before_todo);
  EXPECT_EQ(bytes(root / "documents" / md.id.to_string() / ".folio-dir.toml"),
            before_document_directory);
  EXPECT_EQ(bytes(root / "todos" / td.id.to_string() / ".folio-dir.toml"), before_todo_directory);
  EXPECT_FALSE(fs::exists(sandbox / "state"));
}

TEST_F(CatalogRebuildTest, AtomicTemporariesAreIgnoredAndUnrelatedObjectsDiagnosed) {
  storage::NormalRepository repository{root};
  const auto l = log();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_log(l)));
  const auto locator = repository.locate_record(storage::RecordType::Log, l.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(locator));
  const auto formal = root / std::get<fs::path>(locator);
  const auto pending = formal.parent_path() / ("." + formal.filename().string() + ".tmp-" +
                                               core::Id::generate().to_string());
  ASSERT_NO_FATAL_FAILURE(write(pending, bytes(formal)));
  ASSERT_NO_FATAL_FAILURE(write(root / "logs" / "unrelated.txt", "not an Entry"));
  ASSERT_TRUE(fs::create_directory(root / "logs" / "unrelated-folder"));
  const auto result = repository.scan();
  ASSERT_TRUE(std::holds_alternative<storage::NormalRepositoryScanResult>(result));
  const auto& inventory = std::get<storage::NormalRepositoryScanResult>(result);
  EXPECT_EQ(inventory.logs.size(), 1U);
  EXPECT_TRUE(inventory.documents.empty());
  EXPECT_TRUE(inventory.todos.empty());
  EXPECT_EQ(inventory.diagnostics.size(), 2U);
  for (const auto& diagnostic : inventory.diagnostics) {
    EXPECT_FALSE(diagnostic.path.empty());
    EXPECT_NE(diagnostic.path, pending);
  }
  EXPECT_EQ(bytes(pending), bytes(formal));
}

TEST_F(CatalogRebuildTest, DuplicateStoredIdentityIsFatalEvenUnderDifferentFilenames) {
  storage::NormalRepository repository{root};
  const auto l = log();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_log(l)));
  const auto locator = repository.locate_record(storage::RecordType::Log, l.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(locator));
  const auto original = root / std::get<fs::path>(locator);
  const auto duplicate = root / "logs" / "other.md";
  ASSERT_NO_FATAL_FAILURE(write(duplicate, bytes(original)));
  error_code(repository.scan(), storage::StorageErrorCode::DuplicateId);
  EXPECT_EQ(bytes(duplicate), bytes(original));
}

TEST_F(CatalogRebuildTest, MalformedFormalAndMissingDirectoryMetadataAreFatal) {
  storage::NormalRepository repository{root};
  ASSERT_TRUE(fs::create_directories(root / "logs"));
  const auto malformed = root / "logs" / "bad.md";
  ASSERT_NO_FATAL_FAILURE(write(malformed, "invalid front matter"));
  error_code(repository.scan(), storage::StorageErrorCode::CodecError);
  ASSERT_TRUE(fs::remove(malformed));
  const auto md = document_directory();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      repository.create_directory(core::DirectoryKind::Document, md)));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_document(document(md.id))));
  const auto metadata = root / "documents" / md.id.to_string() / ".folio-dir.toml";
  ASSERT_TRUE(fs::remove(metadata));
  const auto failure = repository.scan();
  ASSERT_TRUE(std::holds_alternative<folio::persistence::FileError>(failure));
  EXPECT_EQ(std::get<folio::persistence::FileError>(failure).system_error,
            std::errc::no_such_file_or_directory);
  EXPECT_FALSE(fs::exists(metadata));
}

TEST_F(CatalogRebuildTest, DirectorySchemaKindAndIdentityErrorsAreFatal) {
  storage::NormalRepository repository{root};
  const auto md = document_directory();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      repository.create_directory(core::DirectoryKind::Document, md)));
  const auto metadata = root / "documents" / md.id.to_string() / ".folio-dir.toml";
  const auto original = bytes(metadata);
  ASSERT_NO_FATAL_FAILURE(replace_in_file(metadata, "schema_version = 1", "schema_version = 0"));
  error_code(repository.scan(), storage::StorageErrorCode::CodecError);
  ASSERT_NO_FATAL_FAILURE(write(metadata, original));
  ASSERT_NO_FATAL_FAILURE(replace_in_file(metadata, "kind = 'Document'", "kind = 'Todo'"));
  error_code(repository.scan(), storage::StorageErrorCode::CodecError);
  ASSERT_NO_FATAL_FAILURE(write(metadata, original));
  ASSERT_NO_FATAL_FAILURE(replace_in_file(metadata, md.id.to_string(),
                                          id("67183823-2574-4bfd-b411-99ed177d3e43").to_string()));
  const auto mismatch = repository.scan();
  ASSERT_TRUE(std::holds_alternative<storage::StorageError>(mismatch));
  ASSERT_NO_FATAL_FAILURE(write(metadata, original));

  auto td = todo_directory();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      repository.create_directory(core::DirectoryKind::Todo, td)));
  const auto old_todo_folder = root / "todos" / td.id.to_string();
  const auto duplicate_folder = root / "todos" / md.id.to_string();
  fs::rename(old_todo_folder, duplicate_folder);
  ASSERT_NO_FATAL_FAILURE(
      replace_in_file(duplicate_folder / ".folio-dir.toml", td.id.to_string(), md.id.to_string()));
  error_code(repository.scan(), storage::StorageErrorCode::DuplicateId);
}

TEST_F(CatalogRebuildTest, EntrySchemaAndPhysicalDirectoryMembershipAreValidated) {
  storage::NormalRepository repository{root};
  const auto l = log();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_log(l)));
  const auto locator = repository.locate_record(storage::RecordType::Log, l.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(locator));
  const auto log_path = root / std::get<fs::path>(locator);
  const auto original = bytes(log_path);
  ASSERT_NO_FATAL_FAILURE(replace_in_file(log_path, "schema_version = 1", "schema_version = 0"));
  error_code(repository.scan(), storage::StorageErrorCode::CodecError);
  ASSERT_NO_FATAL_FAILURE(write(log_path, original));
  const auto md = document_directory();
  auto other = md;
  other.id = id("67183823-2574-4bfd-b411-99ed177d3e43");
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      repository.create_directory(core::DirectoryKind::Document, md)));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      repository.create_directory(core::DirectoryKind::Document, other)));
  const auto m = document(md.id);
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_document(m)));
  const auto document_locator =
      repository.locate_record(storage::RecordType::Document, m.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(document_locator));
  const auto source = root / std::get<fs::path>(document_locator);
  const auto destination = root / "documents" / other.id.to_string() / source.filename();
  fs::rename(source, destination);
  error_code(repository.scan(), storage::StorageErrorCode::IdentityMismatch);
  EXPECT_TRUE(fs::is_regular_file(destination));
}

TEST_F(CatalogRebuildTest, ModuleRootRegularFileCannotBeEnumeratedAsDirectory) {
  ASSERT_TRUE(fs::create_directory(root));
  ASSERT_NO_FATAL_FAILURE(write(root / "logs", "blocking module"));
  storage::NormalRepository repository{root};
  error_code(repository.scan(), folio::persistence::FileErrorCode::InvalidPath);
  EXPECT_EQ(bytes(root / "logs"), "blocking module");
}

TEST_F(CatalogRebuildTest, NestedAndSymlinkedFormalStructuresAreFatal) {
  storage::NormalRepository repository{root};
  ASSERT_TRUE(fs::create_directories(root / "logs" / "nested"));
  ASSERT_NO_FATAL_FAILURE(write(root / "logs" / "nested" / "entry.md", "bad"));
  error_code(repository.scan(), storage::StorageErrorCode::InvalidLayout);
  ASSERT_TRUE(fs::remove_all(root / "logs" / "nested") > 0);
  const auto l = log();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_log(l)));
  const auto locator = repository.locate_record(storage::RecordType::Log, l.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(locator));
  const auto outside = sandbox / "outside.md";
  ASSERT_NO_FATAL_FAILURE(write(outside, bytes(root / std::get<fs::path>(locator))));
  std::error_code ec;
  fs::create_symlink(outside, root / "logs" / "linked.md", ec);
  if (ec) GTEST_SKIP() << "Cannot create file symlink: " << ec.message();
  error_code(repository.scan(), folio::persistence::FileErrorCode::InvalidPath);
  EXPECT_TRUE(fs::is_regular_file(outside));
}

TEST_F(CatalogRebuildTest, NestedDocumentEntryAndSymlinkedUuidDirectoryAreFatal) {
  storage::NormalRepository repository{root};
  const auto md = document_directory();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      repository.create_directory(core::DirectoryKind::Document, md)));
  const auto nested = root / "documents" / md.id.to_string() / "nested";
  ASSERT_TRUE(fs::create_directory(nested));
  ASSERT_NO_FATAL_FAILURE(write(nested / "entry.md", "not an Entry"));
  error_code(repository.scan(), storage::StorageErrorCode::InvalidLayout);
  ASSERT_TRUE(fs::remove_all(nested) > 0);
  const auto outside = sandbox / "outside-directory";
  ASSERT_TRUE(fs::create_directory(outside));
  const auto linked_id = id("67183823-2574-4bfd-b411-99ed177d3e43");
  std::error_code ec;
  fs::create_directory_symlink(outside, root / "documents" / linked_id.to_string(), ec);
  if (ec) GTEST_SKIP() << "Cannot create directory symlink: " << ec.message();
  error_code(repository.scan(), folio::persistence::FileErrorCode::InvalidPath);
  EXPECT_TRUE(fs::is_empty(outside));
}

TEST_F(CatalogRebuildTest, RebuildFailurePreservesOldCatalogAndUnpersistedState) {
  storage::MetadataCatalog catalog;
  const auto old = storage::metadata_from(log(), fs::path{"logs/old.md"});
  ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.insert_record(old)));
  catalog.mark_persisted();
  ASSERT_FALSE(catalog.unpersisted());
  auto duplicate_document = document();
  duplicate_document.common.id = log().common.id;
  const auto duplicate =
      catalog.replace_metadata({std::get<storage::LogMetadata>(old)},
                               {std::get<storage::DocumentMetadata>(storage::metadata_from(
                                   duplicate_document, fs::path{"documents/duplicate.md"}))},
                               {}, {});
  ASSERT_TRUE(std::holds_alternative<storage::StorageError>(duplicate));
  EXPECT_EQ(std::get<storage::StorageError>(duplicate).code,
            storage::StorageErrorCode::DuplicateId);
  EXPECT_TRUE(catalog.read_view().find_record(log().common.id).has_value());
  EXPECT_FALSE(catalog.unpersisted());
  const auto md = document_directory();
  auto new_document = storage::metadata_from(document(md.id), fs::path{"documents/member.md"});
  const auto bad =
      catalog.replace_metadata({}, {std::get<storage::DocumentMetadata>(new_document)}, {}, {});
  ASSERT_TRUE(std::holds_alternative<storage::StorageError>(bad));
  EXPECT_TRUE(catalog.read_view().find_record(log().common.id).has_value());
  EXPECT_FALSE(catalog.read_view().find_record(document().common.id).has_value());
  EXPECT_FALSE(catalog.unpersisted());
  const auto cross_kind =
      catalog.replace_metadata({}, {},
                               {std::get<storage::TodoMetadata>(storage::metadata_from(
                                   todo(md.id), fs::path{"todos/incorrect.toml"}))},
                               {storage::metadata_from(md, fs::path{"documents/group"})});
  ASSERT_TRUE(std::holds_alternative<storage::StorageError>(cross_kind));
  EXPECT_TRUE(catalog.read_view().find_record(log().common.id).has_value());
  EXPECT_FALSE(catalog.read_view().find_record(todo().common.id).has_value());
  EXPECT_FALSE(catalog.unpersisted());

  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_directory(storage::metadata_from(md, fs::path{"documents/group"}))));
  ASSERT_TRUE(catalog.unpersisted());
  const auto conflict = catalog.replace_metadata(
      {std::get<storage::LogMetadata>(old), std::get<storage::LogMetadata>(old)}, {}, {}, {});
  ASSERT_TRUE(std::holds_alternative<storage::StorageError>(conflict));
  EXPECT_TRUE(catalog.read_view().find_directory(md.id).has_value());
  EXPECT_TRUE(catalog.unpersisted());
}

TEST_F(CatalogRebuildTest, SuccessfulEmptyReplacementClearsMembershipAndMarksUnpersisted) {
  storage::MetadataCatalog catalog;
  const auto md = document_directory();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      catalog.insert_directory(storage::metadata_from(md, fs::path{"documents/group"}))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.insert_record(
      storage::metadata_from(document(md.id), fs::path{"documents/group/member.md"}))));
  catalog.mark_persisted();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.replace_metadata({}, {}, {}, {})));
  EXPECT_TRUE(catalog.unpersisted());
  EXPECT_TRUE(catalog.read_view().query().empty());
  EXPECT_TRUE(catalog.read_view().list_directories(core::DirectoryKind::Document).empty());
  EXPECT_TRUE(catalog.read_view().list_root(storage::RecordType::Document).directories.empty());
  EXPECT_FALSE(catalog.read_view().find_record(document().common.id).has_value());
  EXPECT_FALSE(catalog.read_view().find_directory(md.id).has_value());
}

TEST_F(CatalogRebuildTest, CrossCategoryRebuildFailurePreservesActiveCatalog) {
  storage::MetadataCatalog catalog;
  const auto old = std::get<storage::LogMetadata>(storage::metadata_from(log(), "logs/old.md"));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(catalog.insert_record(old)));
  auto m =
      std::get<storage::DocumentMetadata>(storage::metadata_from(document(), "documents/new.md"));
  auto directory = storage::metadata_from(document_directory(), "documents/group");
  directory.metadata.id = m.metadata.id;
  for (bool persisted : {false, true}) {
    if (persisted) catalog.mark_persisted();
    const auto before = storage::index_codec::encode_index(catalog);
    ASSERT_TRUE(std::holds_alternative<std::string>(before));
    const auto result = catalog.replace_metadata({}, {m}, {}, {directory});
    ASSERT_TRUE(std::holds_alternative<storage::StorageError>(result));
    EXPECT_EQ(std::get<storage::StorageError>(result).code, storage::StorageErrorCode::DuplicateId);
    EXPECT_EQ(catalog.unpersisted(), !persisted);
    const auto after = storage::index_codec::encode_index(catalog);
    ASSERT_TRUE(std::holds_alternative<std::string>(after));
    EXPECT_EQ(std::get<std::string>(after), std::get<std::string>(before));
    EXPECT_TRUE(catalog.read_view().find_record(old.metadata.id));
    EXPECT_FALSE(catalog.read_view().find_directory(directory.metadata.id));
  }
}

TEST_F(CatalogRebuildTest, ScanRejectsCrossCategoryIdentityInEitherDiscoveryOrder) {
  for (bool record_first : {false, true}) {
    storage::NormalRepository repository{root};
    const auto directory = document_directory();
    ASSERT_TRUE(std::holds_alternative<std::monostate>(
        repository.create_directory(core::DirectoryKind::Document, directory)));
    const auto path = record_first ? root / "logs" / "renamed.md" : root / "todos" / "renamed.toml";
    fs::create_directories(path.parent_path());
    std::string content;
    if (record_first) {
      auto snapshot = log();
      snapshot.common.id = directory.id;
      content = std::get<std::string>(storage::codec::serialize_markdown(snapshot));
    } else {
      auto snapshot = todo();
      snapshot.common.id = directory.id;
      content =
          std::get<std::string>(storage::codec::serialize_toml(storage::codec::to_toml(snapshot)));
    }
    ASSERT_NO_FATAL_FAILURE(write(path, content));
    error_code(repository.scan(), storage::StorageErrorCode::DuplicateId);
    EXPECT_EQ(bytes(path), content);
    fs::remove_all(root);
  }
}

TEST_F(CatalogRebuildTest, ReadableExtensionsAndUnfamiliarVersionsRemainCatalogable) {
  storage::NormalRepository repository{root};
  const auto snapshot = document();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_document(snapshot)));
  const auto located = repository.locate_record(core::RecordType::Document, snapshot.common.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(located));
  const auto path = root / std::get<fs::path>(located);
  ASSERT_NO_FATAL_FAILURE(replace_in_file(path, "schema_version = 1", "schema_version = 2"));
  auto text = bytes(path);
  text.insert(4, "future_property = true\n");
  ASSERT_NO_FATAL_FAILURE(write(path, text));
  const auto scanned = repository.scan();
  ASSERT_TRUE(std::holds_alternative<storage::NormalRepositoryScanResult>(scanned));
  const auto& result = std::get<storage::NormalRepositoryScanResult>(scanned);
  ASSERT_EQ(result.documents.size(), 1);
  EXPECT_EQ(result.documents.front().metadata.id, snapshot.common.id);
  EXPECT_TRUE(result.diagnostics.empty());
  EXPECT_TRUE(result.documents.front().read_only);
}

} // namespace
