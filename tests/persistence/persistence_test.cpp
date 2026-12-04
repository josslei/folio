#include <folio/core/types.hpp>
#include <folio/io/filesystem.hpp>
#include <folio/io/handle.hpp>
#include <folio/persistence/persistence.hpp>
#include "persistence/internal/atomic_write.hpp"
#include "persistence/internal/filesystem_test_hooks.hpp"
#ifndef _WIN32
#include <unistd.h>
#include <cerrno>
#endif
#include <gtest/gtest.h>
#include <fstream>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
namespace persistence = folio::persistence;
class SharedPersistenceTest : public testing::Test {
protected:
  void SetUp() override {
    root = fs::temp_directory_path() /
           ("folio-persistence-" + folio::core::Id::generate().to_string());
    ASSERT_TRUE(fs::create_directory(root));
  }
  void TearDown() override { fs::remove_all(root); }
  fs::path root;
};
TEST_F(SharedPersistenceTest, SharedProtocolNeedsNeitherBackendNorJournal) {
  auto file = root / "config";
  ASSERT_TRUE(
      std::holds_alternative<std::monostate>(persistence::create_file_atomic(file, "first")));
  ASSERT_TRUE(std::holds_alternative<persistence::FileError>(
      persistence::create_file_atomic(file, "second")));
  EXPECT_EQ(std::get<std::string>(folio::io::read_file(file, 20)), "first");
  ASSERT_TRUE(
      std::holds_alternative<std::monostate>(persistence::replace_file_atomic(file, "second")));
  EXPECT_EQ(std::get<std::string>(folio::io::read_file(file, 20)), "second");
}
TEST_F(SharedPersistenceTest, PendingArtifactIsRetainedAndBlocksOnlyItsDestination) {
  std::ofstream(root / ".target.tmp-interrupted") << "protected";
  auto failed = persistence::create_file_atomic(root / "target", "new");
  ASSERT_TRUE(std::holds_alternative<persistence::FileError>(failed));
  EXPECT_EQ(std::get<persistence::FileError>(failed).code,
            persistence::FileErrorCode::RecoveryRequired);
  EXPECT_FALSE(fs::exists(root / "target"));
  EXPECT_EQ(std::get<std::string>(folio::io::read_file(root / ".target.tmp-interrupted", 20)),
            "protected");
  EXPECT_TRUE(std::holds_alternative<std::monostate>(
      persistence::create_file_atomic(root / "other", "safe")));
}
TEST_F(SharedPersistenceTest, BorrowedParentLockUsesSameNoOverwriteProtocolAndKeepsLease) {
  auto parent = std::get<folio::io::FileHandle>(folio::io::FileHandle::directory(root));
  ASSERT_FALSE(parent.lock_directory());
  const std::string bytes = "payload";
  auto data = std::as_bytes(std::span(bytes.data(), bytes.size()));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      persistence::create_file_atomic_locked(root / "ticket", data, parent)));
  EXPECT_TRUE(std::holds_alternative<persistence::FileError>(
      persistence::create_file_atomic_locked(root / "ticket", data, parent)));
  EXPECT_EQ(std::get<std::string>(folio::io::read_file(root / "ticket", 20)), bytes);
  if (folio::io::supports_directory_sync()) EXPECT_FALSE(parent.sync());
}
#ifndef _WIN32
thread_local int sync_calls = 0;
bool fail_first_sync(int fd) {
  if (++sync_calls == 1) {
    errno = EIO;
    return false;
  }
  return fsync(fd) == 0;
}
struct LifecycleInjection {
  persistence::internal::SyncFile prior;
  LifecycleInjection()
      : prior(persistence::internal::set_lifecycle_sync_for_testing(fail_first_sync)) {
    sync_calls = 0;
  }
  ~LifecycleInjection() { persistence::internal::set_lifecycle_sync_for_testing(prior); }
};
TEST_F(SharedPersistenceTest, DurableDirectoryTransitionsKeepEvidenceAndSupportRemovalRetry) {
  root = fs::weakly_canonical(root);
  const auto source = root / "source", destination = root / "destination";
  ASSERT_TRUE(
      std::holds_alternative<std::monostate>(persistence::create_directories_durable(source)));
  ASSERT_TRUE(
      std::holds_alternative<std::monostate>(persistence::create_directories_durable(destination)));
  EXPECT_TRUE(std::holds_alternative<persistence::FileError>(
      persistence::move_directory_durable(source, destination)));
  ASSERT_TRUE(fs::exists(source));
  fs::remove(destination);
  {
    LifecycleInjection injection;
    auto result = persistence::move_directory_durable(source, destination);
    ASSERT_TRUE(std::holds_alternative<persistence::FileError>(result));
    EXPECT_TRUE(std::get<persistence::FileError>(result).replacement_completed);
    EXPECT_FALSE(std::get<persistence::FileError>(result).durability_confirmed);
  }
  EXPECT_FALSE(fs::exists(source));
  EXPECT_TRUE(fs::exists(destination));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(persistence::sync_directory(root)));
  {
    LifecycleInjection injection;
    auto result = persistence::remove_empty_directory_durable(destination);
    ASSERT_TRUE(std::holds_alternative<persistence::FileError>(result));
    EXPECT_TRUE(std::get<persistence::FileError>(result).replacement_completed);
  }
  EXPECT_TRUE(std::holds_alternative<std::monostate>(
      persistence::remove_empty_directory_durable(destination)));
}
bool fatal_sync(int) {
  throw std::runtime_error("synthetic fatal defect");
}
TEST_F(SharedPersistenceTest, UnexpectedExceptionRemainsFatalAndReleasesRuntimeResources) {
  auto path = root / "target";
  const std::string bytes = "payload";
  EXPECT_THROW((void)persistence::internal::write_file_atomic(
                   path, std::as_bytes(std::span{bytes.data(), bytes.size()}), true, fatal_sync),
               std::runtime_error);
  EXPECT_TRUE(fs::is_empty(root));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(persistence::create_file_atomic(path, bytes)));
}
#endif
} // namespace

#ifndef _WIN32
TEST_F(SharedPersistenceTest, ExplicitPreservationPolicyRetainsStagingWithoutBackendOrJournal) {
  auto parent = std::get<folio::io::FileHandle>(folio::io::FileHandle::directory(root));
  ASSERT_FALSE(parent.lock_directory());
  const std::string bytes = "independently meaningful durable context";
  const auto data = std::as_bytes(std::span{bytes.data(), bytes.size()});
  sync_calls = 0;
  auto retained = persistence::internal::write_file_atomic(
      root / "retained", data, true, fail_first_sync, &parent, {},
      persistence::StagingFailurePolicy::Preserve);
  ASSERT_TRUE(std::holds_alternative<persistence::FileError>(retained));
  EXPECT_FALSE(std::get<persistence::FileError>(retained).replacement_completed);
  EXPECT_FALSE(fs::exists(root / "retained"));
  std::size_t stages = 0;
  for (const auto& item : fs::directory_iterator(root)) {
    ++stages;
    EXPECT_TRUE(item.path().filename().string().starts_with(".retained.tmp-"));
    EXPECT_EQ(std::get<std::string>(folio::io::read_file(item.path(), 256)), bytes);
  }
  EXPECT_EQ(stages, 1u);
  sync_calls = 0;
  auto cleaned = persistence::internal::write_file_atomic(root / "default", data, true,
                                                          fail_first_sync, &parent);
  EXPECT_TRUE(std::holds_alternative<persistence::FileError>(cleaned));
  for (const auto& item : fs::directory_iterator(root))
    EXPECT_FALSE(item.path().filename().string().starts_with(".default.tmp-"));
}
#endif
TEST_F(SharedPersistenceTest, AssociatedStageCleanupDoesNotAuthorizeOtherArtifactRemoval) {
  if (!folio::io::supports_directory_sync())
    GTEST_SKIP() << "Confirmed cleanup requires directory sync";
  root = fs::canonical(root);
  const auto target = root / "target";
  const auto owned = folio::core::Id::generate(), unrelated = folio::core::Id::generate();
  const auto known_stage = root / (".target.tmp-" + owned.to_string());
  const auto other_stage = root / (".target.tmp-" + unrelated.to_string());
  // Caller has independently preserved the protected bytes before authorizing discard.
  std::ofstream(root / "independent-protection") << "protected";
  std::ofstream(known_stage) << "partial";
  std::ofstream(other_stage) << "unassociated protected information";
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      persistence::discard_owned_creation_staging(target, owned)));
  EXPECT_FALSE(fs::exists(known_stage));
  EXPECT_TRUE(fs::exists(other_stage));
  EXPECT_TRUE(std::holds_alternative<persistence::FileError>(
      persistence::check_no_pending_staging(target)));
  EXPECT_TRUE(std::holds_alternative<persistence::FileError>(
      persistence::create_file_atomic_owned(target, "new", owned)));
  EXPECT_FALSE(fs::exists(target));
  EXPECT_EQ(std::get<std::string>(folio::io::read_file(other_stage, 256)),
            "unassociated protected information");
}

namespace {
TEST_F(SharedPersistenceTest, OwnedReplacementUsesExistingProtocolAndRefusesUnownedStaging) {
  const auto path = root / "record";
  const auto owner = folio::core::Id::generate();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(persistence::create_file_atomic(path, "old")));
  std::ofstream(root / ".record.tmp-unowned") << "retained";
  EXPECT_TRUE(std::holds_alternative<persistence::FileError>(
      persistence::replace_file_atomic_owned(path, "new", owner)));
  EXPECT_EQ(std::get<std::string>(folio::io::read_file(path, 20)), "old");
  fs::remove(root / ".record.tmp-unowned");
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      persistence::replace_file_atomic_owned(path, "new", owner)));
  EXPECT_EQ(std::get<std::string>(folio::io::read_file(path, 20)), "new");
}
} // namespace
