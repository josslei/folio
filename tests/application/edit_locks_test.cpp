#include "operations/edit_locks.hpp"
#include "operations/access_instructions.hpp"
#include <gtest/gtest.h>
namespace {
namespace rt = folio::application::internal;
namespace app = folio::application;
namespace core = folio::core;
namespace storage = core::storage;
class EditLocks : public testing::Test {
protected:
  storage::MetadataCatalog catalog;
  std::filesystem::path root =
      std::filesystem::weakly_canonical(std::filesystem::temp_directory_path()) /
      ("fedit-" + core::Id::generate().to_string());
  storage::StoragePaths paths{root / "normal",
                              root / "vault",
                              {root / "config", root / "data", root / "state", root / "cache",
                               root / "logs", std::nullopt}};
  storage::CatalogCoordinator coordinator{paths, catalog};
  rt::EditLocks locks;
  core::Directory directory{core::DirectoryKind::Document, "Editing"};
  void ready() {
    std::filesystem::create_directories(paths.normal_root);
    ASSERT_TRUE(std::holds_alternative<storage::InitializationOutcome>(coordinator.initialize()));
    storage::NormalRepository repository{paths.normal_root};
    ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_directory(
        directory.kind(), directory.snapshot(), coordinator.directory_creation_callback(),
        coordinator.creation_check())));
  }
  void TearDown() override {
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
  }
};
TEST_F(EditLocks, RequiredAuthorizationAndMissingSessionsDoNotGrantOwnership) {
  const auto id = core::Id::generate();
  auto session = std::make_shared<rt::ConnectionSession>();
  ASSERT_TRUE(locks.authorize(id, session, true));
  EXPECT_EQ(locks.authorize(id, session, true)->reason, app::ErrorReason::EditLockRequired);
  EXPECT_FALSE(locks.authorize(id, session, false));
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(locks.acquire(id, {}, coordinator)));
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(locks.release(id, {})));
}
TEST_F(EditLocks, AcquisitionRequiresReadyCatalogWithoutCreatingState) {
  auto session = std::make_shared<rt::ConnectionSession>();
  const auto id = core::Id::generate();
  auto result = locks.acquire(id, session, coordinator);
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(result));
  EXPECT_EQ(std::get<app::ApplicationError>(result).reason, app::ErrorReason::MetadataUnavailable);
  EXPECT_FALSE(session->released);
  EXPECT_TRUE(locks.authorize(id, session, true));
}
TEST_F(EditLocks, RetainedAcceptedSessionKeepsAuthorizationAndNotifiesOnceOnFinalRelease) {
  ready();
  std::vector<core::Id> notifications;
  locks.set_lock_observer([&](const core::Id& id) { notifications.push_back(id); });
  auto session = std::make_shared<rt::ConnectionSession>();
  auto accepted = session;
  auto competitor = std::make_shared<rt::ConnectionSession>();
  ASSERT_TRUE(
      std::holds_alternative<std::monostate>(locks.acquire(directory.id(), session, coordinator)));
  ASSERT_TRUE(
      std::holds_alternative<std::monostate>(locks.acquire(directory.id(), session, coordinator)));
  ASSERT_EQ(notifications.size(), 1u);
  session.reset();
  EXPECT_FALSE(locks.authorize(directory.id(), accepted, true));
  EXPECT_EQ(locks.authorize(directory.id(), competitor, false)->reason,
            app::ErrorReason::LockConflict);
  accepted.reset();
  ASSERT_EQ(notifications.size(), 2u);
  EXPECT_EQ(notifications.back(), directory.id());
  EXPECT_FALSE(locks.authorize(directory.id(), competitor, false));
  EXPECT_TRUE(locks.authorize(directory.id(), competitor, true));
  locks.set_lock_observer({});
}
TEST_F(EditLocks, RegistryFinalizationMakesRetainedSessionCleanupInert) {
  ready();
  auto session = std::make_shared<rt::ConnectionSession>();
  int notifications = 0;
  {
    rt::EditLocks temporary;
    temporary.set_lock_observer([&](const core::Id&) { ++notifications; });
    ASSERT_TRUE(std::holds_alternative<std::monostate>(
        temporary.acquire(directory.id(), session, coordinator)));
    ASSERT_TRUE(session->released);
  }
  session.reset();
  EXPECT_EQ(notifications, 1);
}
TEST_F(EditLocks, ExplicitReleaseNotifiesOnlyForAnOwnedTransition) {
  ready();
  int notifications = 0;
  locks.set_lock_observer([&](const core::Id&) { ++notifications; });
  auto session = std::make_shared<rt::ConnectionSession>();
  auto other = std::make_shared<rt::ConnectionSession>();
  ASSERT_TRUE(
      std::holds_alternative<std::monostate>(locks.acquire(directory.id(), session, coordinator)));
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(locks.release(directory.id(), other)));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(locks.release(directory.id(), session)));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(locks.release(directory.id(), session)));
  session.reset();
  EXPECT_EQ(notifications, 2);
  locks.set_lock_observer({});
}
TEST_F(EditLocks, TypedAccessPreservesUnavailableStatusAndHasNoResponseVariantRoundTrip) {
  storage::NormalRepository repository{paths.normal_root};
  auto result = rt::access_record(rt::QueryRecordsRequest{}, repository, coordinator.read_state());
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(result));
  EXPECT_EQ(std::get<app::ApplicationError>(result).reason, app::ErrorReason::MetadataUnavailable);
}
} // namespace
