#include "instruction_test_access.hpp"
#include "blocking_frontend.hpp"
#include "frontend/connection/connection_session.hpp"
#include "operations/record_processes.hpp"
#include "runtime/backend_states.hpp"
#include "runtime/invariant_error.hpp"
#include "codec/move_recovery.hpp"
#include "codec/journal.hpp"
#include "recovery/internal/journal_test_hooks.hpp"
#include "storage/normal_repository_test_hooks.hpp"
#include "persistence/internal/filesystem_test_hooks.hpp"
#include <folio/io/filesystem.hpp>
#include <folio/io/handle.hpp>
#include <gtest/gtest.h>
#include <fstream>
#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
namespace rt = folio::application::internal;
namespace app = folio::application;
namespace core = folio::core;
namespace storage = core::storage;
namespace rec = folio::recovery;
namespace codec = folio::codec::move_recovery;
namespace persistence = folio::persistence;
namespace fs = std::filesystem;

template <class T> T journal_value(rec::JournalResult<T> result) {
  if (auto* error = std::get_if<rec::JournalError>(&result))
    throw std::runtime_error(error->message);
  return std::get<T>(std::move(result));
}
std::string read(const fs::path& path) {
  return std::get<std::string>(folio::io::read_file(path, 16 * 1024 * 1024));
}
void write(const fs::path& path, std::string_view bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  ASSERT_TRUE(out.good());
}
class MoveRecovery : public testing::Test {
protected:
  fs::path base;
  folio::config::StoragePaths paths;
  core::TimestampContext time{core::Timestamp{std::chrono::seconds{1800000000}}, "UTC", {}};
  core::TimestampContext modified{time.timestamp + std::chrono::seconds{60}, "UTC", "move"};
  core::Document::Snapshot document =
      core::Document{"synthetic", "protected body", time}.snapshot();
  core::Directory::Snapshot directory =
      core::Directory{core::DirectoryKind::Document, "target"}.snapshot();
  storage::MetadataCatalog catalog;
  std::unique_ptr<storage::NormalRepository> repository;
  std::unique_ptr<storage::CatalogCoordinator> coordinator;
  std::unique_ptr<rec::RecoverySystem> system;
  std::function<void(const rt::Command&)> before;
  std::shared_ptr<rt::RequestCoordinator::Completion> last;
  std::optional<rt::ProcessCompletion<rt::OperationResponse>> ordinary;
  std::optional<rt::ProcessCompletion<std::monostate>> recovered;
  void SetUp() override {
#ifdef _WIN32
    GTEST_SKIP() << "Move Recovery requires POSIX directory durability";
#endif
    base = fs::temp_directory_path() / ("fmrec-" + core::Id::generate().to_string().substr(0, 8));
    fs::create_directories(base);
    base = fs::canonical(base);
    paths = {base / "normal",
             base / "vault",
             {base / "config", base / "data", base / "state", base / "cache", base / "logs",
              base / "runtime"}};
    repository = std::make_unique<storage::NormalRepository>(paths.normal_root);
    coordinator = std::make_unique<storage::CatalogCoordinator>(paths, catalog);
    ASSERT_TRUE(std::holds_alternative<storage::InitializationOutcome>(coordinator->initialize()));
    ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_document(
        document, coordinator->document_creation_callback(), coordinator->creation_check())));
    ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_directory(
        core::DirectoryKind::Document, directory, coordinator->directory_creation_callback(),
        coordinator->creation_check())));
    system = journal_value(rec::RecoverySystem::initialize(paths));
    EXPECT_FALSE(journal_value(system->discover_ticket()));
  }
  void TearDown() override {
    storage::internal::repository_test_hooks = {};
    rec::internal::set_journal_hooks_for_testing({});
    last.reset();
    ordinary.reset();
    recovered.reset();
    if (system) {
      journal_value(system->finalize());
      system.reset();
    }
    if (!base.empty()) fs::remove_all(base);
  }
  fs::path source() const {
    auto name = std::get<std::string>(storage::normal_record_filename(
        core::RecordType::Document, document.common.id, document.common.created.timestamp));
    return paths.normal_root / "documents" / name;
  }
  fs::path destination() const {
    return source().parent_path() / directory.id.to_string() / source().filename();
  }
  fs::path journal_root() const {
    for (const auto& item : fs::directory_iterator(paths.application.state / "recovery/backend"))
      if (item.is_directory()) return item.path();
    throw std::runtime_error("No dataset Journal root");
  }
  auto contracts(rt::EditLocks& edit_locks) {
    auto result = rt::make_instruction_contracts(edit_locks, *repository, *coordinator);
    auto& execution =
        rt::HandlerTestAccess::execute(const_cast<rt::InstructionContracts&>(*result));
    auto invoke = execution;
    execution = [&, invoke](const rt::Command& command, const rt::ExecutionContext& context,
                            rt::AuthoritativeEffect* effect) {
      if (before) before(command);
      return invoke(command, context, effect);
    };
    return result;
  }
  void move(std::optional<app::Revision> expected = {}) {
    ordinary.reset();
    rt::EditLocks edit_locks;
    rt::RequestCoordinator execution(4, 1, {}, {}, {}, contracts(edit_locks));
    auto submission = rt::command_submission(
        rt::MutationRequest{
            app::MutationId::generate(),
            rt::MoveDocumentRequest{document.common.id, directory.id, modified, expected}},
        {});
    auto context = submission.context;
    last = execution.submit(
        {}, context, rt::make_command(std::move(submission)),
        [&](rt::ProcessCompletion<rt::OperationResponse> result) -> rt::RequestCoordinator::Result {
          ordinary = std::move(result);
          return rt::Message{rt::MessageKind::Response, {}};
        });
    ASSERT_TRUE(last);
    execution.drain();
  }
  void attempt() {
    recovered.reset();
    rt::EditLocks edit_locks;
    rt::RequestCoordinator execution(4, 1, {}, {}, {}, contracts(edit_locks));
    rt::RequestCoordinator::Plan plan;
    plan.purpose = rt::RequestPurpose::Recovery;
    plan.refresh = true;
    last = execution.submit(
        plan, rt::ExecutionContext{{}, app::MutationId::generate(), {}}, rt::recovery_program(),
        [&](rt::ProcessCompletion<std::monostate> result) -> rt::RequestCoordinator::Result {
          recovered = std::move(result);
          return rt::Message{rt::MessageKind::Response, {}};
        });
    ASSERT_TRUE(last);
    execution.drain();
  }
  std::string only_ticket() {
    auto observed = journal_value(system->journal().enumerate());
    if (observed.size() != 1) throw std::runtime_error("Expected one Move Ticket");
    return observed.front().identity;
  }
  rec::TicketHistory history() {
    return journal_value(journal_value(system->journal().access(only_ticket())).history());
  }
  codec::Information information() {
    auto result =
        repository->describe_move(core::RecordType::Document, document.common.id, directory.id,
                                  modified, source().lexically_relative(paths.normal_root));
    if (!std::holds_alternative<codec::Information>(result))
      throw std::runtime_error("Cannot describe Move");
    return std::get<codec::Information>(std::move(result));
  }
  std::string establish(const codec::Information& info) {
    auto bytes = codec::encode(info);
    if (!std::holds_alternative<std::string>(bytes))
      throw std::runtime_error("Cannot encode context");
    return journal_value(system->journal().open(codec::dispatch_key, std::get<std::string>(bytes)))
        .identity();
  }
  void restart() {
    last.reset();
    ordinary.reset();
    recovered.reset();
    journal_value(system->finalize());
    system.reset();
    coordinator.reset();
    repository.reset();
    catalog = storage::MetadataCatalog{};
    repository = std::make_unique<storage::NormalRepository>(paths.normal_root);
    coordinator = std::make_unique<storage::CatalogCoordinator>(paths, catalog);
    system = journal_value(rec::RecoverySystem::initialize(paths));
  }
  void expect_complete() {
    ASSERT_TRUE(recovered);
    if (auto* error = std::get_if<app::ApplicationError>(&recovered->business))
      FAIL() << error->message;
    EXPECT_FALSE(fs::exists(source()));
    EXPECT_TRUE(fs::exists(destination()));
    EXPECT_EQ(coordinator->status(), storage::CatalogStatus::Ready);
    EXPECT_TRUE(history().closed);
    EXPECT_FALSE(system->restricted());
    EXPECT_EQ(read(destination()).find("protected body") != std::string::npos, true);
  }
};

TEST_F(MoveRecovery, ProtectedMoveClosesExactlyOneIntentAndRetainsSeparateEffects) {
  move();
  ASSERT_TRUE(ordinary);
  ASSERT_FALSE(last->exception);
  const auto response =
      std::get<rt::NormalMutationResponse>(std::get<rt::OperationResponse>(ordinary->business));
  EXPECT_TRUE(std::holds_alternative<rt::MutationValue>(response.result));
  ASSERT_EQ(ordinary->effects.size(), 1u);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::Applied);
  ASSERT_EQ(ordinary->journal_effects.size(), 2u);
  EXPECT_EQ(ordinary->journal_effects.front().evidence.persistence, rec::Persistence::Durable);
  const auto events = history();
  ASSERT_EQ(events.events.size(), 2u);
  EXPECT_TRUE(events.closed);
  EXPECT_EQ(events.events.front().dispatch_key, codec::dispatch_key);
  EXPECT_EQ(events.events.front().information.find("protected body"), std::string::npos);
  EXPECT_FALSE(system->restricted());
}
TEST_F(MoveRecovery, NoOpCreatesNoTicketAndUnavailableJournalRefusesRealMove) {
  auto id = document.common.id;
  rt::EditLocks edit_locks;
  journal_value(system->finalize());
  system.reset();
  rt::RequestCoordinator execution(4, 1, {}, {}, {}, contracts(edit_locks));
  auto submission = rt::command_submission(
      rt::MutationRequest{app::MutationId::generate(), rt::MoveDocumentRequest{id, {}, modified}},
      {});
  auto context = submission.context;
  last = execution.submit(
      {}, context, rt::make_command(std::move(submission)),
      [&](rt::ProcessCompletion<rt::OperationResponse> result) -> rt::RequestCoordinator::Result {
        ordinary = std::move(result);
        return rt::Message{rt::MessageKind::Response, {}};
      });
  execution.drain();
  ASSERT_TRUE(ordinary);
  EXPECT_TRUE(ordinary->journal_effects.empty());
  EXPECT_TRUE(std::holds_alternative<rt::MutationValue>(
      std::get<rt::NormalMutationResponse>(std::get<rt::OperationResponse>(ordinary->business))
          .result));
  move();
  ASSERT_TRUE(ordinary);
  const auto failed = std::get<app::MutationFailure>(
      std::get<rt::NormalMutationResponse>(std::get<rt::OperationResponse>(ordinary->business))
          .result);
  EXPECT_EQ(failed.status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_TRUE(fs::exists(source()));
  EXPECT_FALSE(fs::exists(destination()));
  system = journal_value(rec::RecoverySystem::initialize(paths));
  EXPECT_TRUE(journal_value(system->journal().enumerate()).empty());
}
TEST_F(MoveRecovery, FatalBeforePublicationLeavesIntentAndCanContinueWithoutReceipt) {
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::PublishRecordDestination>(command))
      throw rt::InvariantError("synthetic interruption before publication");
  };
  move();
  ASSERT_TRUE(last->exception);
  ASSERT_TRUE(last->journal_effects);
  EXPECT_EQ(last->journal_effects->front().evidence.persistence, rec::Persistence::Durable);
  EXPECT_FALSE(history().closed);
  EXPECT_TRUE(fs::exists(source()));
  EXPECT_FALSE(fs::exists(destination()));
  before = {};
  restart();
  attempt();
  expect_complete();
}
TEST_F(MoveRecovery, DuplicateRepresentationsAreRecoveredBeforeCatalogInitialization) {
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::RemoveMovedSource>(command))
      throw rt::InvariantError("after publication");
  };
  move();
  ASSERT_TRUE(last->exception);
  EXPECT_TRUE(fs::exists(source()));
  EXPECT_TRUE(fs::exists(destination()));
  before = {};
  restart();
  EXPECT_EQ(coordinator->status(), storage::CatalogStatus::Unloaded);
  attempt();
  expect_complete();
}
TEST_F(MoveRecovery, IndependentPublishedMovesDoNotDeadlockRecoveryProjection) {
  auto other = core::Document{"second", "independent content", time}.snapshot();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_document(
      other, coordinator->document_creation_callback(), coordinator->creation_check())));
  auto locator = std::visit([](const auto& item) { return item.relative_path; },
                            *catalog.read_view().find_record(other.common.id));
  auto described = repository->describe_move(core::RecordType::Document, other.common.id,
                                             directory.id, modified, locator);
  ASSERT_TRUE(std::holds_alternative<codec::Information>(described));
  const auto second = std::get<codec::Information>(described);
  const auto first = information();
  establish(first);
  establish(second);
#ifndef _WIN32
  const auto child = ::fork();
  ASSERT_GE(child, 0);
  if (child == 0) {
    for (const auto& info : {first, second}) {
      auto published = repository->publish_document_destination(
          info.id, info.destination, info.modified, {}, info.source_path, &info);
      if (!std::holds_alternative<storage::NormalRepository::PublishedRecord>(published))
        ::_exit(2);
    }
    ::_exit(73); // Actual process loss: neither source removal nor Catalog publication.
  }
  int status = 0;
  ASSERT_EQ(::waitpid(child, &status, 0), child);
  ASSERT_TRUE(WIFEXITED(status));
  ASSERT_EQ(WEXITSTATUS(status), 73);
#else
  GTEST_SKIP() << "Requires native child-process interruption";
#endif
  restart();
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::RefreshRequest>(command))
      throw rt::InvariantError("repeated interruption after authoritative progress");
  };
  attempt();
  ASSERT_TRUE(last->exception);
  before = {};
  restart();
  for (int i = 0; i < 6; ++i)
    attempt();
  EXPECT_FALSE(fs::exists(paths.normal_root / first.source_path));
  EXPECT_FALSE(fs::exists(paths.normal_root / second.source_path));
  EXPECT_TRUE(fs::exists(paths.normal_root / first.destination_path));
  EXPECT_TRUE(fs::exists(paths.normal_root / second.destination_path));
  EXPECT_EQ(coordinator->status(), storage::CatalogStatus::Ready);
  EXPECT_FALSE(system->restricted());
  // Successful explicit closure may already have been reclaimed by the next scan.
  EXPECT_TRUE(journal_value(system->journal().enumerate()).empty());
}
TEST_F(MoveRecovery, OtherMoveContextDoesNotHideAnIndependentlyModifiedDuplicate) {
  auto other = core::Document{"second", "independent content", time}.snapshot();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_document(
      other, coordinator->document_creation_callback(), coordinator->creation_check())));
  const auto locator = std::visit([](const auto& item) { return item.relative_path; },
                                  *catalog.read_view().find_record(other.common.id));
  auto described = repository->describe_move(core::RecordType::Document, other.common.id,
                                             directory.id, modified, locator);
  ASSERT_TRUE(std::holds_alternative<codec::Information>(described));
  const auto second = std::get<codec::Information>(described);
  const auto first = information();
  establish(first);
  establish(second);
  for (const auto& info : {first, second}) {
    ASSERT_TRUE(std::holds_alternative<storage::NormalRepository::PublishedRecord>(
        repository->publish_document_destination(info.id, info.destination, info.modified, {},
                                                 info.source_path, &info)));
  }
  const auto changed = paths.normal_root / second.destination_path;
  write(changed, read(changed) + "\nindependently modified");
  const auto protected_conflict = read(changed);
  restart();
  for (int i = 0; i < 4; ++i)
    attempt();
  EXPECT_TRUE(fs::exists(paths.normal_root / first.source_path));
  EXPECT_TRUE(fs::exists(paths.normal_root / second.source_path));
  EXPECT_EQ(read(changed), protected_conflict);
  EXPECT_TRUE(system->restricted());
  for (const auto& ticket : journal_value(system->journal().enumerate()))
    EXPECT_FALSE(
        journal_value(journal_value(system->journal().access(ticket.identity)).history()).closed);
}
TEST_F(MoveRecovery, RecoveryCanRepeatAfterRemovalAndBeforeCatalogPublication) {
  establish(information());
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::RefreshRequest>(command))
      throw rt::InvariantError("before projection");
  };
  attempt();
  ASSERT_TRUE(last->exception);
  EXPECT_FALSE(fs::exists(source()));
  EXPECT_TRUE(fs::exists(destination()));
  EXPECT_FALSE(history().closed);
  before = {};
  restart();
  attempt();
  expect_complete();
}
TEST_F(MoveRecovery, OwnedIncompletePublicationStageIsDiscardedOnlyAfterSourceValidation) {
  const auto info = information();
  establish(info);
  const auto stage = destination().parent_path() / ("." + destination().filename().string() +
                                                    ".tmp-" + info.staging_identity.to_string());
  write(stage, "incomplete staged encoding");
  restart();
  attempt();
  expect_complete();
  EXPECT_FALSE(fs::exists(stage));
}
TEST_F(MoveRecovery, UnknownStageIsPreservedAndBlocksContinuation) {
  const auto info = information();
  establish(info);
  const auto stage = destination().parent_path() / ("." + destination().filename().string() +
                                                    ".tmp-" + core::Id::generate().to_string());
  write(stage, "unassociated information");
  attempt();
  ASSERT_TRUE(recovered);
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(recovered->business));
  EXPECT_TRUE(fs::exists(stage));
  EXPECT_TRUE(fs::exists(source()));
  EXPECT_FALSE(fs::exists(destination()));
  EXPECT_FALSE(history().closed);
  EXPECT_TRUE(system->restricted());
}
TEST_F(MoveRecovery, ConflictingSourceRetainsAllInformationAndResponsibility) {
  const auto info = information();
  establish(info);
  write(source(), read(source()) + "\nexternal change");
  const auto changed = read(source());
  attempt();
  ASSERT_TRUE(recovered);
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(recovered->business));
  EXPECT_EQ(read(source()), changed);
  EXPECT_FALSE(fs::exists(destination()));
  EXPECT_FALSE(history().closed);
  EXPECT_TRUE(system->restricted());
  // An external prerequisite restoration permits another bounded attempt, with
  // no fabricated discharge or rebase of the original Revision.
}
TEST_F(MoveRecovery, StrictRevisionAndCodecContextArePreservedAndValidated) {
  auto info = information();
  info.expected = info.source_revision;
  auto encoded = std::get<std::string>(codec::encode(info));
  auto decoded = codec::decode(encoded);
  ASSERT_TRUE(std::holds_alternative<codec::Information>(decoded));
  EXPECT_EQ(std::get<codec::Information>(decoded).expected, info.expected);
  EXPECT_TRUE(std::holds_alternative<codec::Error>(codec::decode(encoded + "\nunknown = 1\n")));
  auto unsupported = encoded;
  auto position = unsupported.find("version = 1");
  ASSERT_NE(position, std::string::npos);
  unsupported.replace(position, 11, "version = 2");
  EXPECT_TRUE(std::holds_alternative<codec::Error>(codec::decode(unsupported)));
  info.destination_path = "../escape.md";
  EXPECT_TRUE(std::holds_alternative<codec::Error>(codec::encode(info)));
}
TEST_F(MoveRecovery, MissingBothRepresentationsDoesNotAuthorizeRecreation) {
  establish(information());
  fs::remove(source());
  attempt();
  ASSERT_TRUE(recovered);
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(recovered->business));
  EXPECT_FALSE(fs::exists(source()));
  EXPECT_FALSE(fs::exists(destination()));
  EXPECT_FALSE(history().closed);
  EXPECT_TRUE(system->restricted());
}
TEST_F(MoveRecovery, CorruptUnrelatedTicketDoesNotHideSafeMoveProgressOrReleaseRestriction) {
  const auto info = information();
  const auto valid = establish(info);
  std::string corrupt;
  {
    auto ticket = journal_value(system->journal().open("unsupported", "opaque"));
    corrupt = ticket.identity();
  }
  const auto path = journal_root() / (corrupt + ".ticket");
  write(path, "corrupt history retained");
  restart();
  for (int i = 0; i < 3; ++i)
    attempt();
  EXPECT_FALSE(fs::exists(source()));
  EXPECT_TRUE(fs::exists(destination()));
  EXPECT_TRUE(journal_value(journal_value(system->journal().access(valid)).history()).closed);
  EXPECT_EQ(read(path), "corrupt history retained");
  EXPECT_TRUE(system->restricted());
  EXPECT_TRUE(system->diagnostics().discovery_error.has_value());
  EXPECT_FALSE(system->diagnostics().maintenance_attempted);
}
TEST_F(MoveRecovery, AmbiguousJournalStageDoesNotStarveValidatedExistingMove) {
  const auto info = information();
  const auto valid = establish(info);
  const auto unknown = journal_root() / ("." + core::Id::generate().to_string() + ".ticket.tmp-" +
                                         core::Id::generate().to_string());
  write(unknown, "ambiguous foreign evidence");
  restart();
  for (int i = 0; i < 3; ++i)
    attempt();
  EXPECT_FALSE(fs::exists(source()));
  EXPECT_TRUE(fs::exists(destination()));
  EXPECT_TRUE(journal_value(journal_value(system->journal().access(valid)).history()).closed);
  EXPECT_EQ(read(unknown), "ambiguous foreign evidence");
  EXPECT_TRUE(system->restricted());
  EXPECT_TRUE(system->diagnostics().discovery_error.has_value());
  EXPECT_FALSE(system->diagnostics().maintenance_attempted);
  EXPECT_TRUE(std::holds_alternative<rec::JournalError>(system->journal().enumerate()));
}
TEST_F(MoveRecovery, UnsupportedDispatchRemainsOpenAndRestrictsService) {
  journal_value(system->journal().open("future-workflow-v9", "opaque"));
  system->require_discovery();
  attempt();
  EXPECT_TRUE(system->restricted());
  EXPECT_FALSE(history().closed);
  EXPECT_TRUE(fs::exists(source()));
  EXPECT_FALSE(fs::exists(destination()));
}
TEST_F(MoveRecovery, CompleteButUnconfirmedDestinationIsValidatedAndResynchronized) {
  const auto info = information();
  establish(info);
  auto published = repository->publish_document_destination(
      info.id, info.destination, info.modified, {}, info.source_path, &info);
  ASSERT_TRUE(std::holds_alternative<storage::NormalRepository::PublishedRecord>(published));
  published = storage::RepositoryMutationError{
      storage::MutationFailureStage::BeforeAuthoritativeChange,
      storage::StorageError{
          storage::StorageErrorCode::OperationFailure, {}, "release receipt", {}, false},
      {}};
  restart();
  attempt();
  expect_complete();
}
TEST_F(MoveRecovery, AutomaticBootstrapDispatchDoesNotRequireBusinessCaller) {
  const auto info = information();
  establish(info);
  ASSERT_TRUE(std::holds_alternative<storage::NormalRepository::PublishedRecord>(
      repository->publish_document_destination(info.id, info.destination, info.modified, {},
                                               info.source_path, &info)));
  journal_value(system->finalize());
  system.reset();
  rt::BackendContext backend;
  backend.startup_paths = paths;
  ASSERT_EQ(rt::Bootstrap(backend), rt::BackendActionOutcome::Success);
  if (backend.recovery_completion) {
    if (auto* error = std::get_if<app::ApplicationError>(&backend.recovery_completion->business))
      ADD_FAILURE() << "Bootstrap continuation: " << error->message;
  }
  EXPECT_TRUE(backend.initialized);
  EXPECT_FALSE(backend.recovery_system->restricted());
  EXPECT_EQ(backend.coordinator->status(), storage::CatalogStatus::Ready);
  EXPECT_FALSE(fs::exists(source()));
  EXPECT_TRUE(fs::exists(destination()));
  EXPECT_EQ(rt::Finish(backend), rt::BackendActionOutcome::Success);
  system = journal_value(rec::RecoverySystem::initialize(paths));
  EXPECT_TRUE(history().closed);
}
#ifndef _WIN32
thread_local int atomic_syncs = 0, crash_sync = 0;
bool interrupt_sync(int fd) {
  if (++atomic_syncs == crash_sync) _exit(73);
  return fsync(fd) == 0;
}
TEST_F(MoveRecovery, ProcessInterruptionDuringDestinationPublicationPreservesAndContinuesIntent) {
  const auto info = information();
  establish(info);
  // Keep independent source/context durable, then terminate without destructors
  // at the actual Persistence sync boundaries of destination publication.
  journal_value(system->finalize());
  system.reset();
  for (int boundary : {1, 2, 3, 4}) {
    if (fs::exists(destination())) fs::remove(destination());
    for (const auto& item : fs::directory_iterator(destination().parent_path()))
      if (item.path().filename().string().starts_with("." + destination().filename().string() +
                                                      ".tmp-"))
        fs::remove(item.path());
    const auto child = fork();
    ASSERT_GE(child, 0);
    if (child == 0) {
      atomic_syncs = 0;
      crash_sync = boundary;
      persistence::internal::set_atomic_sync_for_testing(interrupt_sync);
      (void)repository->publish_document_destination(info.id, info.destination, info.modified, {},
                                                     info.source_path, &info);
      _exit(74);
    }
    int status = 0;
    ASSERT_EQ(waitpid(child, &status, 0), child);
    ASSERT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 73);
    system = journal_value(rec::RecoverySystem::initialize(paths));
    auto continued = repository->continue_move_destination(info);
    ASSERT_TRUE(std::holds_alternative<storage::NormalRepository::PublishedRecord>(continued));
    EXPECT_EQ(
        std::get<storage::NormalRepository::PublishedRecord>(continued).evidence().destination,
        storage::PersistenceObservation::DurabilityConfirmed);
    // This fixture intentionally does not remove the source between iterations.
    EXPECT_TRUE(fs::exists(source()));
    EXPECT_TRUE(fs::exists(destination()));
    journal_value(system->finalize());
    system.reset();
  }
  system = journal_value(rec::RecoverySystem::initialize(paths));
  restart();
  attempt();
  expect_complete();
}
#endif
} // namespace

#ifndef _WIN32
namespace {
thread_local int injected_sync_count = 0, injected_failure = 0;
bool fail_atomic_sync(int fd) {
  if (++injected_sync_count == injected_failure) {
    errno = EIO;
    return false;
  }
  return fsync(fd) == 0;
}
thread_local int closing_mode = 0;
std::error_code interrupt_close(folio::io::FileHandle& file, std::string_view bytes) {
  if (closing_mode == 3) throw std::logic_error("original close defect");
  const auto count = closing_mode == 1 ? std::size_t{20} : bytes.size();
  if (auto error = file.write(std::as_bytes(std::span{bytes.data(), count}))) return error;
  return std::make_error_code(std::errc::io_error);
}
TEST_F(MoveRecovery, RequiredTicketFailureBeforePublicationPreventsAuthoritativeEffects) {
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::InspectMoveProtection>(command)) {
      injected_sync_count = 0;
      injected_failure = 1;
      persistence::internal::set_atomic_sync_for_testing(fail_atomic_sync);
    }
  };
  move();
  ASSERT_TRUE(ordinary);
  ASSERT_FALSE(last->exception);
  const auto failed = std::get<app::MutationFailure>(
      std::get<rt::NormalMutationResponse>(std::get<rt::OperationResponse>(ordinary->business))
          .result);
  EXPECT_EQ(failed.status, app::AuthoritativeChangeStatus::NotApplied);
  ASSERT_EQ(ordinary->journal_effects.size(), 1u);
  ASSERT_TRUE(ordinary->journal_effects.front().error);
  EXPECT_EQ(ordinary->journal_effects.front().evidence.persistence, rec::Persistence::NotPublished);
  EXPECT_TRUE(fs::exists(source()));
  EXPECT_FALSE(fs::exists(destination()));
  EXPECT_TRUE(system->restricted());
  // Failure is not proof that staged durable intent never existed. Retain the
  // complete Open and let explicit reconciliation confirm and continue it.
  before = {};
  attempt();
  expect_complete();
}
TEST_F(MoveRecovery, UnconfirmedOpenStillLeavesAnAuthorizedDurableResponsibility) {
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::InspectMoveProtection>(command)) {
      injected_sync_count = 0;
      injected_failure = 3;
      persistence::internal::set_atomic_sync_for_testing(fail_atomic_sync);
    }
  };
  move();
  ASSERT_TRUE(ordinary);
  ASSERT_FALSE(last->exception);
  const auto failed = std::get<app::MutationFailure>(
      std::get<rt::NormalMutationResponse>(std::get<rt::OperationResponse>(ordinary->business))
          .result);
  EXPECT_EQ(failed.status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_EQ(ordinary->journal_effects.front().evidence.persistence, rec::Persistence::Published);
  EXPECT_TRUE(fs::exists(source()));
  EXPECT_FALSE(fs::exists(destination()));
  before = {};
  restart();
  attempt();
  expect_complete();
}
TEST_F(MoveRecovery, DestinationSyncFailureIsUnknownAndRecoveryConfirmsProtectionBeforeRemoval) {
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::InspectMoveProtection>(command)) {
      injected_sync_count = 0;
      injected_failure = 7;
      persistence::internal::set_atomic_sync_for_testing(fail_atomic_sync);
    }
  };
  move();
  ASSERT_TRUE(ordinary);
  ASSERT_FALSE(last->exception);
  const auto failed = std::get<app::MutationFailure>(
      std::get<rt::NormalMutationResponse>(std::get<rt::OperationResponse>(ordinary->business))
          .result);
  EXPECT_EQ(failed.status, app::AuthoritativeChangeStatus::Unknown);
  EXPECT_EQ(failed.evidence.steps.front().observation, app::StepObservation::Published);
  EXPECT_TRUE(fs::exists(source()));
  EXPECT_TRUE(fs::exists(destination()));
  before = {};
  restart();
  attempt();
  expect_complete();
}
TEST_F(MoveRecovery, IncompleteCloseLeavesOpenAndClosureFailureRetainsAppliedBusinessEvidence) {
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::InspectMoveProtection>(command)) {
      closing_mode = 1;
      rec::internal::set_journal_hooks_for_testing({interrupt_close, {}, {}});
    }
  };
  move();
  ASSERT_TRUE(ordinary);
  ASSERT_FALSE(last->exception);
  const auto failed = std::get<app::MutationFailure>(
      std::get<rt::NormalMutationResponse>(std::get<rt::OperationResponse>(ordinary->business))
          .result);
  EXPECT_EQ(failed.status, app::AuthoritativeChangeStatus::Applied);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::Applied);
  EXPECT_FALSE(history().closed);
  EXPECT_FALSE(fs::exists(source()));
  EXPECT_TRUE(fs::exists(destination()));
  before = {};
  restart();
  attempt();
  expect_complete();
}
TEST_F(MoveRecovery, CompleteUnconfirmedCloseIsConfirmedWithoutReplayingTheMove) {
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::InspectMoveProtection>(command)) {
      closing_mode = 2;
      rec::internal::set_journal_hooks_for_testing({interrupt_close, {}, {}});
    }
  };
  move();
  ASSERT_TRUE(ordinary);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::Applied);
  const auto destination_bytes = read(destination());
  before = {};
  restart();
  attempt();
  ASSERT_TRUE(recovered);
  EXPECT_TRUE(std::holds_alternative<std::monostate>(recovered->business));
  EXPECT_TRUE(recovered->effects.empty());
  EXPECT_TRUE(journal_value(system->journal().enumerate()).empty());
  EXPECT_EQ(system->diagnostics().reclaimed, 1u);
  EXPECT_FALSE(system->restricted());
  EXPECT_EQ(read(destination()), destination_bytes);
}
TEST_F(MoveRecovery, FatalCloseRetainsOriginalExceptionAndAppliedEffects) {
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::InspectMoveProtection>(command)) {
      closing_mode = 3;
      rec::internal::set_journal_hooks_for_testing({interrupt_close, {}, {}});
    }
  };
  move();
  ASSERT_TRUE(last->exception);
  ASSERT_TRUE(last->effects);
  ASSERT_EQ(last->effects->size(), 1u);
  EXPECT_EQ(last->effects->front().status, app::AuthoritativeChangeStatus::Applied);
  ASSERT_TRUE(last->journal_effects);
  EXPECT_EQ(last->journal_effects->size(), 2u);
  try {
    std::rethrow_exception(last->exception);
  } catch (const rec::JournalFatal& fatal) {
    try {
      std::rethrow_exception(fatal.cause);
    } catch (const std::logic_error& cause) {
      EXPECT_STREQ(cause.what(), "original close defect");
    }
  }
  EXPECT_FALSE(history().closed);
  before = {};
  restart();
  attempt();
  expect_complete();
}
TEST_F(MoveRecovery, RepeatedRecoveryInterruptionDoesNotAbandonOrDuplicatePublication) {
  establish(information());
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::RemoveMovedSource>(command))
      throw rt::InvariantError("repeated interruption");
  };
  for (int interruption = 0; interruption < 3; ++interruption) {
    attempt();
    ASSERT_TRUE(last->exception);
    EXPECT_TRUE(fs::exists(source()));
    EXPECT_TRUE(fs::exists(destination()));
    EXPECT_FALSE(history().closed);
    EXPECT_EQ(history().events.size(), 1u);
    restart();
  }
  before = {};
  attempt();
  expect_complete();
}
TEST_F(MoveRecovery, StagingCleanupInterruptionIsRetryableAndDoesNotDiscardSource) {
  const auto info = information();
  establish(info);
  const auto stage = destination().parent_path() / ("." + destination().filename().string() +
                                                    ".tmp-" + info.staging_identity.to_string());
  write(stage, "partial");
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::ContinueMoveDestination>(command))
      persistence::internal::set_lifecycle_sync_for_testing([](int) {
        errno = EIO;
        return false;
      });
  };
  attempt();
  ASSERT_TRUE(recovered);
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(recovered->business));
  EXPECT_TRUE(fs::exists(source()));
  EXPECT_FALSE(history().closed);
  before = {};
  restart();
  attempt();
  expect_complete();
}
TEST_F(MoveRecovery, ProcessInterruptionDuringOpenIsReconciledBeforeAutomaticDispatch) {
  const auto info = information();
  const auto payload = std::get<std::string>(codec::encode(info));
  journal_value(system->finalize());
  system.reset();
  const auto child = fork();
  ASSERT_GE(child, 0);
  if (child == 0) {
    auto child_system = journal_value(rec::RecoverySystem::initialize(paths));
    atomic_syncs = 0;
    crash_sync = 2;
    persistence::internal::set_atomic_sync_for_testing(interrupt_sync);
    (void)child_system->journal().open(codec::dispatch_key, payload);
    _exit(74);
  }
  int status = 0;
  ASSERT_EQ(waitpid(child, &status, 0), child);
  ASSERT_TRUE(WIFEXITED(status));
  EXPECT_EQ(WEXITSTATUS(status), 73);
  system = journal_value(rec::RecoverySystem::initialize(paths));
  EXPECT_TRUE(std::holds_alternative<rec::JournalError>(system->journal().enumerate()));
  restart();
  attempt();
  expect_complete();
}
} // namespace
#endif

#ifndef _WIN32
namespace {
TEST_F(MoveRecovery, RuntimeAutomaticallyRetriesBlockedStartupAndRestoresEligibleService) {
  using namespace std::chrono_literals;
  const auto original = read(source());
  establish(information());
  write(source(), original + "\nconflicting external state");
  journal_value(system->finalize());
  system.reset();
  rt::BackendContext backend;
  backend.startup_paths = paths;
  ASSERT_EQ(rt::Bootstrap(backend), rt::BackendActionOutcome::Success);
  EXPECT_FALSE(backend.initialized);
  EXPECT_TRUE(backend.recovery_system->restricted());
  rt::BackendActionOutcome served{};
  std::jthread lifecycle([&] { served = rt::Serve(backend); });
  struct Cleanup {
    std::function<void()> action;
    ~Cleanup() { action(); }
  } cleanup{[&] {
    backend.fatal_errors.report(rt::IpcError{rt::IpcErrorCode::IoError, "synthetic test stop"});
    if (lifecycle.joinable()) lifecycle.join();
    (void)rt::Stopping(backend);
    if (backend.recovery_completion) {
      if (auto* error = std::get_if<app::ApplicationError>(&backend.recovery_completion->business))
        ADD_FAILURE() << "Last automatic continuation: " << error->message;
    }
    (void)rt::Finish(backend);
  }};
  const auto settings = std::get<rt::ConnectionSettings>(rt::connection_settings(paths));
  auto blocked = app::ConnectionSession::connect(settings);
  ASSERT_TRUE(std::holds_alternative<rt::IpcError>(blocked));
  EXPECT_TRUE(fs::exists(source()));
  EXPECT_FALSE(fs::exists(destination()));
  // Restore the exact original prerequisite. The Backend must make progress
  // without a business request invoking any dispatcher or an external restart.
  write(source(), original);
  const auto deadline = std::chrono::steady_clock::now() + 6s;
  std::unique_ptr<app::ConnectionSession> connected;
  while (std::chrono::steady_clock::now() < deadline) {
    auto acquired = app::ConnectionSession::connect(settings);
    if (auto* value = std::get_if<std::unique_ptr<app::ConnectionSession>>(&acquired)) {
      connected = std::move(*value);
      break;
    }
    std::this_thread::sleep_for(30ms);
  }
  ASSERT_TRUE(connected) << "Automatic retry did not restore readiness";
  {
    folio::test::BlockingFrontend frontend(connected);
    auto loaded = frontend.load_document(document.common.id);
    ASSERT_TRUE(std::holds_alternative<app::Annotated<core::Document::Snapshot>>(loaded));
    EXPECT_EQ(std::get<app::Annotated<core::Document::Snapshot>>(loaded).value.directory_id,
              directory.id);
  }
  EXPECT_FALSE(fs::exists(source()));
  EXPECT_TRUE(fs::exists(destination()));
}
} // namespace
#endif

#ifndef _WIN32
namespace {
std::atomic<bool> block_runtime_removal{false};
bool runtime_source_removal(const fs::path& path, std::error_code& error) {
  if (block_runtime_removal.load()) {
    error = std::make_error_code(std::errc::permission_denied);
    return false;
  }
  return fs::remove(path, error);
}
TEST_F(MoveRecovery, RuntimeFailedMoveIsAutomaticallyContinuedWithoutAnotherBusinessRequest) {
  using namespace std::chrono_literals;
  journal_value(system->finalize());
  system.reset();
  rt::BackendContext backend;
  backend.startup_paths = paths;
  ASSERT_EQ(rt::Bootstrap(backend), rt::BackendActionOutcome::Success);
  block_runtime_removal = true;
  storage::internal::repository_test_hooks.remove_source = runtime_source_removal;
  std::jthread lifecycle([&] { (void)rt::Serve(backend); });
  struct Cleanup {
    std::function<void()> action;
    ~Cleanup() { action(); }
  } cleanup{[&] {
    block_runtime_removal = false;
    backend.fatal_errors.report(rt::IpcError{rt::IpcErrorCode::IoError, "synthetic test stop"});
    if (lifecycle.joinable()) lifecycle.join();
    (void)rt::Stopping(backend);
    (void)rt::Finish(backend);
    storage::internal::repository_test_hooks = {};
  }};
  const auto settings = std::get<rt::ConnectionSettings>(rt::connection_settings(paths));
  auto acquired = app::ConnectionSession::connect(settings);
  ASSERT_TRUE(std::holds_alternative<std::unique_ptr<app::ConnectionSession>>(acquired));
  auto session = std::get<std::unique_ptr<app::ConnectionSession>>(std::move(acquired));
  folio::test::BlockingFrontend frontend(session);
  auto moved =
      frontend.move(app::MutationId::generate(), document.common.id, directory.id, modified);
  const auto* confirmed = std::get_if<app::MutationResponse<core::RecordMetadata>>(&moved);
  ASSERT_TRUE(confirmed);
  const auto* failed = std::get_if<app::MutationFailure>(&confirmed->result);
  ASSERT_TRUE(failed);
  EXPECT_EQ(failed->status, app::AuthoritativeChangeStatus::PartiallyApplied);
  auto restricted = frontend.load_document(document.common.id);
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(restricted));
  EXPECT_TRUE(fs::exists(source()));
  EXPECT_TRUE(fs::exists(destination()));
  block_runtime_removal = false;
  // Querying does not dispatch Recovery; the existing coordinator's timer does.
  const auto deadline = std::chrono::steady_clock::now() + 6s;
  bool ready = false;
  while (std::chrono::steady_clock::now() < deadline) {
    auto loaded = frontend.load_document(document.common.id);
    if (auto* value = std::get_if<app::Annotated<core::Document::Snapshot>>(&loaded)) {
      ready = value->value.directory_id == directory.id;
      if (ready) break;
    }
    std::this_thread::sleep_for(30ms);
  }
  EXPECT_TRUE(ready);
  EXPECT_FALSE(fs::exists(source()));
  EXPECT_TRUE(fs::exists(destination()));
}
} // namespace
#endif

namespace {
TEST_F(MoveRecovery, ConflictingDestinationAndUnrelatedDuplicateAreNeverOverwrittenOrRemoved) {
  const auto info = information();
  establish(info);
  ASSERT_TRUE(std::holds_alternative<storage::NormalRepository::PublishedRecord>(
      repository->publish_document_destination(info.id, info.destination, info.modified, {},
                                               info.source_path, &info)));
  write(destination(), read(destination()) + "\nexternal destination change");
  const auto conflict = read(destination());
  attempt();
  ASSERT_TRUE(recovered);
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(recovered->business));
  EXPECT_EQ(read(destination()), conflict);
  EXPECT_TRUE(fs::exists(source()));
  EXPECT_FALSE(history().closed);
}
TEST_F(MoveRecovery, UnrelatedIdentityDuplicateBlocksBeforeAnyPublication) {
  establish(information());
  const auto duplicate = source().parent_path() / "unexpected-copy.md";
  write(duplicate, read(source()));
  attempt();
  ASSERT_TRUE(recovered);
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(recovered->business));
  EXPECT_TRUE(fs::exists(source()));
  EXPECT_TRUE(fs::exists(duplicate));
  EXPECT_FALSE(fs::exists(destination()));
  EXPECT_FALSE(history().closed);
}
TEST_F(MoveRecovery, TodoRecoveryUsesTheSameCapabilitiesWithoutLosingNotesOrCheckboxes) {
  auto todo = core::Todo{"todo", "preserved notes", time}.snapshot();
  todo.checkboxes = {{"preserved checkbox", true}};
  const auto target = core::Directory{core::DirectoryKind::Todo, "todo target"}.snapshot();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_todo(
      todo, coordinator->todo_creation_callback(), coordinator->creation_check())));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_directory(
      core::DirectoryKind::Todo, target, coordinator->directory_creation_callback(),
      coordinator->creation_check())));
  const auto locator =
      std::get<storage::TodoMetadata>(*catalog.read_view().find_record(todo.common.id))
          .relative_path;
  auto described = repository->describe_move(core::RecordType::Todo, todo.common.id, target.id,
                                             modified, locator);
  ASSERT_TRUE(std::holds_alternative<codec::Information>(described));
  const auto info = std::get<codec::Information>(described);
  establish(info);
  restart();
  attempt();
  ASSERT_TRUE(recovered);
  if (auto* error = std::get_if<app::ApplicationError>(&recovered->business))
    FAIL() << error->message;
  EXPECT_FALSE(fs::exists(paths.normal_root / locator));
  auto loaded = repository->load_todo(todo.common.id, info.destination_path);
  ASSERT_TRUE(std::holds_alternative<core::Todo::Snapshot>(loaded));
  const auto& saved = std::get<core::Todo::Snapshot>(loaded);
  EXPECT_EQ(saved.notes, todo.notes);
  ASSERT_EQ(saved.checkboxes.size(), 1u);
  EXPECT_EQ(saved.checkboxes.front().content, todo.checkboxes.front().content);
  EXPECT_TRUE(saved.checkboxes.front().completed);
  EXPECT_EQ(saved.directory_id, target.id);
  EXPECT_TRUE(history().closed);
}
#ifndef _WIN32
bool exit_after_source_unlink(int) {
  _exit(75);
}
TEST_F(MoveRecovery, ProcessInterruptionAfterUnlinkRequiresConfirmationBeforeClosure) {
  const auto info = information();
  establish(info);
  journal_value(system->finalize());
  system.reset();
  const auto child = fork();
  ASSERT_GE(child, 0);
  if (child == 0) {
    auto receipt = repository->publish_document_destination(
        info.id, info.destination, info.modified, {}, info.source_path, &info);
    if (!std::holds_alternative<storage::NormalRepository::PublishedRecord>(receipt)) _exit(76);
    storage::internal::repository_test_hooks.sync_source = exit_after_source_unlink;
    (void)repository->remove_published_source(
        std::get<storage::NormalRepository::PublishedRecord>(receipt));
    _exit(77);
  }
  int status = 0;
  ASSERT_EQ(waitpid(child, &status, 0), child);
  ASSERT_TRUE(WIFEXITED(status));
  EXPECT_EQ(WEXITSTATUS(status), 75);
  EXPECT_FALSE(fs::exists(source()));
  EXPECT_TRUE(fs::exists(destination()));
  system = journal_value(rec::RecoverySystem::initialize(paths));
  restart();
  attempt();
  expect_complete();
}
#endif
} // namespace

#ifndef _WIN32
namespace {
thread_local bool throw_recovery_sync = false;
bool recovery_publication_sync(int fd) {
  if (++injected_sync_count == 3) {
    if (throw_recovery_sync) throw std::logic_error("original Recovery publication defect");
    errno = EIO;
    return false;
  }
  return fsync(fd) == 0;
}
TEST_F(MoveRecovery, RecoveryPublicationFailureRetainsPublishedEvidenceAndCanRetry) {
  establish(information());
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::ContinueMoveDestination>(command)) {
      injected_sync_count = 0;
      throw_recovery_sync = false;
      persistence::internal::set_atomic_sync_for_testing(recovery_publication_sync);
    }
  };
  attempt();
  ASSERT_TRUE(recovered);
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(recovered->business));
  ASSERT_EQ(recovered->effects.size(), 1u);
  EXPECT_EQ(recovered->effects.front().status, app::AuthoritativeChangeStatus::Unknown);
  EXPECT_EQ(recovered->effects.front().evidence.steps.front().observation,
            app::StepObservation::Published);
  EXPECT_FALSE(history().closed);
  EXPECT_TRUE(fs::exists(source()));
  before = {};
  restart();
  attempt();
  expect_complete();
}
TEST_F(MoveRecovery, RecoveryPublicationFatalRetainsUnknownEvidenceAndOriginalCause) {
  establish(information());
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::ContinueMoveDestination>(command)) {
      injected_sync_count = 0;
      throw_recovery_sync = true;
      persistence::internal::set_atomic_sync_for_testing(recovery_publication_sync);
    }
  };
  attempt();
  ASSERT_TRUE(last->exception);
  ASSERT_TRUE(last->effects);
  ASSERT_EQ(last->effects->size(), 1u);
  EXPECT_EQ(last->effects->front().status, app::AuthoritativeChangeStatus::Unknown);
  EXPECT_EQ(last->effects->front().evidence.steps.front().observation,
            app::StepObservation::Unknown);
  try {
    std::rethrow_exception(last->exception);
  } catch (const std::logic_error& error) {
    EXPECT_STREQ(error.what(), "original Recovery publication defect");
  }
  EXPECT_FALSE(history().closed);
  EXPECT_TRUE(fs::exists(source()));
  before = {};
  restart();
  attempt();
  expect_complete();
}
} // namespace
#endif

namespace {
TEST_F(MoveRecovery, DisappearingKnownTicketIsNotInterpretedAsClosureOrDischarge) {
  const auto id = establish(information());
  {
    auto observed = journal_value(system->discover_ticket());
    ASSERT_TRUE(observed);
    EXPECT_EQ(observed->identity(), id);
  }
  fs::remove(journal_root() /
             (id + ".ticket")); // explicit external loss outside preservation assumptions
  attempt();
  ASSERT_TRUE(recovered);
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(recovered->business));
  EXPECT_TRUE(system->restricted());
  EXPECT_TRUE(fs::exists(source()));
  EXPECT_FALSE(fs::exists(destination()));
}
} // namespace

namespace {
TEST_F(MoveRecovery, ReservedMoveOpenCannotBypassReservationOrOriginalRevisionValidation) {
  auto info = information();
  info.expected = info.source_revision;
  const auto payload = std::get<std::string>(codec::encode(info));
  auto run = [&](bool scoped) {
    rt::EditLocks edit_locks;
    rt::RequestCoordinator execution(2, 1, {}, {}, {}, contracts(edit_locks));
    rt::CommandBuilder<std::monostate> builder;
    auto open = builder.constant(rt::OpenJournalTicket{std::string(codec::dispatch_key), payload});
    if (scoped) {
      auto publication = builder.constant(rt::PublishRecordDestination{
          info.id, info.type, info.source, info.destination, info.modified, info.source_revision});
      auto result = builder.scope_for<rt::PublishRecordDestination, std::monostate>(
          publication, std::nullopt, [&](auto& scope) {
            [[maybe_unused]] auto opened = scope.execute_required(open);
            return scope.constant(std::monostate{});
          });
      builder.return_value(result);
    } else {
      [[maybe_unused]] auto opened = builder.execute_required(open);
      builder.return_value(builder.constant(std::monostate{}));
    }
    recovered.reset();
    last = execution.submit(
        {}, rt::ExecutionContext{{}, app::MutationId::generate(), {}}, builder.finish(),
        [&](rt::ProcessCompletion<std::monostate> result) -> rt::RequestCoordinator::Result {
          recovered = std::move(result);
          return rt::Message{rt::MessageKind::Response, {}};
        });
    execution.drain();
  };
  run(false);
  ASSERT_TRUE(recovered);
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(recovered->business));
  EXPECT_EQ(std::get<app::ApplicationError>(recovered->business).reason,
            app::ErrorReason::InvalidReservation);
  EXPECT_TRUE(journal_value(system->journal().enumerate()).empty());
  write(source(), read(source()) + "\nchanged since authorization base");
  run(true);
  ASSERT_TRUE(recovered);
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(recovered->business));
  EXPECT_EQ(std::get<app::ApplicationError>(recovered->business).reason,
            app::ErrorReason::RevisionConflict);
  EXPECT_TRUE(journal_value(system->journal().enumerate()).empty());
  EXPECT_FALSE(fs::exists(destination()));
}
TEST_F(MoveRecovery, ReservedMoveDispatchRequiresBusinessContractsEvenWithoutNativeStorageAccess) {
  const auto payload = std::get<std::string>(codec::encode(information()));
  rt::CommandBuilder<std::monostate> builder;
  [[maybe_unused]] auto opened =
      builder.execute_required(rt::OpenJournalTicket{std::string(codec::dispatch_key), payload});
  builder.return_value(builder.constant(std::monostate{}));
  rt::RequestCoordinator execution(1, 1);
  last = execution.submit(
      {}, rt::ExecutionContext{}, builder.finish(),
      [&](rt::ProcessCompletion<std::monostate> result) -> rt::RequestCoordinator::Result {
        recovered = std::move(result);
        return rt::Message{rt::MessageKind::Response, {}};
      });
  execution.drain();
  ASSERT_TRUE(recovered);
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(recovered->business));
  EXPECT_EQ(std::get<app::ApplicationError>(recovered->business).reason,
            app::ErrorReason::InvalidReservation);
  EXPECT_TRUE(journal_value(system->journal().enumerate()).empty());
}
} // namespace

namespace {
TEST_F(MoveRecovery, OwnedRecordContinuationPreservesItsOriginalOwner) {
  const auto declaration =
      "[Child](folio://document/?id=" + document.common.id.to_string() + "&rel=owned)";
  const auto owner = core::Document{"owner", declaration, time}.snapshot();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_document(owner)));
  document.common.root_owned = false;
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      repository->update_document(document, source().lexically_relative(paths.normal_root))));
  ASSERT_TRUE(
      std::holds_alternative<std::vector<storage::ExcludedObject>>(coordinator->refresh_all()));
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::RemoveMovedSource>(command))
      throw rt::InvariantError("owned Move interruption");
  };
  move();
  ASSERT_TRUE(last->exception);
  const auto decoded = codec::decode(history().events.front().information);
  ASSERT_TRUE(std::holds_alternative<codec::Information>(decoded));
  EXPECT_EQ(std::get<codec::Information>(decoded).owner, owner.common.id);
  before = {};
  restart();
  attempt();
  expect_complete();
  EXPECT_EQ(catalog.read_view().owner(document.common.id), owner.common.id);
}
TEST_F(MoveRecovery, ChangedOwnerBlocksEvenWhenTheProtectedRecordBytesStillMatch) {
  const auto declaration =
      "[Child](folio://document/?id=" + document.common.id.to_string() + "&rel=owned)";
  auto owner = core::Document{"owner", declaration, time}.snapshot();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_document(owner)));
  document.common.root_owned = false;
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      repository->update_document(document, source().lexically_relative(paths.normal_root))));
  ASSERT_TRUE(
      std::holds_alternative<std::vector<storage::ExcludedObject>>(coordinator->refresh_all()));
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::PublishRecordDestination>(command))
      throw rt::InvariantError("before owned publication");
  };
  move();
  ASSERT_TRUE(last->exception);
  const auto unchanged_child = read(source());
  owner.content = "external ownership release";
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->update_document(owner)));
  const auto replacement = core::Document{"different owner", declaration, time}.snapshot();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_document(replacement)));
  before = {};
  restart();
  attempt();
  ASSERT_TRUE(recovered);
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(recovered->business));
  EXPECT_TRUE(system->restricted());
  EXPECT_FALSE(history().closed);
  EXPECT_EQ(read(source()), unchanged_child);
  EXPECT_FALSE(fs::exists(destination()));
}
} // namespace
