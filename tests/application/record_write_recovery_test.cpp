#include "instruction_test_access.hpp"
#include "operations/record_write_recovery.hpp"
#include "blocking_frontend.hpp"
#include "frontend/connection/connection_session.hpp"
#include "operations/record_processes.hpp"
#include "runtime/backend_states.hpp"
#include "runtime/invariant_error.hpp"
#include "codec/move_recovery.hpp"
#include "codec/record_write_recovery.hpp"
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
class RecordWriteRecovery : public testing::Test {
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
      if (item.is_directory() && !item.path().filename().string().ends_with(".payloads"))
        return item.path();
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
  void submit(rt::MutationPayload payload) {
    ordinary.reset();
    rt::EditLocks edit_locks;
    rt::RequestCoordinator execution(4, 1, {}, {}, {}, contracts(edit_locks));
    auto submission = rt::command_submission(
        rt::MutationRequest{app::MutationId::generate(), std::move(payload)}, {});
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
  void save(std::string content = "replacement body") {
    app::Revision revision{};
    auto loaded = repository->load_document(document.common.id, {}, &revision);
    ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(loaded));
    submit(
        rt::UpdateDocumentRequest{document.common.id,
                                  {document.common.title, std::move(content), document.common.tags},
                                  modified,
                                  revision,
                                  false});
  }
  void create(std::string content = "created body") {
    submit(rt::CreateDocumentRequest{{"new document", std::move(content), {}}, time, modified, {}});
  }
  folio::codec::record_write_recovery::Information write_information() {
    auto decoded =
        folio::codec::record_write_recovery::decode(history().events.front().information);
    if (auto* error = std::get_if<folio::codec::record_write_recovery::Error>(&decoded))
      throw std::runtime_error(error->message);
    return std::get<folio::codec::record_write_recovery::Information>(std::move(decoded));
  }
  void expect_write_complete() {
    ASSERT_TRUE(recovered);
    if (auto* error = std::get_if<app::ApplicationError>(&recovered->business))
      FAIL() << error->message;
    EXPECT_TRUE(history().closed);
    EXPECT_FALSE(system->restricted());
    EXPECT_EQ(coordinator->status(), storage::CatalogStatus::Ready);
  }
};

namespace write_codec = folio::codec::record_write_recovery;
storage::StorageResult<std::monostate> reject_record_write(const fs::path& path, std::string_view,
                                                           bool) {
  return folio::persistence::FileError{
      folio::persistence::FileErrorCode::IoError, path, "injected write refusal", {}, false};
}
storage::StorageResult<std::monostate>
publish_without_confirmation(const fs::path& path, std::string_view bytes, bool create) {
  auto written = create ? folio::persistence::create_file_atomic(path, bytes)
                        : folio::persistence::replace_file_atomic(path, bytes);
  if (auto* error = std::get_if<folio::persistence::FileError>(&written)) return *error;
  return folio::persistence::FileError{folio::persistence::FileErrorCode::DurabilityFailure,
                                       path,
                                       "injected unconfirmed publication",
                                       {},
                                       true};
}
TEST_F(RecordWriteRecovery, SaveProtectsThenClosesAndKeepsEvidenceSeparate) {
  save();
  ASSERT_TRUE(ordinary);
  ASSERT_FALSE(last->exception);
  EXPECT_EQ(ordinary->effects.size(), 1u);
  ASSERT_EQ(ordinary->journal_effects.size(), 1u);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::Applied);
  EXPECT_EQ(history().events.front().dispatch_key, write_codec::save_key);
  EXPECT_TRUE(history().closed);
  EXPECT_EQ(history().events.front().information.find("replacement body"), std::string::npos);
  EXPECT_NE(read(source()).find("replacement body"), std::string::npos);
}
TEST_F(RecordWriteRecovery, CreateRetainsAllocatedIdentityAndClosesAfterProjection) {
  create();
  ASSERT_TRUE(ordinary);
  ASSERT_FALSE(last->exception);
  const auto info = write_information();
  EXPECT_FALSE(info.base);
  EXPECT_EQ(history().events.front().dispatch_key, write_codec::create_key);
  EXPECT_NE(info.id, document.common.id);
  EXPECT_TRUE(history().closed);
  EXPECT_TRUE(catalog.read_view().contains_entry(info.id));
}
TEST_F(RecordWriteRecovery, SaveFailureBeforePublicationRetainsIntendedBytesAcrossRestart) {
  const auto original = read(source());
  storage::internal::repository_test_hooks.write = reject_record_write;
  save();
  ASSERT_TRUE(ordinary);
  EXPECT_FALSE(history().closed);
  EXPECT_EQ(read(source()), original);
  EXPECT_TRUE(system->restricted());
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
  EXPECT_NE(read(source()).find("replacement body"), std::string::npos);
}
TEST_F(RecordWriteRecovery, TemporaryNoSpaceDoesNotDischargeActivatedSaveAcrossRestart) {
  const auto original = read(source());
  storage::internal::repository_test_hooks.write =
      +[](const fs::path& path, std::string_view, bool) -> storage::StorageResult<std::monostate> {
    return persistence::FileError{persistence::FileErrorCode::IoError, path,
                                  "synthetic capacity exhaustion",
                                  std::make_error_code(std::errc::no_space_on_device), false};
  };
  save("retained despite temporary exhaustion");
  ASSERT_TRUE(ordinary);
  ASSERT_EQ(ordinary->effects.size(), 1u);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::NotApplied);
  const auto info = write_information();
  const auto payload = system->payload_root() / (info.artifact.to_string() + ".payload");
  const auto protected_bytes = read(payload);
  restart();
  attempt();
  ASSERT_TRUE(recovered);
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(recovered->business));
  EXPECT_FALSE(history().closed);
  EXPECT_TRUE(system->restricted());
  EXPECT_EQ(read(source()), original);
  EXPECT_EQ(read(payload), protected_bytes);
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
  EXPECT_NE(read(source()).find("retained despite temporary exhaustion"), std::string::npos);
}
TEST_F(RecordWriteRecovery, CreateBeforePublicationRecoversSameIdentityAcrossRestart) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  create();
  const auto info = write_information();
  EXPECT_FALSE(fs::exists(paths.normal_root / info.path));
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
  auto loaded = repository->load_document(info.id, info.path);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(loaded));
  EXPECT_EQ(std::get<core::Document::Snapshot>(loaded).common.id, info.id);
}
TEST_F(RecordWriteRecovery, SaveUnconfirmedPublicationIsReconfirmedWithoutHistoricalReceipt) {
  storage::internal::repository_test_hooks.write = publish_without_confirmation;
  save();
  ASSERT_TRUE(ordinary);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::Unknown);
  EXPECT_FALSE(history().closed);
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
}
TEST_F(RecordWriteRecovery, CreateUnconfirmedPublicationReusesIdentity) {
  storage::internal::repository_test_hooks.write = publish_without_confirmation;
  create();
  const auto info = write_information();
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
  EXPECT_EQ(write_information().id, info.id);
}
TEST_F(RecordWriteRecovery, SaveDoesNotOverwriteSubsequentlyModifiedRecord) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  save();
  storage::internal::repository_test_hooks = {};
  auto externally_changed = document;
  externally_changed.content = "external subsequent edit";
  ASSERT_TRUE(
      std::holds_alternative<std::monostate>(repository->update_document(externally_changed)));
  const auto changed = read(source());
  restart();
  attempt();
  EXPECT_TRUE(system->restricted());
  EXPECT_FALSE(history().closed);
  EXPECT_EQ(read(source()), changed);
}
TEST_F(RecordWriteRecovery, SaveMissingBaseRemainsProtectedAndBlocked) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  save();
  storage::internal::repository_test_hooks = {};
  fs::remove(source());
  restart();
  attempt();
  EXPECT_TRUE(system->restricted());
  EXPECT_FALSE(history().closed);
  EXPECT_FALSE(fs::exists(source()));
}
TEST_F(RecordWriteRecovery, CreateConflictingPublicationIsNeverOverwritten) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  create();
  auto info = write_information();
  storage::internal::repository_test_hooks = {};
  auto conflicting = document;
  conflicting.common.id = info.id;
  conflicting.content = "conflicting creation";
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_document(conflicting)));
  const auto bytes = read(paths.normal_root / info.path);
  restart();
  attempt();
  EXPECT_TRUE(system->restricted());
  EXPECT_FALSE(history().closed);
  EXPECT_EQ(read(paths.normal_root / info.path), bytes);
}
TEST_F(RecordWriteRecovery, RepeatedInterruptedSaveContinuationRetainsPayload) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  save();
  restart();
  for (int i = 0; i < 3; ++i) {
    attempt();
    EXPECT_TRUE(system->restricted());
    EXPECT_FALSE(history().closed);
    restart();
  }
  storage::internal::repository_test_hooks = {};
  attempt();
  expect_write_complete();
}
TEST_F(RecordWriteRecovery, RepeatedInterruptedCreateContinuationRetainsIdentity) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  create();
  const auto id = write_information().id;
  for (int i = 0; i < 3; ++i) {
    restart();
    attempt();
    EXPECT_EQ(write_information().id, id);
    EXPECT_FALSE(history().closed);
  }
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
}
TEST_F(RecordWriteRecovery, PayloadLargerThanJournalEventIsProtectedIndependently) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  const std::string body(2 * 1024 * 1024, 's');
  save(body);
  EXPECT_LT(history().events.front().information.size(), 64 * 1024u);
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
  auto loaded = repository->load_document(document.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(loaded));
  EXPECT_EQ(std::get<core::Document::Snapshot>(loaded).content, body);
}
TEST_F(RecordWriteRecovery, CorruptProtectedPayloadIsRetainedAndBlocksContinuation) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  save();
  const auto info = write_information();
  const auto path = system->payload_root() / (info.artifact.to_string() + ".payload");
  write(path, "corrupt protected bytes");
  const auto original = read(source());
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  EXPECT_FALSE(history().closed);
  EXPECT_TRUE(system->restricted());
  EXPECT_EQ(read(source()), original);
  EXPECT_EQ(read(path), "corrupt protected bytes");
}
TEST_F(RecordWriteRecovery, OwnedSaveStageCanBeDiscardedButUnrelatedStageCannot) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  save();
  const auto info = write_information();
  const auto owned = source().parent_path() /
                     ("." + source().filename().string() + ".tmp-" + info.artifact.to_string());
  const auto unrelated =
      source().parent_path() / ("." + source().filename().string() + ".tmp-other");
  write(owned, "partial owned write");
  write(unrelated, "unowned protected bytes");
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  EXPECT_FALSE(fs::exists(owned));
  EXPECT_EQ(read(unrelated), "unowned protected bytes");
  EXPECT_TRUE(system->restricted());
  EXPECT_FALSE(history().closed);
}
TEST_F(RecordWriteRecovery, OwnedCreateStageIsReconciledFromIndependentProtectedPayload) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  create();
  const auto info = write_information();
  const auto target = paths.normal_root / info.path;
  const auto stage = target.parent_path() /
                     ("." + target.filename().string() + ".tmp-" + info.artifact.to_string());
  write(stage, "incomplete staged creation");
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
  EXPECT_FALSE(fs::exists(stage));
}
TEST_F(RecordWriteRecovery, RevisionConflictDoesNotActivateResponsibility) {
  submit(rt::UpdateDocumentRequest{
      document.common.id, {"title", "invalid base", {}}, modified, app::Revision{}, false});
  ASSERT_TRUE(ordinary);
  EXPECT_TRUE(journal_value(system->journal().enumerate()).empty());
  EXPECT_NE(read(source()).find("protected body"), std::string::npos);
}
TEST_F(RecordWriteRecovery, RequiredProtectionUnavailableRefusesSaveAndCreate) {
  journal_value(system->finalize());
  system.reset();
  const auto original = read(source());
  save();
  ASSERT_TRUE(ordinary);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_EQ(read(source()), original);
  create();
  ASSERT_TRUE(ordinary);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::NotApplied);
}
TEST_F(RecordWriteRecovery, StrictContextCodecRejectsTraversalUnknownFieldsAndVersion) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  save();
  auto info = write_information();
  auto encoded = std::get<std::string>(write_codec::encode(info));
  EXPECT_TRUE(
      std::holds_alternative<write_codec::Error>(write_codec::decode(encoded + "\nunknown = 1\n")));
  info.path = "../outside.md";
  EXPECT_TRUE(std::holds_alternative<write_codec::Error>(write_codec::encode(info)));
  const auto at = encoded.find("version = 1");
  ASSERT_NE(at, std::string::npos);
  encoded.replace(at, 11, "version = 2");
  EXPECT_TRUE(std::holds_alternative<write_codec::Error>(write_codec::decode(encoded)));
}
} // namespace
#ifndef _WIN32
namespace {
thread_local int write_close_mode = 0;
std::error_code interrupt_write_close(folio::io::FileHandle& file, std::string_view bytes) {
  if (write_close_mode == 2) throw std::logic_error("original Record closure defect");
  if (auto error = file.write(
          std::as_bytes(std::span{bytes.data(), std::min(bytes.size(), std::size_t{20})})))
    return error;
  return std::make_error_code(std::errc::io_error);
}
TEST_F(RecordWriteRecovery, IncompleteCloseRetainsAppliedSaveAndRecoveryClosesExplicitly) {
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::PersistMutation>(command)) {
      write_close_mode = 1;
      rec::internal::set_journal_hooks_for_testing({interrupt_write_close, {}, {}});
    }
  };
  save();
  ASSERT_TRUE(ordinary);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::Applied);
  EXPECT_FALSE(history().closed);
  EXPECT_TRUE(system->restricted());
  before = {};
  restart();
  attempt();
  expect_write_complete();
}
TEST_F(RecordWriteRecovery, FatalClosePreservesOriginalCauseAppliedEffectAndJournalEvidence) {
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::PersistMutation>(command)) {
      write_close_mode = 2;
      rec::internal::set_journal_hooks_for_testing({interrupt_write_close, {}, {}});
    }
  };
  create();
  ASSERT_TRUE(last->exception);
  ASSERT_TRUE(last->effects);
  EXPECT_EQ(last->effects->front().status, app::AuthoritativeChangeStatus::Applied);
  ASSERT_TRUE(last->journal_effects);
  EXPECT_FALSE(last->journal_effects->front().evidence.ticket_id.empty());
  try {
    std::rethrow_exception(last->exception);
  } catch (const rec::JournalFatal& fatal) {
    ASSERT_TRUE(fatal.cause);
    try {
      std::rethrow_exception(fatal.cause);
    } catch (const std::logic_error& error) {
      EXPECT_STREQ(error.what(), "original Record closure defect");
    }
  }
  EXPECT_FALSE(history().closed);
  before = {};
  restart();
  attempt();
  expect_write_complete();
}
TEST_F(RecordWriteRecovery, CatalogProjectionFailureLeavesResponsibilityForReconciliation) {
  storage::internal::repository_test_hooks.before_projection = [] {
    throw std::logic_error("projection defect");
  };
  save();
  ASSERT_TRUE(last->exception);
  ASSERT_TRUE(last->effects);
  EXPECT_EQ(last->effects->front().status, app::AuthoritativeChangeStatus::Applied);
  EXPECT_FALSE(history().closed);
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
}
TEST_F(RecordWriteRecovery, DurableEnvelopeWithoutTicketIsAutomaticallyRegisteredAtStartup) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  create();
  const auto info = write_information();
  const auto identity = only_ticket();
  storage::internal::repository_test_hooks = {};
  // Construct the real pre-association boundary: self-contained envelope remains
  // durable, while no Journal Open has yet been published.
  fs::remove(journal_root() / (identity + ".ticket"));
  restart();
  attempt();
  expect_write_complete();
  EXPECT_EQ(write_information().id, info.id);
}
TEST_F(RecordWriteRecovery, CompleteEnvelopeStagingIsPromotedWithoutLosingCreationIdentity) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  create();
  const auto info = write_information();
  const auto canonical = system->payload_root() / (info.artifact.to_string() + ".payload");
  const auto stage = canonical.parent_path() / ("." + canonical.filename().string() + ".tmp-" +
                                                core::Id::generate().to_string());
  fs::rename(canonical, stage);
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
  EXPECT_FALSE(fs::exists(stage));
  EXPECT_EQ(write_information().id, info.id);
}
TEST_F(RecordWriteRecovery, AmbiguousEnvelopeStagingIsRetainedAndCannotAuthorizePublication) {
  const auto root = system->payload_root();
  fs::create_directories(root);
  const auto stage = root / ("." + core::Id::generate().to_string() + ".payload.tmp-" +
                             core::Id::generate().to_string());
  write(stage, "FOLIO-RECORD-WRITE-1\npartial");
  system->require_discovery();
  restart();
  attempt();
  EXPECT_TRUE(system->restricted());
  EXPECT_EQ(read(stage), "FOLIO-RECORD-WRITE-1\npartial");
  EXPECT_TRUE(journal_value(system->journal().enumerate()).empty());
}
TEST_F(RecordWriteRecovery, ProcessExitBeforeSavePublicationRetainsAndContinuesReplacement) {
  const auto child = fork();
  ASSERT_NE(child, -1);
  if (child == 0) {
    storage::internal::repository_test_hooks.write =
        [](const fs::path&, std::string_view, bool) -> storage::StorageResult<std::monostate> {
      _exit(74);
    };
    save();
    _exit(99);
  }
  int status = 0;
  ASSERT_EQ(waitpid(child, &status, 0), child);
  ASSERT_TRUE(WIFEXITED(status));
  ASSERT_EQ(WEXITSTATUS(status), 74);
  restart();
  attempt();
  expect_write_complete();
  EXPECT_NE(read(source()).find("replacement body"), std::string::npos);
}
TEST_F(RecordWriteRecovery, ProcessExitAfterCreatePublicationDoesNotAllocateAnotherIdentity) {
  const auto child = fork();
  ASSERT_NE(child, -1);
  if (child == 0) {
    storage::internal::repository_test_hooks.write =
        [](const fs::path& path, std::string_view bytes,
           bool create) -> storage::StorageResult<std::monostate> {
      auto published = create ? folio::persistence::create_file_atomic(path, bytes)
                              : folio::persistence::replace_file_atomic(path, bytes);
      if (!std::holds_alternative<std::monostate>(published)) _exit(98);
      _exit(75);
    };
    create();
    _exit(99);
  }
  int status = 0;
  ASSERT_EQ(waitpid(child, &status, 0), child);
  ASSERT_TRUE(WIFEXITED(status));
  ASSERT_EQ(WEXITSTATUS(status), 75);
  const auto identity = write_information().id;
  restart();
  attempt();
  expect_write_complete();
  EXPECT_EQ(write_information().id, identity);
}
TEST_F(RecordWriteRecovery, CreateAndSaveRemainIndependentWhenOnlyOneCanContinue) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  save();
  create();
  auto observed = journal_value(system->journal().enumerate());
  ASSERT_EQ(observed.size(), 2u);
  std::string save_identity, create_identity;
  for (const auto& item : observed) {
    auto h = journal_value(journal_value(system->journal().access(item.identity)).history());
    if (h.events.front().dispatch_key == write_codec::save_key)
      save_identity = item.identity;
    else
      create_identity = item.identity;
  }
  storage::internal::repository_test_hooks = {};
  auto changed = document;
  changed.content = "conflicting external Save";
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->update_document(changed)));
  restart();
  for (int i = 0; i < 4; ++i)
    attempt();
  EXPECT_TRUE(system->restricted());
  EXPECT_FALSE(
      journal_value(journal_value(system->journal().access(save_identity)).history()).closed);
  EXPECT_EQ(std::get<rec::JournalError>(system->journal().access(create_identity)).code,
            rec::JournalErrorCode::NotFound);
  EXPECT_GE(system->diagnostics().reclaimed, 1u);
  EXPECT_NE(read(source()).find("conflicting external Save"), std::string::npos);
}
TEST_F(RecordWriteRecovery, AutomaticBootstrapContinuesCreateBeforeOrdinaryCatalogInitialization) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  create();
  const auto info = write_information();
  storage::internal::repository_test_hooks = {};
  journal_value(system->finalize());
  system.reset();
  rt::BackendContext backend;
  backend.startup_paths = paths;
  ASSERT_EQ(rt::Bootstrap(backend), rt::BackendActionOutcome::Success);
  EXPECT_TRUE(backend.initialized);
  EXPECT_FALSE(backend.recovery_system->restricted());
  EXPECT_TRUE(backend.catalog.read_view().contains_entry(info.id));
  EXPECT_EQ(rt::Finish(backend), rt::BackendActionOutcome::Success);
  system = journal_value(rec::RecoverySystem::initialize(paths));
  EXPECT_TRUE(history().closed);
}
} // namespace
#endif
namespace {
TEST_F(RecordWriteRecovery, ChangedOwnershipBlocksSaveEvenWhenBaseBytesStillMatch) {
  const auto declaration =
      "[Child](folio://document/?id=" + document.common.id.to_string() + "&rel=owned)";
  auto owner = core::Document{"owner", declaration, time}.snapshot();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_document(owner)));
  document.common.root_owned = false;
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->update_document(document)));
  ASSERT_TRUE(
      std::holds_alternative<std::vector<storage::ExcludedObject>>(coordinator->refresh_all()));
  storage::internal::repository_test_hooks.write = reject_record_write;
  save();
  EXPECT_EQ(write_information().owner, owner.common.id);
  storage::internal::repository_test_hooks = {};
  owner.content = "ownership released externally";
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->update_document(owner)));
  auto replacement = core::Document{"new owner", declaration, time}.snapshot();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_document(replacement)));
  const auto unchanged = read(source());
  restart();
  attempt();
  EXPECT_TRUE(system->restricted());
  EXPECT_FALSE(history().closed);
  EXPECT_EQ(read(source()), unchanged);
}
TEST_F(RecordWriteRecovery, ChangedCreationDirectoryCannotBeRecreatedFromIntent) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  submit(
      rt::CreateDocumentRequest{{"child", "created in target", {}}, time, modified, directory.id});
  const auto info = write_information();
  storage::internal::repository_test_hooks = {};
  fs::remove_all(paths.normal_root / "documents" / directory.id.to_string());
  restart();
  attempt();
  EXPECT_TRUE(system->restricted());
  EXPECT_FALSE(history().closed);
  EXPECT_FALSE(fs::exists(paths.normal_root / info.path));
}
TEST_F(RecordWriteRecovery, MoveSaveAndCreateDiscoveryKeepsUnresolvedResponsibilitiesIndependent) {
  auto another = core::Document{"another", "independent Move body", time}.snapshot();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_document(
      another, coordinator->document_creation_callback(), coordinator->creation_check())));
  auto described = repository->describe_move(
      core::RecordType::Document, another.common.id, directory.id, modified,
      std::visit([](const auto& item) { return item.relative_path; },
                 *catalog.read_view().find_record(another.common.id)));
  ASSERT_TRUE(std::holds_alternative<codec::Information>(described));
  const auto move_id = establish(std::get<codec::Information>(described));
  storage::internal::repository_test_hooks.write = reject_record_write;
  save();
  create();
  storage::internal::repository_test_hooks = {};
  auto changed = document;
  changed.content = "blocked independent Save";
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->update_document(changed)));
  restart();
  for (int i = 0; i < 6; ++i)
    attempt();
  EXPECT_TRUE(system->restricted());
  EXPECT_EQ(std::get<rec::JournalError>(system->journal().access(move_id)).code,
            rec::JournalErrorCode::NotFound);
  EXPECT_GE(system->diagnostics().reclaimed, 2u);
  unsigned open_saves = 0, closed_creates = 0;
  for (const auto& item : journal_value(system->journal().enumerate())) {
    const auto h = journal_value(journal_value(system->journal().access(item.identity)).history());
    if (h.events.front().dispatch_key == write_codec::save_key && !h.closed) ++open_saves;
    if (h.events.front().dispatch_key == write_codec::create_key && h.closed) ++closed_creates;
  }
  EXPECT_EQ(open_saves, 1u);
  EXPECT_EQ(closed_creates, 0u);
}
} // namespace
#ifndef _WIN32
namespace {
std::atomic<bool> block_runtime_record_write{false};
storage::StorageResult<std::monostate> runtime_record_write(const fs::path& path,
                                                            std::string_view bytes, bool create) {
  if (block_runtime_record_write) return reject_record_write(path, bytes, create);
  auto written = create ? folio::persistence::create_file_atomic(path, bytes)
                        : folio::persistence::replace_file_atomic(path, bytes);
  if (auto* error = std::get_if<folio::persistence::FileError>(&written)) return *error;
  return std::monostate{};
}
TEST_F(RecordWriteRecovery, RuntimeCreateFailureIsAutomaticallyContinuedAndRestoresService) {
  using namespace std::chrono_literals;
  journal_value(system->finalize());
  system.reset();
  rt::BackendContext backend;
  backend.startup_paths = paths;
  ASSERT_EQ(rt::Bootstrap(backend), rt::BackendActionOutcome::Success);
  block_runtime_record_write = true;
  storage::internal::repository_test_hooks.write = runtime_record_write;
  std::jthread lifecycle([&] { (void)rt::Serve(backend); });
  struct Cleanup {
    std::function<void()> action;
    ~Cleanup() { action(); }
  } cleanup{[&] {
    block_runtime_record_write = false;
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
  auto created =
      frontend.create(app::MutationId::generate(),
                      app::DocumentEditableFields{"runtime Create", "protected runtime body", {}},
                      time, modified, {});
  auto* response = std::get_if<app::MutationResponse<core::DocumentMetadata>>(&created);
  ASSERT_TRUE(response);
  auto* failed = std::get_if<app::MutationFailure>(&response->result);
  ASSERT_TRUE(failed);
  EXPECT_EQ(failed->status, app::AuthoritativeChangeStatus::NotApplied);
  const auto id = failed->evidence.entry_id;
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(frontend.load_document(id)));
  block_runtime_record_write = false;
  const auto deadline = std::chrono::steady_clock::now() + 6s;
  bool ready = false;
  while (std::chrono::steady_clock::now() < deadline) {
    auto loaded = frontend.load_document(id);
    if (auto* value = std::get_if<app::Annotated<core::Document::Snapshot>>(&loaded)) {
      ready = value->value.common.id == id && value->value.content == "protected runtime body";
      if (ready) break;
    }
    std::this_thread::sleep_for(30ms);
  }
  EXPECT_TRUE(ready);
}
TEST_F(RecordWriteRecovery,
       RuntimeSaveFailureIsAutomaticallyContinuedWithOriginalEditorAuthorization) {
  using namespace std::chrono_literals;
  journal_value(system->finalize());
  system.reset();
  rt::BackendContext backend;
  backend.startup_paths = paths;
  ASSERT_EQ(rt::Bootstrap(backend), rt::BackendActionOutcome::Success);
  app::Revision revision{};
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(
      backend.repository->load_document(document.common.id, {}, &revision)));
  block_runtime_record_write = true;
  storage::internal::repository_test_hooks.write = runtime_record_write;
  std::jthread lifecycle([&] { (void)rt::Serve(backend); });
  struct Cleanup {
    std::function<void()> action;
    ~Cleanup() { action(); }
  } cleanup{[&] {
    block_runtime_record_write = false;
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
  ASSERT_TRUE(std::holds_alternative<std::monostate>(frontend.acquire_edit(document.common.id)));
  auto created = frontend.update(
      app::MutationId::generate(), document.common.id,
      app::DocumentEditableFields{"runtime Save", "protected runtime replacement", {}}, modified,
      revision);
  auto* response = std::get_if<app::MutationResponse<core::DocumentMetadata>>(&created);
  ASSERT_TRUE(response);
  auto* failed = std::get_if<app::MutationFailure>(&response->result);
  ASSERT_TRUE(failed);
  EXPECT_EQ(failed->status, app::AuthoritativeChangeStatus::NotApplied);
  const auto id = failed->evidence.entry_id;
  EXPECT_EQ(id, document.common.id);
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(frontend.load_document(id)));
  block_runtime_record_write = false;
  const auto deadline = std::chrono::steady_clock::now() + 6s;
  bool ready = false;
  while (std::chrono::steady_clock::now() < deadline) {
    auto loaded = frontend.load_document(id);
    if (auto* value = std::get_if<app::Annotated<core::Document::Snapshot>>(&loaded)) {
      ready =
          value->value.common.id == id && value->value.content == "protected runtime replacement";
      if (ready) break;
    }
    std::this_thread::sleep_for(30ms);
  }
  EXPECT_TRUE(ready);
}
} // namespace
#endif
#ifndef _WIN32
namespace {
thread_local int protection_sync_count = 0, protection_failure_at = 0;
bool protection_sync_failure(int fd) {
  if (++protection_sync_count == protection_failure_at) {
    errno = EIO;
    return false;
  }
  return fsync(fd) == 0;
}
TEST_F(RecordWriteRecovery, JournalEstablishmentFailureAfterDurablePayloadDoesNotStrandSave) {
  const auto original = read(source());
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::PersistMutation>(command)) {
      protection_sync_count = 0;
      protection_failure_at = 5;
      folio::persistence::internal::set_atomic_sync_for_testing(protection_sync_failure);
    }
  };
  save();
  ASSERT_TRUE(ordinary);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_EQ(read(source()), original);
  EXPECT_TRUE(system->restricted());
  before = {};
  restart();
  attempt();
  expect_write_complete();
}
TEST_F(RecordWriteRecovery,
       UnconfirmedEnvelopePublicationPreservesCreationBeforeJournalAssociation) {
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::PersistMutation>(command)) {
      protection_sync_count = 0;
      protection_failure_at = 3;
      folio::persistence::internal::set_atomic_sync_for_testing(protection_sync_failure);
    }
  };
  create();
  ASSERT_TRUE(ordinary);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_TRUE(journal_value(system->journal().enumerate()).empty());
  EXPECT_TRUE(system->restricted());
  before = {};
  restart();
  attempt();
  expect_write_complete();
  EXPECT_FALSE(write_information().base);
}
} // namespace
#endif
namespace {
TEST_F(RecordWriteRecovery, TrustedPersistenceRefusesMissingProcessProtectionSlots) {
  app::Revision revision{};
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(
      repository->load_document(document.common.id, {}, &revision)));
  rt::EditLocks edit_locks;
  auto contract = contracts(edit_locks);
  rt::AuthoritativeEffect effect{
      0,
      app::AuthoritativeChangeStatus::NotApplied,
      {document.common.id,
       {},
       {},
       {{app::MutationStep::WriteEntry, app::StepObservation::NotAttempted}}}};
  auto attempted = rt::HandlerTestAccess::execute(*contract)(
      rt::PersistMutation{rt::UpdateDocumentRequest{
          document.common.id, {"title", "unchecked", {}}, modified, revision, false}},
      rt::ExecutionContext{{}, app::MutationId::generate(), {}}, &effect);
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(attempted));
  EXPECT_EQ(std::get<app::ApplicationError>(attempted).reason,
            app::ErrorReason::InvalidReservation);
  EXPECT_TRUE(journal_value(system->journal().enumerate()).empty());
  EXPECT_NE(read(source()).find("protected body"), std::string::npos);
}
} // namespace
#ifndef _WIN32
namespace {
TEST_F(RecordWriteRecovery,
       RepeatedProcessTerminationDuringSaveRecoveryRetainsOriginalResponsibility) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  save();
  const auto identity = only_ticket();
  storage::internal::repository_test_hooks = {};
  for (int i = 0; i < 3; ++i) {
    const auto child = fork();
    ASSERT_NE(child, -1);
    if (child == 0) {
      storage::internal::repository_test_hooks.write =
          [](const fs::path&, std::string_view, bool) -> storage::StorageResult<std::monostate> {
        _exit(76);
      };
      attempt();
      _exit(99);
    }
    int status = 0;
    ASSERT_EQ(waitpid(child, &status, 0), child);
    ASSERT_TRUE(WIFEXITED(status));
    ASSERT_EQ(WEXITSTATUS(status), 76);
    restart();
    EXPECT_EQ(only_ticket(), identity);
    EXPECT_FALSE(history().closed);
  }
  attempt();
  expect_write_complete();
}
} // namespace
#endif
namespace {
TEST_F(RecordWriteRecovery, LogCreationContinuationPreservesDateAndIdentity) {
  const auto log =
      core::Log{"Log", "intended Log body", time,
                core::DateContext{std::chrono::year_month_day{
                                      std::chrono::floor<std::chrono::days>(time.timestamp)},
                                  "UTC",
                                  {}},
                core::Privacy::Normal}
          .snapshot();
  storage::internal::repository_test_hooks.write = reject_record_write;
  submit(rt::CreateLogRequest{
      {log.common.title, log.content, log.log_date, log.common.tags}, time, modified});
  const auto info = write_information();
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
  auto loaded = repository->load_log(info.id);
  ASSERT_TRUE(std::holds_alternative<core::Log::Snapshot>(loaded));
  EXPECT_EQ(std::get<core::Log::Snapshot>(loaded).content, log.content);
  EXPECT_EQ(std::get<core::Log::Snapshot>(loaded).log_date.date, log.log_date.date);
}
TEST_F(RecordWriteRecovery, LogSaveContinuationUsesOriginalRevisionAndIntendedContent) {
  const auto log =
      core::Log{"Log", "original Log", time,
                core::DateContext{std::chrono::year_month_day{
                                      std::chrono::floor<std::chrono::days>(time.timestamp)},
                                  "UTC",
                                  {}},
                core::Privacy::Normal}
          .snapshot();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_log(
      log, coordinator->log_creation_callback(), coordinator->creation_check())));
  app::Revision revision{};
  ASSERT_TRUE(std::holds_alternative<core::Log::Snapshot>(
      repository->load_log(log.common.id, {}, &revision)));
  storage::internal::repository_test_hooks.write = reject_record_write;
  submit(rt::UpdateLogRequest{log.common.id,
                              {"changed Log", "intended Log replacement", log.log_date, {}},
                              modified,
                              revision,
                              false});
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
  auto loaded = repository->load_log(log.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Log::Snapshot>(loaded));
  EXPECT_EQ(std::get<core::Log::Snapshot>(loaded).content, "intended Log replacement");
}
TEST_F(RecordWriteRecovery, TodoCreationContinuationPreservesCheckboxesAndPlacement) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  submit(rt::CreateTodoRequest{{"Todo",
                                "intended notes",
                                core::TodoStatus::Pending,
                                core::TodoPriority::High,
                                {},
                                {{"checkbox", true}},
                                {}},
                               time,
                               modified,
                               {}});
  const auto info = write_information();
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
  auto loaded = repository->load_todo(info.id);
  ASSERT_TRUE(std::holds_alternative<core::Todo::Snapshot>(loaded));
  const auto& todo = std::get<core::Todo::Snapshot>(loaded);
  EXPECT_EQ(todo.notes, "intended notes");
  ASSERT_EQ(todo.checkboxes.size(), 1u);
  EXPECT_TRUE(todo.checkboxes.front().completed);
  EXPECT_EQ(todo.priority, core::TodoPriority::High);
}
TEST_F(RecordWriteRecovery, TodoSaveContinuationPreservesFullEditableInformation) {
  auto todo = core::Todo{"Todo", "original notes", time}.snapshot();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_todo(
      todo, coordinator->todo_creation_callback(), coordinator->creation_check())));
  app::Revision revision{};
  ASSERT_TRUE(std::holds_alternative<core::Todo::Snapshot>(
      repository->load_todo(todo.common.id, {}, &revision)));
  storage::internal::repository_test_hooks.write = reject_record_write;
  submit(rt::UpdateTodoRequest{todo.common.id,
                               {"changed Todo",
                                "intended new notes",
                                core::TodoStatus::Completed,
                                core::TodoPriority::Medium,
                                {},
                                {{"retained checkbox", true}},
                                {}},
                               modified,
                               revision,
                               false});
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
  auto loaded = repository->load_todo(todo.common.id);
  ASSERT_TRUE(std::holds_alternative<core::Todo::Snapshot>(loaded));
  const auto& saved = std::get<core::Todo::Snapshot>(loaded);
  EXPECT_EQ(saved.status, core::TodoStatus::Completed);
  EXPECT_EQ(saved.notes, "intended new notes");
  ASSERT_EQ(saved.checkboxes.size(), 1u);
  EXPECT_EQ(saved.checkboxes.front().content, "retained checkbox");
}
} // namespace
namespace {
TEST_F(RecordWriteRecovery, ClosedTicketReclamationCannotResurrectSaveEnvelope) {
  save();
  EXPECT_TRUE(history().closed);
  EXPECT_TRUE(fs::is_empty(system->payload_root()));
  EXPECT_EQ(journal_value(system->journal().maintain()), 1u);
  restart();
  attempt();
  EXPECT_TRUE(journal_value(system->journal().enumerate()).empty());
  EXPECT_FALSE(system->restricted());
}
TEST_F(RecordWriteRecovery, RecoveryRetiresPayloadBeforeClosedTicketCanBeReclaimed) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  create();
  const auto identity = write_information().id;
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
  EXPECT_TRUE(fs::is_empty(system->payload_root()));
  EXPECT_EQ(journal_value(system->journal().maintain()), 1u);
  restart();
  attempt();
  EXPECT_TRUE(journal_value(system->journal().enumerate()).empty());
  EXPECT_TRUE(catalog.read_view().contains_entry(identity));
}
} // namespace
namespace {
TEST_F(RecordWriteRecovery, CorruptSavePayloadDoesNotPreventIndependentMoveProgress) {
  auto another =
      core::Document{"independent", "Move survives unrelated corruption", time}.snapshot();
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_document(
      another, coordinator->document_creation_callback(), coordinator->creation_check())));
  const auto locator = std::visit([](const auto& item) { return item.relative_path; },
                                  *catalog.read_view().find_record(another.common.id));
  auto described = repository->describe_move(core::RecordType::Document, another.common.id,
                                             directory.id, modified, locator);
  ASSERT_TRUE(std::holds_alternative<codec::Information>(described));
  const auto move_identity = establish(std::get<codec::Information>(described));
  storage::internal::repository_test_hooks.write = reject_record_write;
  save();
  std::string save_identity;
  for (const auto& item : journal_value(system->journal().enumerate())) {
    const auto h = journal_value(journal_value(system->journal().access(item.identity)).history());
    if (h.events.front().dispatch_key == write_codec::save_key) {
      auto info =
          std::get<write_codec::Information>(write_codec::decode(h.events.front().information));
      write(system->payload_root() / (info.artifact.to_string() + ".payload"), "corrupt");
      save_identity = item.identity;
    }
  }
  storage::internal::repository_test_hooks = {};
  restart();
  for (int i = 0; i < 4; ++i)
    attempt();
  EXPECT_TRUE(
      journal_value(journal_value(system->journal().access(move_identity)).history()).closed);
  EXPECT_FALSE(
      journal_value(journal_value(system->journal().access(save_identity)).history()).closed);
  EXPECT_TRUE(system->restricted());
}
TEST_F(RecordWriteRecovery, AmbiguousArtifactDoesNotHideIndependentCompleteCreationEnvelope) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  create();
  const auto info = write_information();
  const auto ticket_identity = only_ticket();
  fs::remove(journal_root() / (ticket_identity + ".ticket"));
  const auto unknown =
      system->payload_root() /
      ("." + core::Id::generate().to_string() + ".payload.tmp-" + core::Id::generate().to_string());
  write(unknown, "ambiguous incomplete envelope");
  storage::internal::repository_test_hooks = {};
  restart();
  for (int i = 0; i < 3; ++i)
    attempt();
  EXPECT_TRUE(catalog.read_view().contains_entry(info.id));
  EXPECT_TRUE(history().closed);
  EXPECT_TRUE(system->restricted());
  EXPECT_EQ(read(unknown), "ambiguous incomplete envelope");
}
} // namespace
#ifndef _WIN32
namespace {
TEST_F(RecordWriteRecovery, UncertainAssociationDoesNotOpenAnotherTicketThroughEnvelopeAlias) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  create();
  const auto info = write_information();
  const auto ticket_id = only_ticket();
  fs::remove(journal_root() / (ticket_id + ".ticket"));
  const auto canonical = system->payload_root() / (info.artifact.to_string() + ".payload");
  const auto alias = canonical.parent_path() / ("." + canonical.filename().string() + ".tmp-" +
                                                core::Id::generate().to_string());
  fs::create_hard_link(canonical, alias);
  storage::internal::repository_test_hooks = {};
  restart();
  protection_sync_count = 0;
  protection_failure_at = 1;
  auto prior = folio::persistence::internal::set_atomic_sync_for_testing(protection_sync_failure);
  {
    auto uncertain = system->discover_ticket();
  }
  folio::persistence::internal::set_atomic_sync_for_testing(prior);
  restart();
  attempt();
  expect_write_complete();
  EXPECT_EQ(journal_value(system->journal().enumerate()).size(), 1u);
  EXPECT_EQ(write_information().id, info.id);
}
} // namespace
#endif

// Directory Create uses the shared exact-byte envelope without inheriting Record
// timestamps, declarations, or the Record normative activation predicate.
TEST_F(RecordWriteRecovery, DirectoryCreateProtectsExactMetadataThenCloses) {
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Document, "new logical folder"});
  ASSERT_TRUE(ordinary);
  ASSERT_FALSE(last->exception);
  ASSERT_EQ(ordinary->effects.size(), 1u);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::Applied);
  ASSERT_EQ(ordinary->journal_effects.size(), 1u);
  const auto info = write_information();
  EXPECT_TRUE(info.directory);
  EXPECT_FALSE(info.base);
  EXPECT_EQ(history().events.front().dispatch_key, write_codec::directory_create_key);
  EXPECT_TRUE(history().closed);
  EXPECT_TRUE(fs::is_empty(system->payload_root()));
  auto loaded = repository->load_directory(core::DirectoryKind::Document, info.id);
  ASSERT_TRUE(std::holds_alternative<core::Directory::Snapshot>(loaded));
  EXPECT_EQ(std::get<core::Directory::Snapshot>(loaded).name, "new logical folder");
}
TEST_F(RecordWriteRecovery, DirectoryInterruptedMetadataDoesNotPublishBareUuidFolder) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Todo, "intended"});
  const auto info = write_information();
  EXPECT_TRUE(info.directory);
  EXPECT_FALSE(history().closed);
  EXPECT_FALSE(fs::exists((paths.normal_root / info.path).parent_path()));
  EXPECT_TRUE(
      fs::is_directory(paths.normal_root / (".directory-create-" + info.artifact.to_string())));
  ASSERT_TRUE(ordinary);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::NotApplied);
  restart();
  EXPECT_EQ(coordinator->status(), storage::CatalogStatus::Unloaded);
  attempt();
  EXPECT_FALSE(history().closed);
  storage::internal::repository_test_hooks = {};
  attempt();
  expect_write_complete();
  auto loaded = repository->load_directory(core::DirectoryKind::Todo, info.id);
  ASSERT_TRUE(std::holds_alternative<core::Directory::Snapshot>(loaded));
  EXPECT_EQ(std::get<core::Directory::Snapshot>(loaded).id, info.id);
  EXPECT_EQ(std::get<core::Directory::Snapshot>(loaded).name, "intended");
}
TEST_F(RecordWriteRecovery, DirectoryCreateRefusesUnexplainedCanonicalFolder) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Document, "intended"});
  const auto info = write_information();
  storage::internal::repository_test_hooks = {};
  const auto folder = (paths.normal_root / info.path).parent_path();
  fs::create_directory(folder);
  restart();
  attempt();
  EXPECT_FALSE(history().closed);
  EXPECT_TRUE(system->restricted());
  EXPECT_TRUE(fs::is_empty(folder));
  EXPECT_FALSE(fs::exists(folder / ".folio-dir.toml"));
}
TEST_F(RecordWriteRecovery, DirectoryCreateRetainsForeignStageObjects) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Document, "intended"});
  const auto info = write_information();
  storage::internal::repository_test_hooks = {};
  const auto foreign =
      paths.normal_root / (".directory-create-" + info.artifact.to_string()) / "foreign";
  write(foreign, "do not adopt or delete");
  attempt();
  EXPECT_FALSE(history().closed);
  EXPECT_TRUE(system->restricted());
  EXPECT_EQ(read(foreign), "do not adopt or delete");
}
TEST_F(RecordWriteRecovery, DirectoryCompleteMetadataWithUnconfirmedStageIsRetried) {
  storage::internal::repository_test_hooks.write = publish_without_confirmation;
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Document, "intended"});
  const auto info = write_information();
  ASSERT_TRUE(ordinary);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_FALSE(fs::exists(paths.normal_root / info.path));
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
}
TEST_F(RecordWriteRecovery, DirectoryCreateRefusesUnavailableRecoveryProtection) {
  journal_value(system->finalize());
  system.reset();
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Document, "unprotected"});
  ASSERT_TRUE(ordinary);
  ASSERT_EQ(ordinary->effects.size(), 1u);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_EQ(std::distance(fs::directory_iterator(paths.normal_root / "documents"),
                          fs::directory_iterator{}),
            2);
}
#ifndef _WIN32
TEST_F(RecordWriteRecovery, DirectoryCreationEnvelopeSurvivesJournalAssociationFailure) {
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::CreateDirectoryRequest>(command)) {
      protection_sync_count = 0;
      protection_failure_at = 3;
      folio::persistence::internal::set_atomic_sync_for_testing(protection_sync_failure);
    }
  };
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Document, "protected"});
  ASSERT_TRUE(ordinary);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::NotApplied);
  before = {};
  restart();
  attempt();
  expect_write_complete();
  EXPECT_TRUE(write_information().directory);
}
TEST_F(RecordWriteRecovery, DirectoryProcessExitBetweenFolderEstablishmentAndMetadata) {
  const auto child = fork();
  ASSERT_NE(child, -1);
  if (child == 0) {
    storage::internal::repository_test_hooks.write =
        [](const fs::path&, std::string_view, bool) -> storage::StorageResult<std::monostate> {
      _exit(76);
    };
    submit(rt::CreateDirectoryRequest{core::DirectoryKind::Todo, "survives process exit"});
    _exit(99);
  }
  int status = 0;
  ASSERT_EQ(waitpid(child, &status, 0), child);
  ASSERT_TRUE(WIFEXITED(status));
  ASSERT_EQ(WEXITSTATUS(status), 76);
  restart();
  attempt();
  expect_write_complete();
  const auto info = write_information();
  EXPECT_TRUE(info.directory);
  auto loaded = repository->load_directory(core::DirectoryKind::Todo, info.id);
  ASSERT_TRUE(std::holds_alternative<core::Directory::Snapshot>(loaded));
  EXPECT_EQ(std::get<core::Directory::Snapshot>(loaded).name, "survives process exit");
}
#endif

TEST_F(RecordWriteRecovery, DirectoryRenameUsesAtomicReplacementWithoutNewCompletionDuty) {
  app::Revision base_revision{};
  ASSERT_TRUE(std::holds_alternative<core::Directory::Snapshot>(
      repository->load_directory(directory.kind, directory.id, &base_revision)));
  storage::internal::repository_test_hooks.write = publish_without_confirmation;
  submit(rt::RenameDirectoryRequest{directory.id, "renamed", base_revision});
  ASSERT_TRUE(ordinary);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::Unknown);
  EXPECT_TRUE(ordinary->journal_effects.empty());
  EXPECT_TRUE(journal_value(system->journal().enumerate()).empty());
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  ASSERT_TRUE(recovered);
  EXPECT_FALSE(system->restricted());
  auto loaded = repository->load_directory(directory.kind, directory.id);
  ASSERT_TRUE(std::holds_alternative<core::Directory::Snapshot>(loaded));
  EXPECT_EQ(std::get<core::Directory::Snapshot>(loaded).name, "renamed");
  EXPECT_EQ(std::get<core::Directory::Snapshot>(loaded).id, directory.id);
  EXPECT_TRUE(fs::is_directory(paths.normal_root / "documents" / directory.id.to_string()));
}
TEST_F(RecordWriteRecovery, DirectoryRenameStaleRevisionLeavesMetadataAndMembersUntouched) {
  auto member = document;
  member.common.id = core::Id::generate();
  member.directory_id = directory.id;
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_document(
      member, coordinator->document_creation_callback(), coordinator->creation_check())));
  const auto folder = paths.normal_root / "documents" / directory.id.to_string();
  const auto original = read(folder / ".folio-dir.toml");
  submit(rt::RenameDirectoryRequest{directory.id, "stale rename", app::Revision{}});
  ASSERT_TRUE(ordinary);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_EQ(read(folder / ".folio-dir.toml"), original);
  EXPECT_TRUE(std::holds_alternative<core::Document::Snapshot>(
      repository->load_document(member.common.id)));
  EXPECT_TRUE(journal_value(system->journal().enumerate()).empty());
}
#ifndef _WIN32
TEST_F(RecordWriteRecovery, DirectoryPublicationUncertaintyKeepsTicketUntilReconfirmation) {
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::CreateDirectoryRequest>(command)) {
      storage::internal::repository_test_hooks.directory_checkpoint = [](std::string_view point) {
        if (point == "before-publication") {
          protection_sync_count = 0;
          protection_failure_at = 1;
          folio::persistence::internal::set_lifecycle_sync_for_testing(protection_sync_failure);
        }
      };
    }
  };
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Document, "uncertain"});
  ASSERT_TRUE(ordinary);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::Unknown);
  const auto info = write_information();
  EXPECT_TRUE(fs::exists(paths.normal_root / info.path));
  EXPECT_FALSE(history().closed);
  before = {};
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
}
TEST_F(RecordWriteRecovery, DirectoryClosureFailureRetainsAppliedEffectAndExplicitResponsibility) {
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::CreateDirectoryRequest>(command)) {
      write_close_mode = 1;
      rec::internal::set_journal_hooks_for_testing({interrupt_write_close, {}, {}});
    }
  };
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Todo, "closed explicitly"});
  ASSERT_TRUE(ordinary);
  EXPECT_EQ(ordinary->effects.front().status, app::AuthoritativeChangeStatus::Applied);
  EXPECT_FALSE(history().closed);
  EXPECT_TRUE(fs::is_empty(system->payload_root()));
  before = {};
  restart();
  attempt();
  expect_write_complete();
}
TEST_F(RecordWriteRecovery, DirectoryFatalProjectionKeepsOriginalCauseAndDurableEvidence) {
  storage::internal::repository_test_hooks.before_projection = [] {
    throw rt::InvariantError("original Directory projection defect");
  };
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Document, "fatal projection"});
  ASSERT_TRUE(last->exception);
  ASSERT_TRUE(last->effects);
  EXPECT_EQ(last->effects->front().status, app::AuthoritativeChangeStatus::Applied);
  ASSERT_TRUE(last->journal_effects);
  EXPECT_FALSE(last->journal_effects->front().evidence.ticket_id.empty());
  try {
    std::rethrow_exception(last->exception);
  } catch (const std::exception& error) {
    EXPECT_STREQ(error.what(), "original Directory projection defect");
  }
  EXPECT_FALSE(history().closed);
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
}
TEST_F(RecordWriteRecovery, DirectoryRepeatedProcessInterruptionRetainsSameIdentity) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Document, "repeated"});
  const auto info = write_information();
  storage::internal::repository_test_hooks = {};
  for (int i = 0; i < 2; ++i) {
    const auto child = fork();
    ASSERT_NE(child, -1);
    if (child == 0) {
      storage::internal::repository_test_hooks.directory_checkpoint = [](std::string_view point) {
        if (point == "before-publication") _exit(77);
      };
      attempt();
      _exit(99);
    }
    int status = 0;
    ASSERT_EQ(waitpid(child, &status, 0), child);
    ASSERT_TRUE(WIFEXITED(status));
    ASSERT_EQ(WEXITSTATUS(status), 77);
    restart();
    EXPECT_EQ(write_information().id, info.id);
    EXPECT_FALSE(history().closed);
  }
  attempt();
  expect_write_complete();
}
#endif

TEST_F(RecordWriteRecovery, DirectoryConflictDoesNotReleaseOrBlockIndependentRecordWork) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Document, "blocked Directory"});
  const auto dir_info = write_information();
  const auto dir_identity = only_ticket();
  // Native fixture construction of independently authorized Record responsibilities.
  rt::JournalEffect save_evidence, create_evidence;
  {
    rt::EntryWriteResponsibility responsibility(save_evidence);
    auto changed = document;
    changed.content = "independent Save";
    auto saved = repository->update_document(
        changed, {}, {},
        [&](storage::NormalRepository::WriteInformation info, std::string_view bytes) {
          return responsibility.establish(std::move(info), bytes);
        });
    ASSERT_TRUE(std::holds_alternative<storage::RepositoryMutationError>(saved));
  }
  {
    rt::EntryWriteResponsibility responsibility(create_evidence);
    auto created = core::Document{"independent Create", "body", time}.snapshot();
    auto saved = repository->create_document(
        created, {}, {},
        [&](storage::NormalRepository::WriteInformation info, std::string_view bytes) {
          return responsibility.establish(std::move(info), bytes);
        });
    ASSERT_TRUE(std::holds_alternative<storage::RepositoryMutationError>(saved));
  }
  storage::internal::repository_test_hooks = {};
  const auto foreign =
      paths.normal_root / (".directory-create-" + dir_info.artifact.to_string()) / "foreign";
  write(foreign, "retain");
  restart();
  for (int i = 0; i < 6; ++i)
    attempt();
  auto closed = [&](const std::string& identity) {
    return journal_value(journal_value(system->journal().access(identity)).history()).closed;
  };
  EXPECT_FALSE(closed(dir_identity));
  EXPECT_EQ(
      std::get<rec::JournalError>(system->journal().access(save_evidence.evidence.ticket_id)).code,
      rec::JournalErrorCode::NotFound);
  EXPECT_EQ(
      std::get<rec::JournalError>(system->journal().access(create_evidence.evidence.ticket_id))
          .code,
      rec::JournalErrorCode::NotFound);
  EXPECT_GE(system->diagnostics().reclaimed, 2u);
  EXPECT_TRUE(system->restricted());
  EXPECT_EQ(read(foreign), "retain");
}
TEST_F(RecordWriteRecovery, DirectoryBootstrapRecoveryPrecedesCatalogAndRestoresService) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Document, "bootstrap Directory"});
  const auto info = write_information();
  storage::internal::repository_test_hooks = {};
  last.reset();
  ordinary.reset();
  journal_value(system->finalize());
  system.reset();
  rt::BackendContext backend;
  backend.startup_paths = paths;
  ASSERT_EQ(rt::Bootstrap(backend), rt::BackendActionOutcome::Success);
  EXPECT_TRUE(backend.initialized);
  EXPECT_FALSE(backend.recovery_system->restricted());
  EXPECT_TRUE(backend.catalog.read_view().contains_entry(info.id));
  EXPECT_EQ(rt::Finish(backend), rt::BackendActionOutcome::Success);
  system = journal_value(rec::RecoverySystem::initialize(paths));
  EXPECT_TRUE(history().closed);
}
TEST_F(RecordWriteRecovery, DirectoryConflictingMetadataIsNeverOverwrittenOrDischarged) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Todo, "original intent"});
  const auto info = write_information();
  storage::internal::repository_test_hooks = {};
  const auto metadata =
      paths.normal_root / (".directory-create-" + info.artifact.to_string()) / ".folio-dir.toml";
  write(metadata, "unrelated metadata");
  restart();
  attempt();
  EXPECT_FALSE(history().closed);
  EXPECT_TRUE(system->restricted());
  EXPECT_EQ(read(metadata), "unrelated metadata");
}
TEST_F(RecordWriteRecovery, DirectoryOwnedIncompleteMetadataStageCanBeDiscardedAndRetried) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Document, "owned stage"});
  const auto info = write_information();
  const auto stage = paths.normal_root / (".directory-create-" + info.artifact.to_string());
  write(stage / ("..folio-dir.toml.tmp-" + info.artifact.to_string()), "incomplete");
  storage::internal::repository_test_hooks = {};
  restart();
  attempt();
  expect_write_complete();
  EXPECT_FALSE(fs::exists(stage));
}

#ifndef _WIN32
TEST_F(RecordWriteRecovery, DirectoryRuntimeFailureIsAutomaticallyContinuedAndRestoresService) {
  using namespace std::chrono_literals;
  journal_value(system->finalize());
  system.reset();
  rt::BackendContext backend;
  backend.startup_paths = paths;
  ASSERT_EQ(rt::Bootstrap(backend), rt::BackendActionOutcome::Success);
  block_runtime_record_write = true;
  storage::internal::repository_test_hooks.write = runtime_record_write;
  std::jthread lifecycle([&] { (void)rt::Serve(backend); });
  struct Cleanup {
    std::function<void()> action;
    ~Cleanup() { action(); }
  } cleanup{[&] {
    block_runtime_record_write = false;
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
  auto created = frontend.create(app::MutationId::generate(), core::DirectoryKind::Document,
                                 "runtime Directory");
  auto* response = std::get_if<app::MutationResponse<core::DirectoryMetadata>>(&created);
  ASSERT_TRUE(response);
  auto* failed = std::get_if<app::MutationFailure>(&response->result);
  ASSERT_TRUE(failed);
  EXPECT_EQ(failed->status, app::AuthoritativeChangeStatus::NotApplied);
  const auto id = failed->evidence.entry_id;
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(
      frontend.load_directory(core::DirectoryKind::Document, id)));
  block_runtime_record_write = false;
  const auto deadline = std::chrono::steady_clock::now() + 6s;
  bool ready = false;
  while (std::chrono::steady_clock::now() < deadline) {
    auto loaded = frontend.load_directory(core::DirectoryKind::Document, id);
    if (auto* value = std::get_if<app::Annotated<core::Directory::Snapshot>>(&loaded)) {
      ready = value->value.id == id && value->value.name == "runtime Directory";
      if (ready) break;
    }
    std::this_thread::sleep_for(30ms);
  }
  EXPECT_TRUE(ready);
}
#endif

TEST_F(RecordWriteRecovery, DirectoryIdentityConflictWithRecordIsRetained) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Document, "protected identity"});
  const auto info = write_information();
  storage::internal::repository_test_hooks = {};
  auto conflict = document;
  conflict.common.id = info.id;
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->create_document(conflict)));
  restart();
  attempt();
  EXPECT_FALSE(history().closed);
  EXPECT_TRUE(system->restricted());
  EXPECT_TRUE(std::holds_alternative<core::Document::Snapshot>(repository->load_document(info.id)));
  EXPECT_FALSE(fs::exists(paths.normal_root / info.path));
}
#ifndef _WIN32
TEST_F(RecordWriteRecovery, DirectoryLaterNameChangeIsNotOverwrittenByOutstandingCreate) {
  before = [](const rt::Command& command) {
    if (std::holds_alternative<rt::CreateDirectoryRequest>(command)) {
      write_close_mode = 1;
      rec::internal::set_journal_hooks_for_testing({interrupt_write_close, {}, {}});
    }
  };
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Document, "completed creation"});
  const auto info = write_information();
  before = {};
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository->rename_directory(
      core::DirectoryKind::Document, info.id, "independently renamed")));
  restart();
  attempt();
  EXPECT_FALSE(history().closed);
  EXPECT_TRUE(system->restricted());
  auto loaded = repository->load_directory(core::DirectoryKind::Document, info.id);
  ASSERT_TRUE(std::holds_alternative<core::Directory::Snapshot>(loaded));
  EXPECT_EQ(std::get<core::Directory::Snapshot>(loaded).name, "independently renamed");
}
TEST_F(RecordWriteRecovery, DirectoryMalformedCanonicalFolderKeepsBootstrapRestricted) {
  storage::internal::repository_test_hooks.write = reject_record_write;
  submit(rt::CreateDirectoryRequest{core::DirectoryKind::Document, "unresolved"});
  const auto info = write_information();
  const auto folder = (paths.normal_root / info.path).parent_path();
  fs::create_directory(folder);
  storage::internal::repository_test_hooks = {};
  last.reset();
  ordinary.reset();
  journal_value(system->finalize());
  system.reset();
  rt::BackendContext backend;
  backend.startup_paths = paths;
  ASSERT_EQ(rt::Bootstrap(backend), rt::BackendActionOutcome::Success);
  EXPECT_FALSE(backend.initialized);
  EXPECT_TRUE(backend.recovery_system->restricted());
  EXPECT_NE(backend.coordinator->status(), storage::CatalogStatus::Ready);
  EXPECT_TRUE(fs::is_empty(folder));
  EXPECT_EQ(rt::Finish(backend), rt::BackendActionOutcome::Success);
  system = journal_value(rec::RecoverySystem::initialize(paths));
  EXPECT_FALSE(history().closed);
}
#endif
