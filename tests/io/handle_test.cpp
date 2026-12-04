#include <folio/core/types.hpp>
#include <folio/io/filesystem.hpp>
#include <folio/io/handle.hpp>

#include <gtest/gtest.h>
#include <future>

namespace {
namespace fs = std::filesystem;
using folio::io::FileHandle;
class IoHandleTest : public testing::Test {
protected:
  void SetUp() override {
    root = fs::temp_directory_path() / ("folio-handle-" + folio::core::Id::generate().to_string());
    ASSERT_TRUE(fs::create_directory(root));
  }
  void TearDown() override { fs::remove_all(root); }
  fs::path root;
};
TEST_F(IoHandleTest, ExclusiveCreationAndRuntimeDestructionDoNotRemoveBytes) {
  {
    auto directory = std::get<FileHandle>(FileHandle::directory(root));
    auto created = directory.create_file("bytes");
    ASSERT_TRUE(std::holds_alternative<FileHandle>(created));
    auto file = std::get<FileHandle>(std::move(created));
    std::string payload{"a\0b", 3};
    EXPECT_FALSE(file.write(std::as_bytes(std::span{payload.data(), payload.size()})));
    EXPECT_FALSE(file.sync());
    EXPECT_TRUE(std::holds_alternative<std::error_code>(directory.create_file("bytes")));
    EXPECT_TRUE(std::holds_alternative<std::error_code>(directory.create_file("../escape")));
    EXPECT_FALSE(file.close());
    EXPECT_FALSE(file.close());
  }
  EXPECT_EQ(std::get<std::string>(folio::io::read_file(root / "bytes", 3)), std::string("a\0b", 3));
}
TEST_F(IoHandleTest, PublicationHasNoImplicitStagingCleanupPolicy) {
  auto directory = std::get<FileHandle>(FileHandle::directory(root));
  {
    auto file = std::get<FileHandle>(directory.create_file("stage"));
    EXPECT_FALSE(file.sync());
  }
  EXPECT_FALSE(directory.publish("stage", "destination", false));
  EXPECT_TRUE(fs::exists(root / "destination"));
  if (folio::io::supports_directory_sync()) {
    EXPECT_TRUE(fs::exists(root / "stage")); // hard-link namespace primitive
    EXPECT_TRUE(directory.publish("stage", "destination", false));
    EXPECT_FALSE(directory.remove_file("stage"));
  } else {
    EXPECT_FALSE(fs::exists(root / "stage")); // Windows move publication
  }
  EXPECT_TRUE(fs::exists(root / "destination"));
}
TEST_F(IoHandleTest, DirectoryHandlesConstrainChildrenAndPreserveNoFollow) {
  auto directory = std::get<FileHandle>(FileHandle::directory(root, true));
  EXPECT_FALSE(directory.create_directory("child"));
  EXPECT_TRUE(directory.create_directory("child"));
  auto child = directory.child_directory("child");
  ASSERT_TRUE(std::holds_alternative<FileHandle>(child));
  EXPECT_EQ(std::get<fs::file_type>(directory.inspect("child")), fs::file_type::directory);
  EXPECT_EQ(std::get<fs::file_type>(directory.inspect("missing")), fs::file_type::not_found);
  EXPECT_TRUE(std::holds_alternative<std::error_code>(directory.child_directory("..")));
  if (folio::io::supports_directory_sync()) {
    fs::create_directory_symlink(root / "child", root / "alias");
    EXPECT_TRUE(std::holds_alternative<std::error_code>(directory.child_directory("alias")));
    EXPECT_TRUE(
        std::holds_alternative<std::error_code>(FileHandle::directory(root / "alias", true)));
    EXPECT_FALSE(directory.sync());
  }
}
TEST_F(IoHandleTest, DirectoryLockIsBoundToRuntimeHandle) {
  {
    auto first = std::get<FileHandle>(FileHandle::directory(root));
    EXPECT_FALSE(first.lock_directory());
    // Windows named mutexes are thread-recursive; use another thread.
    auto contender = std::async(std::launch::async, [this] {
      auto second = std::get<FileHandle>(FileHandle::directory(root));
      return second.lock_directory();
    });
    EXPECT_TRUE(contender.get());
  }
  auto next = std::get<FileHandle>(FileHandle::directory(root));
  EXPECT_FALSE(next.lock_directory());
}
TEST_F(IoHandleTest, DirectAppendTruncateAndNoFollow) {
  auto directory = std::get<FileHandle>(FileHandle::directory(root));
  {
    auto created = std::get<FileHandle>(directory.create_file("bytes"));
    std::string bytes = "initial";
    ASSERT_FALSE(created.write(std::as_bytes(std::span(bytes.data(), bytes.size()))));
  }
  {
    auto opened = std::get<FileHandle>(FileHandle::appendable(root / "bytes"));
    std::string suffix = "tail";
    ASSERT_FALSE(opened.write(std::as_bytes(std::span(suffix.data(), suffix.size()))));
    EXPECT_FALSE(opened.truncate(7));
    EXPECT_FALSE(opened.sync());
  }
  EXPECT_EQ(std::get<std::string>(folio::io::read_file(root / "bytes", 20)), "initial");
  EXPECT_TRUE(std::holds_alternative<std::error_code>(FileHandle::appendable(root / "missing")));
  EXPECT_TRUE(std::holds_alternative<std::error_code>(FileHandle::appendable(root)));
  if (folio::io::supports_directory_sync()) {
    fs::create_symlink(root / "bytes", root / "alias");
    EXPECT_TRUE(std::holds_alternative<std::error_code>(FileHandle::appendable(root / "alias")));
  }
}
} // namespace
