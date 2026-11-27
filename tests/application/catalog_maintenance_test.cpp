#include "instruction_test_access.hpp"
#include "operations/catalog_maintenance.hpp"
#include "storage/catalog_coordinator.hpp"
#include "operations/access_orchestrator.hpp"
#include <folio/ipc/application_codec.hpp>
#include <gtest/gtest.h>
#include <fstream>
#include <atomic>
#include <thread>

namespace {
namespace app = folio::application;
namespace ipc = app::internal;
namespace core = folio::core;
namespace storage = core::storage;
namespace fs = std::filesystem;
class CatalogMaintenance : public testing::Test {
protected:
  fs::path base = fs::weakly_canonical(fs::temp_directory_path()) /
                  ("fmaintenance-" + core::Id::generate().to_string());
  core::TimestampContext time{core::Timestamp{std::chrono::seconds{1800000000}}, "UTC", {}};
  storage::StoragePaths paths{base / "normal",
                              base / "vault",
                              {base / "config", base / "data", base / "state", base / "cache",
                               base / "logs", std::nullopt}};
  storage::MetadataCatalog catalog;
  storage::NormalRepository repository{paths.normal_root};
  storage::CatalogCoordinator coordinator{paths, catalog};
  folio::application::internal::CatalogMaintenance& maintenance = coordinator.maintenance();
  core::Directory directory{core::DirectoryKind::Document, "Folder"};
  core::Document root{"Root", "body", time}, member{"Member", "body", time};
  void SetUp() override {
    fs::create_directories(paths.normal_root);
    ASSERT_TRUE(std::holds_alternative<storage::InitializationOutcome>(coordinator.initialize()));
    ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_directory(
        directory.kind(), directory.snapshot(), coordinator.directory_creation_callback(),
        coordinator.creation_check())));
    member.set_directory_id(directory.id(), time);
    for (const auto* document : {&root, &member})
      ASSERT_TRUE(std::holds_alternative<std::monostate>(
          repository.create_document(document->snapshot(), coordinator.document_creation_callback(),
                                     coordinator.creation_check())));
  }
  void TearDown() override {
    std::error_code ignored;
    fs::remove_all(base, ignored);
  }
  app::RefreshScope scope(app::DirectoryRef dir, bool recursive = true) {
    return app::DirectoryScanScope{std::move(dir), recursive ? app::RefreshTraversal::Recursive
                                                             : app::RefreshTraversal::Immediate};
  }
  fs::path path(const core::Id& id) {
    return paths.normal_root /
           std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(id)).relative_path;
  }
};
TEST_F(CatalogMaintenance, ReconstructionPreparesIsolatedCandidateWithoutPublication) {
  const auto retained = coordinator.read_state();
  auto changed = root.snapshot();
  changed.common.title = "External title";
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      repository.update_document(changed, path(root.id()).lexically_relative(paths.normal_root))));
  auto built = maintenance.reconstruct_full();
  ASSERT_TRUE(std::holds_alternative<storage::CatalogCandidate>(built));
  auto candidate = std::get<storage::CatalogCandidate>(std::move(built));
  EXPECT_EQ(
      std::get<storage::DocumentMetadata>(*candidate.catalog.read_view().find_record(root.id()))
          .metadata.title,
      "External title");
  EXPECT_EQ(
      std::get<storage::DocumentMetadata>(*coordinator.read_state().view.find_record(root.id()))
          .metadata.title,
      "Root");
  EXPECT_EQ(coordinator.status(), retained.status);
  ASSERT_TRUE(std::holds_alternative<std::vector<storage::ExcludedObject>>(
      maintenance.refresh_full(coordinator)));
  EXPECT_EQ(
      std::get<storage::DocumentMetadata>(*coordinator.read_state().view.find_record(root.id()))
          .metadata.title,
      "External title");
  EXPECT_EQ(
      std::get<storage::DocumentMetadata>(*retained.view.find_record(root.id())).metadata.title,
      "Root");
}

TEST_F(CatalogMaintenance, ExternalOwnershipIsProjectedPassivelyAndInvalidRefreshBlocksWrites) {
  const auto owner_path = path(root.id());
  const auto child_path = path(member.id());
  auto owner = root.snapshot();
  auto child = member.snapshot();
  owner.content = "[Member](folio://document/?id=" + child.common.id.to_string() + "&rel=owned)";
  child.common.root_owned = false;
  // External authoritative changes are deliberately not incrementally published.
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      repository.update_document(owner, owner_path.lexically_relative(paths.normal_root))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      repository.update_document(child, child_path.lexically_relative(paths.normal_root))));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      ipc::HandlerTestAccess::refresh(maintenance, coordinator, {})));
  const auto valid = catalog.read_view();
  EXPECT_EQ(valid.owner(child.common.id), owner.common.id);
  EXPECT_EQ(valid.children(owner.common.id), std::vector<core::Id>{child.common.id});
  EXPECT_EQ(valid.ancestors(child.common.id), std::vector<core::Id>{owner.common.id});
  EXPECT_EQ(valid.descendants(owner.common.id), std::vector<core::Id>{child.common.id});
  // A previously established target disappears: Refresh must never recreate it.
  ASSERT_TRUE(fs::remove(child_path));
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(
      ipc::HandlerTestAccess::refresh(maintenance, coordinator, {})));
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
  EXPECT_EQ(catalog.read_view().owner(child.common.id), owner.common.id);
  EXPECT_FALSE(fs::exists(child_path));
  // Only explicit restoration followed by a successful full Refresh reestablishes Ready.
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_document(child)));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      ipc::HandlerTestAccess::refresh(maintenance, coordinator, {})));
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Ready);
}

TEST_F(CatalogMaintenance, CountsAllLayoutsWithoutClassifyingFiles) {
  for (auto type : {core::RecordType::Log, core::RecordType::Document, core::RecordType::Todo})
    EXPECT_EQ(std::get<app::ConsistencyCheckResult>(
                  ipc::HandlerTestAccess::check(maintenance, coordinator, type)),
              app::ConsistencyCheckResult::NoAnomalyDetected);
  EXPECT_EQ(std::get<app::ConsistencyCheckResult>(
                ipc::HandlerTestAccess::check(maintenance, coordinator, directory.id())),
            app::ConsistencyCheckResult::NoAnomalyDetected);
  std::ofstream(paths.normal_root / "documents" / "unrelated") << "unrelated";
  EXPECT_EQ(std::get<app::ConsistencyCheckResult>(ipc::HandlerTestAccess::check(
                maintenance, coordinator, core::RecordType::Document)),
            app::ConsistencyCheckResult::NoAnomalyDetected);
  folio::application::internal::CatalogMaintenance next_session(paths);
  EXPECT_EQ(std::get<app::ConsistencyCheckResult>(ipc::HandlerTestAccess::check(
                next_session, coordinator, core::RecordType::Document)),
            app::ConsistencyCheckResult::AnomalyDetected);
  fs::remove(paths.normal_root / "documents" / directory.id().to_string() / ".folio-dir.toml");
  EXPECT_EQ(std::get<app::ConsistencyCheckResult>(
                ipc::HandlerTestAccess::check(next_session, coordinator, directory.id())),
            app::ConsistencyCheckResult::AnomalyDetected);
  fs::remove_all(paths.normal_root / "documents" / directory.id().to_string());
  folio::application::internal::CatalogMaintenance missing_session(paths);
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(
      ipc::HandlerTestAccess::check(missing_session, coordinator, directory.id())));
  fs::create_directories(paths.normal_root / "documents" / directory.id().to_string());
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(
      ipc::HandlerTestAccess::check(missing_session, coordinator, directory.id())));
}
TEST_F(CatalogMaintenance, ImmediateRootPreservesUnscannedMembersAndRetainedViews) {
  auto retained = coordinator.read_state().view;
  fs::remove(path(root.id()));
  fs::remove(path(member.id()));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(ipc::HandlerTestAccess::refresh(
      maintenance, coordinator, scope(core::RecordType::Document, false))));
  EXPECT_FALSE(catalog.read_view().contains_entry(root.id()));
  EXPECT_TRUE(catalog.read_view().contains_entry(member.id()));
  EXPECT_TRUE(retained.contains_entry(root.id()));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(
      ipc::HandlerTestAccess::refresh(maintenance, coordinator, scope(directory.id()))));
  EXPECT_FALSE(catalog.read_view().contains_entry(member.id()));
  EXPECT_TRUE(catalog.read_view().contains_entry(directory.id()));
  EXPECT_TRUE(catalog.unpersisted());
}
TEST_F(CatalogMaintenance, MissingDirectoryRequiresFullRefreshWithoutPublishing) {
  fs::remove_all(paths.normal_root / "documents" / directory.id().to_string());
  auto response = ipc::HandlerTestAccess::refresh(maintenance, coordinator,
                                                  scope(core::RecordType::Document, false));
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(response));
  EXPECT_EQ(std::get<app::ApplicationError>(response).reason,
            app::ErrorReason::FullRefreshRequired);
  EXPECT_TRUE(catalog.read_view().contains_entry(member.id()));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(
      ipc::HandlerTestAccess::refresh(maintenance, coordinator, {})));
  EXPECT_FALSE(catalog.read_view().contains_entry(member.id()));
}
TEST_F(CatalogMaintenance, CrossScopeIdentityConflictRequiresFullRefresh) {
  fs::rename(path(member.id()), paths.normal_root / "documents" / "relocated.md");
  // Authoritative membership still names the Directory; a valid relocated file
  // must be written with Root membership, independently of the old Catalog.
  auto snapshot = member.snapshot();
  snapshot.directory_id.reset();
  fs::remove(paths.normal_root / "documents" / "relocated.md");
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_document(snapshot)));
  auto response = ipc::HandlerTestAccess::refresh(maintenance, coordinator,
                                                  scope(core::RecordType::Document, false));
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(response));
  EXPECT_EQ(std::get<app::ApplicationError>(response).reason,
            app::ErrorReason::FullRefreshRequired);
  EXPECT_TRUE(catalog.read_view().contains_entry(member.id()));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(
      ipc::HandlerTestAccess::refresh(maintenance, coordinator, {})));
  EXPECT_FALSE(std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(member.id()))
                   .metadata.directory_id);
}
TEST_F(CatalogMaintenance, FailedScanPreservesCatalogAndAccess) {
  std::ofstream(path(root.id()), std::ios::trunc) << "invalid persisted Document";
  auto response =
      ipc::HandlerTestAccess::refresh(maintenance, coordinator, scope(core::RecordType::Document));
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(response));
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
  EXPECT_TRUE(catalog.read_view().contains_entry(root.id()));
  ipc::TestAccessOrchestrator access{catalog, repository, coordinator};
  EXPECT_TRUE(std::holds_alternative<app::Annotated<app::BrowseResult>>(
      access.handle(ipc::BrowseRequest{core::RecordType::Document, {}})));
}
TEST_F(CatalogMaintenance, ScopedRefreshCannotClearInconsistentButFullCan) {
  storage::RepositoryMutationError failure{
      storage::MutationFailureStage::AuthoritativeStateMayHaveChanged,
      storage::StorageError{storage::StorageErrorCode::OperationFailure, {}, "test", {}, true},
      {}};
  coordinator.document_update_callback()(std::cref(failure));
  ASSERT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
  EXPECT_TRUE(std::holds_alternative<std::monostate>(
      ipc::HandlerTestAccess::refresh(maintenance, coordinator, scope(directory.id()))));
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
  EXPECT_TRUE(std::holds_alternative<storage::CoordinatorError>(coordinator.shutdown_save()));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(
      ipc::HandlerTestAccess::refresh(maintenance, coordinator, {})));
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Ready);
  EXPECT_TRUE(catalog.unpersisted());
  EXPECT_FALSE(fs::exists(paths.application.state / "index" / "normal.msgpack"));
}
TEST_F(CatalogMaintenance, OldPreparedLoadRemainsFailedAfterSuccessfulRefresh) {
  ipc::TestAccessOrchestrator access{catalog, repository, coordinator};
  auto old_load = access.prepare(ipc::LoadDocumentRequest{root.id()});
  auto original = path(root.id());
  fs::rename(original, original.parent_path() / "renamed.md");
  EXPECT_TRUE(std::holds_alternative<std::monostate>(
      ipc::HandlerTestAccess::refresh(maintenance, coordinator, {})));
  auto result = old_load();
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(result));
  EXPECT_EQ(std::get<app::ApplicationError>(result).reason, app::ErrorReason::StaleLocation);
  EXPECT_TRUE(std::holds_alternative<folio::application::Annotated<core::Document::Snapshot>>(
      access.handle(ipc::LoadDocumentRequest{root.id()})));
}
TEST_F(CatalogMaintenance, RecursiveRootRemovesMembersButPreservesOtherModules) {
  core::Todo todo{"Task", "notes", time};
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_todo(
      todo.snapshot(), coordinator.todo_creation_callback(), coordinator.creation_check())));
  fs::remove_all(paths.normal_root / "documents" / directory.id().to_string());
  EXPECT_TRUE(std::holds_alternative<std::monostate>(ipc::HandlerTestAccess::refresh(
      maintenance, coordinator, scope(core::RecordType::Document))));
  EXPECT_FALSE(catalog.read_view().contains_entry(member.id()));
  EXPECT_FALSE(catalog.read_view().contains_entry(directory.id()));
  EXPECT_TRUE(catalog.read_view().contains_entry(todo.id()));
}
TEST_F(CatalogMaintenance, DirectoryScopeDoesNotReadMalformedSiblingAndFullFailsAtomically) {
  std::ofstream(path(root.id()), std::ios::trunc) << "invalid";
  fs::remove(path(member.id()));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(
      ipc::HandlerTestAccess::refresh(maintenance, coordinator, scope(directory.id()))));
  EXPECT_FALSE(catalog.read_view().contains_entry(member.id()));
  EXPECT_TRUE(catalog.read_view().contains_entry(root.id()));
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(
      ipc::HandlerTestAccess::refresh(maintenance, coordinator, {})));
  EXPECT_TRUE(catalog.read_view().contains_entry(root.id()));
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
}
TEST_F(CatalogMaintenance, DuplicateUuidFailsFullRefreshWithoutPublication) {
  fs::copy_file(path(root.id()), path(root.id()).parent_path() / "duplicate.md");
  auto before = coordinator.read_state().view;
  auto result = ipc::HandlerTestAccess::refresh(maintenance, coordinator, {});
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(result));
  EXPECT_EQ(std::get<app::ApplicationError>(result).reason, app::ErrorReason::IdentityConflict);
  EXPECT_EQ(catalog.read_view().query().size(), before.query().size());
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
}
TEST_F(CatalogMaintenance, ConcurrentCapturesRemainCompleteDuringRefreshPublication) {
  std::atomic<bool> valid{true};
  std::jthread reader([&](std::stop_token stop) {
    while (!stop.stop_requested()) {
      const auto state = coordinator.read_state();
      if (state.status != storage::CatalogStatus::Ready ||
          state.view.record_count(core::RecordType::Document) != 1 ||
          state.view.record_count(core::RecordType::Document, directory.id()) != 1 ||
          state.view.directory_count(core::DirectoryKind::Document) != 1)
        valid = false;
    }
  });
  for (int i = 0; i < 8; ++i)
    EXPECT_TRUE(std::holds_alternative<std::monostate>(
        ipc::HandlerTestAccess::refresh(maintenance, coordinator, {})));
  reader.request_stop();
  reader.join();
  EXPECT_TRUE(valid.load());
}
TEST(CatalogMaintenanceCodec, RoundTripsScopesAndRejectsMalformedValues) {
  for (const app::RefreshScope& scope :
       {app::RefreshScope{},
        app::RefreshScope{app::DirectoryScanScope{app::DirectoryRef{core::RecordType::Document},
                                                  app::RefreshTraversal::Immediate}},
        app::RefreshScope{app::DirectoryScanScope{app::DirectoryRef{core::Id::generate()},
                                                  app::RefreshTraversal::Recursive}}}) {
    auto encoded = ipc::codec::encode<ipc::OperationRequest>(ipc::RefreshRequest{scope});
    ASSERT_TRUE(std::holds_alternative<std::string>(encoded));
    auto bytes = std::get<std::string>(encoded);
    auto decoded = ipc::codec::decode<ipc::OperationRequest>(bytes);
    ASSERT_TRUE(std::holds_alternative<ipc::OperationRequest>(decoded));
    EXPECT_EQ(std::get<ipc::RefreshRequest>(std::get<ipc::OperationRequest>(decoded)).scope.index(),
              scope.index());
    EXPECT_TRUE(std::holds_alternative<ipc::IpcError>(
        ipc::codec::decode<ipc::OperationRequest>(bytes + "x")));
    bytes.pop_back();
    EXPECT_TRUE(
        std::holds_alternative<ipc::IpcError>(ipc::codec::decode<ipc::OperationRequest>(bytes)));
  }
  auto invalid =
      ipc::codec::encode<ipc::OperationRequest>(ipc::RefreshRequest{app::DirectoryScanScope{
          app::DirectoryRef{core::RecordType::Document}, static_cast<app::RefreshTraversal>(7)}});
  ASSERT_TRUE(std::holds_alternative<std::string>(invalid));
  EXPECT_TRUE(std::holds_alternative<ipc::IpcError>(
      ipc::codec::decode<ipc::OperationRequest>(std::get<std::string>(invalid))));
  for (auto result : {app::ConsistencyCheckResult::NoAnomalyDetected,
                      app::ConsistencyCheckResult::AnomalyDetected}) {
    auto bytes = std::get<std::string>(ipc::codec::encode<ipc::OperationResponse>(result));
    EXPECT_EQ(std::get<app::ConsistencyCheckResult>(std::get<ipc::OperationResponse>(
                  ipc::codec::decode<ipc::OperationResponse>(bytes))),
              result);
  }
}
} // namespace

TEST_F(CatalogMaintenance, StructuralDiagnosticsSurviveReconstructionRefreshAndWire) {
  auto owner = root.snapshot();
  auto missing = core::Id::generate();
  owner.content = "[Missing](folio://todo/?id=" + missing.to_string() + "&rel=owned)";
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      repository.update_document(owner, path(root.id()).lexically_relative(paths.normal_root))));
  auto response = ipc::HandlerTestAccess::refresh(maintenance, coordinator, {});
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(response));
  const auto& error = std::get<app::ApplicationError>(response);
  ASSERT_EQ(error.ownership_diagnostics.size(), 1u);
  const auto& diagnostic = error.ownership_diagnostics.front();
  EXPECT_EQ(diagnostic.issue, core::OwnershipIssue::MissingTarget);
  EXPECT_EQ(diagnostic.record_id, owner.common.id);
  EXPECT_EQ(diagnostic.target, missing);
  EXPECT_EQ(diagnostic.field, app::ContentField::Body);
  ASSERT_TRUE(diagnostic.source);
  EXPECT_LT(diagnostic.source->begin, diagnostic.source->end);
  auto encoded = ipc::codec::encode<ipc::OperationResponse>(response);
  ASSERT_TRUE(std::holds_alternative<std::string>(encoded));
  auto decoded = ipc::codec::decode<ipc::OperationResponse>(std::get<std::string>(encoded));
  ASSERT_TRUE(std::holds_alternative<ipc::OperationResponse>(decoded));
  const auto& roundtrip =
      std::get<app::ApplicationError>(std::get<ipc::OperationResponse>(decoded));
  ASSERT_EQ(roundtrip.ownership_diagnostics.size(), 1u);
  EXPECT_EQ(roundtrip.ownership_diagnostics[0].target, missing);
  EXPECT_EQ(roundtrip.ownership_diagnostics[0].record_id, owner.common.id);
  auto oversized = error;
  oversized.ownership_diagnostics.resize(129, diagnostic);
  EXPECT_FALSE(
      std::holds_alternative<std::string>(ipc::codec::encode<ipc::OperationResponse>(oversized)));
  EXPECT_FALSE(fs::exists(paths.normal_root / "todos" / (missing.to_string() + ".toml")));
}
