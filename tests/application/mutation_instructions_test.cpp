#include <folio/persistence/persistence.hpp>
#include "recovery/system.hpp"
#include "codec/move_recovery.hpp"
#include "instruction_test_access.hpp"
#include "push_fixture.hpp"
#include "operations/write_instructions.hpp"
#include "operations/access_instructions.hpp"
#include "operations/record_processes.hpp"
#include "runtime/invariant_error.hpp"
#include "storage/normal_repository_test_hooks.hpp"
#include <folio/ipc/application_codec.hpp>
#include <gtest/gtest.h>
#include <fstream>
#include <future>
#include <iterator>
#include <map>
#include "execution/request_coordinator.hpp"
#include "ipc/ipc_server.hpp"
#include "frontend/connection/backend_connection_handle.hpp"
#include <folio/ipc/message_transport.hpp>

namespace {
namespace app = folio::application;
namespace ipc = app::internal;
namespace core = folio::core;
namespace content = folio::content;
namespace storage = core::storage;
namespace fs = std::filesystem;

class MutationInstructions : public testing::Test {
protected:
#ifdef __APPLE__
  fs::path base =
      fs::path("/private/tmp") / ("fmut-" + core::Id::generate().to_string().substr(0, 8));
#else
  fs::path base = fs::weakly_canonical(fs::temp_directory_path()) /
                  ("fmut-" + core::Id::generate().to_string().substr(0, 8));
#endif
  core::TimestampContext time{core::Timestamp{std::chrono::seconds{1800000000}}, "UTC", "creation"};
  core::TimestampContext modified{time.timestamp + std::chrono::hours{1}, "Asia/Shanghai", "edit"};
  storage::StoragePaths paths{base / "normal",
                              base / "vault",
                              {base / "config", base / "data", base / "state", base / "cache",
                               base / "logs", std::nullopt}};
  std::unique_ptr<folio::recovery::RecoverySystem> recovery_system;
  storage::MetadataCatalog catalog;
  storage::NormalRepository repository{paths.normal_root};
  storage::CatalogCoordinator coordinator{paths, catalog};
  ipc::TestAccessInstructions access{catalog, repository, coordinator};
  ipc::TestMutationInstructions mutations{catalog, repository, coordinator};
  ipc::Session first = std::make_shared<ipc::ConnectionSession>();
  ipc::Session second = std::make_shared<ipc::ConnectionSession>();

  std::vector<std::shared_ptr<void>> synthetic_claims;
  std::vector<ipc::AuthoritativeEffect> last_effects;
  std::vector<std::string> move_instructions;
  std::function<void(const ipc::Command&)> before_instruction;
  std::function<void(const ipc::Command&, core::Result<ipc::CommandValue, app::ApplicationError>&)>
      after_instruction;
  std::function<std::optional<app::ApplicationError>(const ipc::Command&)> reject_plan;
  std::map<std::string, app::Revision> observed_revisions;
  std::optional<app::Revision> base_revision(const core::Id& id) const {
    auto found = observed_revisions.find(id.to_string());
    return found == observed_revisions.end() ? std::nullopt : std::optional{found->second};
  }
  void SetUp() override {
    fs::create_directories(paths.normal_root);
#ifndef _WIN32
    auto acquired = folio::recovery::RecoverySystem::initialize(paths);
    ASSERT_TRUE(std::holds_alternative<std::unique_ptr<folio::recovery::RecoverySystem>>(acquired));
    recovery_system =
        std::get<std::unique_ptr<folio::recovery::RecoverySystem>>(std::move(acquired));
#endif
    ASSERT_TRUE(std::holds_alternative<storage::InitializationOutcome>(coordinator.initialize()));
  }
  void TearDown() override {
    synthetic_claims.clear();
    if (recovery_system) {
      EXPECT_TRUE(std::holds_alternative<std::monostate>(recovery_system->finalize()));
      recovery_system.reset();
    }
    storage::internal::repository_test_hooks = {};
    std::error_code ignored;
    fs::remove_all(base, ignored);
  }
  ipc::NormalMutationResponse call(ipc::MutationPayload operation, ipc::Session owner = {}) {
    const auto id = app::MutationId::generate();
    auto submission = ipc::command_submission(ipc::MutationRequest{id, std::move(operation)},
                                              owner ? owner : first);
    auto contracts = ipc::make_instruction_contracts(mutations.edit_locks, repository, coordinator);
    auto& mutable_contracts = const_cast<ipc::InstructionContracts&>(*contracts);
    const auto plan = ipc::HandlerTestAccess::plan(mutable_contracts);
    ipc::HandlerTestAccess::plan(mutable_contracts) =
        [&, plan](const ipc::Command& command, const ipc::ExecutionContext& context)
        -> core::Result<ipc::InstructionPlan, app::ApplicationError> {
      if (reject_plan)
        if (auto error = reject_plan(command)) return *error;
      return plan(command, context);
    };
    auto execute = ipc::HandlerTestAccess::execute(mutable_contracts);
    ipc::HandlerTestAccess::execute(mutable_contracts) =
        [&, execute](const ipc::Command& command, const ipc::ExecutionContext& context,
                     ipc::AuthoritativeEffect* effect) {
          if (std::holds_alternative<ipc::PublishRecordDestination>(command))
            move_instructions.push_back("publish");
          if (std::holds_alternative<ipc::RemoveMovedSource>(command))
            move_instructions.push_back("remove");
          if (std::holds_alternative<ipc::SynchronizeMovedRecord>(command))
            move_instructions.push_back("synchronize");
          if (before_instruction) before_instruction(command);
          auto result = execute(command, context, effect);
          if (after_instruction) after_instruction(command, result);
          return result;
        };
    last_effects.clear();
    move_instructions.clear();
    ipc::TestRequestCoordinator scheduler(1, 1, {}, {}, {}, std::move(contracts));
    std::optional<ipc::OperationResponse> completed;
    auto execution_context = submission.context;
    auto program = ipc::make_command(std::move(submission));
    EXPECT_LE(program.state().slot_count, 512u);
    EXPECT_EQ(program.state().slot_count, program.state().slot_types.size());
    EXPECT_LE(program.state().blocks.size(), 256u);
    auto ticket = scheduler.submit<ipc::OperationResponse>(
        {ipc::TestRequestCoordinator::Lane::Query, {}}, std::move(execution_context),
        std::move(program), [&](ipc::ProcessCompletion<ipc::OperationResponse> result) {
          if (auto* error = std::get_if<app::ApplicationError>(&result.business))
            completed = ipc::OperationResponse{std::move(*error)};
          else
            completed = std::get<ipc::OperationResponse>(std::move(result.business));
          return ipc::TestRequestCoordinator::Result{ipc::Message{ipc::MessageKind::Response, {}}};
        });
    EXPECT_TRUE(ticket);
    scheduler.drain();
    if (ticket && ticket->effects) last_effects = *ticket->effects;
    if (ticket && ticket->exception) std::rethrow_exception(ticket->exception);
    EXPECT_FALSE(ticket && ticket->exception);
    if (!completed) throw std::runtime_error("Missing Process completion");
    auto response = std::move(*completed);
    if (const auto* error = std::get_if<app::ApplicationError>(&response))
      ADD_FAILURE() << "Unexpected Process error: " << error->message
                    << " reason=" << static_cast<int>(error->reason);
    EXPECT_TRUE(std::holds_alternative<ipc::NormalMutationResponse>(response));
    auto result = std::get<ipc::NormalMutationResponse>(std::move(response));
    EXPECT_EQ(result.mutation_id, id);
    if (result.revision) {
      if (const auto* value = std::get_if<ipc::MutationValue>(&result.result))
        std::visit(
            [&](const auto& metadata) {
              observed_revisions.insert_or_assign(metadata.id.to_string(), *result.revision);
            },
            *value);
    }
    return result;
  }
  ipc::PublishRecordDestination protect(ipc::PublishRecordDestination move) {
    const auto record = catalog.read_view().find_record(move.id);
    const auto locator = std::visit([](const auto& value) { return value.relative_path; }, *record);
    auto described =
        repository.describe_move(move.type, move.id, move.destination, move.modified, locator);
    if (!std::holds_alternative<storage::NormalRepository::MoveInformation>(described))
      throw std::runtime_error("Cannot describe synthetic protected Move");
    auto information = std::get<storage::NormalRepository::MoveInformation>(std::move(described));
    information.owner = catalog.read_view().owner(move.id);
    auto encoded = folio::codec::move_recovery::encode(information);
    if (!std::holds_alternative<std::string>(encoded))
      throw std::runtime_error("Cannot encode Move");
    auto opened = recovery_system->journal().open(folio::codec::move_recovery::dispatch_key,
                                                  std::get<std::string>(encoded));
    if (!std::holds_alternative<folio::recovery::Ticket>(opened))
      throw std::runtime_error("Cannot protect Move");
    move.protection_ticket = std::get<folio::recovery::Ticket>(opened).identity();
    synthetic_claims.push_back(recovery_system->claim(*move.protection_ticket));
    return move;
  }
  template <class T> ipc::ProcessCompletion<T> synthetic(ipc::CommandProgram<T> program) {
    ipc::TestRequestCoordinator scheduler(
        1, 1, {}, {}, {},
        ipc::make_instruction_contracts(mutations.edit_locks, repository, coordinator));
    std::optional<ipc::ProcessCompletion<T>> completion;
    auto ticket = scheduler.submit<T>(
        {}, {first, app::MutationId::generate(), {}}, std::move(program), [&](auto result) {
          completion = std::move(result);
          return ipc::RequestCoordinator::Result{ipc::Message{ipc::MessageKind::Response, {}}};
        });
    scheduler.drain();
    if (ticket->exception) std::rethrow_exception(ticket->exception);
    if (!completion) throw std::logic_error("Missing synthetic completion");
    return std::move(*completion);
  }
  template <class Metadata>
  Metadata saved(ipc::MutationPayload operation, ipc::Session owner = {}) {
#ifdef _WIN32
    const auto move_id = std::visit(
        [](const auto& value) -> std::optional<core::Id> {
          using T = std::decay_t<decltype(value)>;
          if constexpr (std::is_same_v<T, app::internal::MoveDocumentRequest> ||
                        std::is_same_v<T, app::internal::MoveTodoRequest>)
            return value.id;
          else
            return std::nullopt;
        },
        operation);
#endif
    auto result = call(std::move(operation), owner);
    if (auto* error = std::get_if<app::MutationFailure>(&result.result)) {
#ifdef _WIN32
      // Physical/state assertions still apply, but Windows cannot promise the
      // source-removal durability required for confirmed Move success.
      if constexpr (std::is_same_v<Metadata, core::DocumentMetadata> ||
                    std::is_same_v<Metadata, core::TodoMetadata>) {
        if (move_id) {
          EXPECT_EQ(error->status, app::AuthoritativeChangeStatus::Unknown);
          EXPECT_EQ(error->evidence.steps.back().observation, app::StepObservation::Published);
          const auto saved = *catalog.read_view().find_record(*move_id);
          return std::get<storage::Located<Metadata>>(saved).metadata;
        }
      }
#endif
      ADD_FAILURE() << "Unexpected mutation failure: " << int(error->error.reason);
      throw std::runtime_error("Mutation failed");
    }
    return std::get<Metadata>(std::get<ipc::MutationValue>(std::move(result.result)));
  }
  core::DocumentMetadata document() {
    return saved<core::DocumentMetadata>(
        app::internal::CreateDocumentRequest{{"Document", "body", {{"tag"}}}, time, modified, {}});
  }
  core::DirectoryMetadata directory(core::DirectoryKind kind = core::DirectoryKind::Document) {
    return saved<core::DirectoryMetadata>(app::internal::CreateDirectoryRequest{kind, "Folder"});
  }
  app::MutationFailure failed(ipc::MutationPayload operation, ipc::Session owner = {}) {
    return std::get<app::MutationFailure>(call(std::move(operation), owner).result);
  }
  ipc::InstructionResult<ipc::NormalMutationResponse>
  raw_persist(ipc::PersistedMutation mutation, std::optional<core::Id> allocated = {}) {
    using Outcome = ipc::InstructionResult<ipc::NormalMutationResponse>;
    ipc::CommandBuilder<Outcome> builder;
    auto persist = builder.constant(ipc::PersistMutation{std::move(mutation)});
    auto outcome = builder.scope_for<ipc::PersistMutation, Outcome>(
        persist, std::nullopt, [&](auto& scope) { return scope.execute(persist); });
    builder.return_value(outcome);
    ipc::TestRequestCoordinator scheduler(
        1, 1, {}, {}, {},
        ipc::make_instruction_contracts(mutations.edit_locks, repository, coordinator));
    std::optional<Outcome> completed;
    auto ticket = scheduler.submit<Outcome>(
        {}, {first, app::MutationId::generate(), allocated}, builder.finish(),
        [&](auto completion) {
          if (auto* outcome = std::get_if<Outcome>(&completion.business))
            completed = *outcome;
          else
            ADD_FAILURE() << "Raw persist failed outside the Instruction outcome";
          return ipc::RequestCoordinator::Result{ipc::Message{ipc::MessageKind::Response, {}}};
        });
    scheduler.drain();
    if (ticket->exception) std::rethrow_exception(ticket->exception);
    if (!completed) throw std::logic_error("Missing raw persistence outcome");
    return *completed;
  }
  void acquire(const core::Id& id, ipc::Session owner = {}) {
    EXPECT_TRUE(std::holds_alternative<std::monostate>(
        mutations.handle(ipc::AcquireEditRequest{id}, owner ? owner : first)));
  }
};

TEST_F(MutationInstructions, StaleEditorSaveIsNotAppliedAndDoesNotReplaceTheObservedBase) {
  const auto record = document();
  acquire(record.id);
  const auto editing_base = base_revision(record.id);
  ASSERT_TRUE(editing_base);
  saved<core::DocumentMetadata>(
      ipc::UpdateDocumentRequest{
          record.id, {"command title", "command body", {}}, modified, editing_base, false},
      second);
  const auto command_revision = base_revision(record.id);
  ASSERT_TRUE(command_revision);
  EXPECT_NE(command_revision, editing_base);
  const app::DocumentEditableFields draft{"draft title", "unsaved draft", {{"draft"}}};
  const auto failure =
      failed(ipc::UpdateDocumentRequest{record.id, draft, time, editing_base, true});
  EXPECT_EQ(failure.error.reason, app::ErrorReason::RevisionConflict);
  EXPECT_EQ(failure.status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_EQ(base_revision(record.id), command_revision);
  const auto located =
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id));
  app::Revision actual{};
  const auto loaded = repository.load_document(record.id, located.relative_path, &actual);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(loaded));
  EXPECT_EQ(std::get<core::Document::Snapshot>(loaded).content, "command body");
  EXPECT_EQ(actual, command_revision);
  EXPECT_EQ(draft.content, "unsaved draft");
}

TEST_F(MutationInstructions, MissingRevisionIsRejectedWithoutChangingAuthoritativeContent) {
  const auto record = document();
  const auto before = base_revision(record.id);
  const auto failure = failed(ipc::UpdateDocumentRequest{
      record.id, {"replacement", "must not save", {}}, modified, {}, false});
  EXPECT_EQ(failure.error.reason, app::ErrorReason::RevisionConflict);
  EXPECT_EQ(failure.status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_EQ(base_revision(record.id), before);
}

TEST_F(MutationInstructions, UnsupportedCreationIntentRejectsWholeDraftWithoutWriting) {
  const auto record = document();
  acquire(record.id);
  const auto before = base_revision(record.id);
  const auto child = core::Id::generate();
  const app::DocumentEditableFields draft{
      "unsaved title",
      "ordinary text\n[Child](folio://document/?id=" + child.to_string() + "&rel=owned)",
      {}};
  const auto failure = failed(ipc::UpdateDocumentRequest{record.id, draft, modified, before, true});
  EXPECT_EQ(failure.error.reason, app::ErrorReason::UnsupportedCreationIntent);
  EXPECT_EQ(failure.status, app::AuthoritativeChangeStatus::NotApplied);
  const auto located =
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id));
  app::Revision after{};
  const auto loaded = repository.load_document(record.id, located.relative_path, &after);
  ASSERT_TRUE(std::holds_alternative<core::Document::Snapshot>(loaded));
  EXPECT_EQ(after, before);
  EXPECT_EQ(std::get<core::Document::Snapshot>(loaded).content, "body");
  EXPECT_FALSE(catalog.read_view().contains_entry(child));
  EXPECT_NE(draft.content.find("rel=owned"), std::string::npos);
  // Ordinary references are passive content and remain supported.
  saved<core::DocumentMetadata>(ipc::UpdateDocumentRequest{
      record.id,
      {"saved reference", "[Child](folio://document/?id=" + child.to_string() + ")", {}},
      modified,
      before,
      true});
  EXPECT_FALSE(catalog.read_view().contains_entry(child));
}

TEST_F(MutationInstructions, InvalidOwnershipSyntaxIsRejectedAsAnOwnershipFailure) {
  const auto record = document();
  const auto before = base_revision(record.id);
  const auto failure = failed(ipc::UpdateDocumentRequest{
      record.id,
      {"invalid ownership", "[Child](folio://document/?id=not-a-uuid&rel=owned)", {}},
      modified,
      before,
      false});
  EXPECT_EQ(failure.error.reason, app::ErrorReason::OwnershipInvalid);
  ASSERT_TRUE(failure.error.content_diagnostic);
  EXPECT_EQ(failure.error.content_diagnostic->record_id, record.id);
  EXPECT_EQ(failure.error.content_diagnostic->field, app::ContentField::Body);
  EXPECT_EQ(failure.error.content_diagnostic->code, content::DiagnosticCode::InvalidOwnershipUri);
  EXPECT_LT(failure.error.content_diagnostic->source.begin,
            failure.error.content_diagnostic->source.end);
  EXPECT_EQ(failure.status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_EQ(base_revision(record.id), before);
}

TEST_F(MutationInstructions, LocalLoadWarnsWhenAuthoritativeOwnershipSyntaxIsInvalid) {
  const auto record = document();
  const auto located =
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id));
  const auto path = paths.normal_root / located.relative_path;
  std::ifstream input(path, std::ios::binary);
  ASSERT_TRUE(input);
  std::string source{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
  const auto body = source.find("body");
  ASSERT_NE(body, std::string::npos);
  source.replace(body, 4, "[Child](folio://document/?id=not-a-uuid&rel=owned)");
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  ASSERT_TRUE(output);
  output << source;
  output.close();
  ASSERT_TRUE(output);

  ipc::TestAccessInstructions access{catalog, repository, coordinator};
  const auto response = access.handle(ipc::LoadDocumentRequest{record.id});
  const auto& annotated = std::get<app::Annotated<core::Document::Snapshot>>(response);
  const auto warning =
      std::find_if(annotated.annotation.begin(), annotated.annotation.end(), [](const auto& value) {
        return value.reason == app::WarningReason::OwnershipInvalid;
      });
  ASSERT_NE(warning, annotated.annotation.end());
  ASSERT_TRUE(warning->content_diagnostic);
  EXPECT_EQ(warning->content_diagnostic->record_id, record.id);
  EXPECT_EQ(warning->content_diagnostic->field, app::ContentField::Body);
  EXPECT_EQ(warning->content_diagnostic->code, content::DiagnosticCode::InvalidOwnershipUri);
  EXPECT_LT(warning->content_diagnostic->source.begin, warning->content_diagnostic->source.end);
  const auto encoded = ipc::codec::encode(annotated);
  ASSERT_TRUE(std::holds_alternative<std::string>(encoded));
  const auto decoded =
      ipc::codec::decode<app::Annotated<core::Document::Snapshot>>(std::get<std::string>(encoded));
  ASSERT_TRUE(std::holds_alternative<app::Annotated<core::Document::Snapshot>>(decoded));
  EXPECT_TRUE(std::get<app::Annotated<core::Document::Snapshot>>(decoded)
                  .annotation.front()
                  .content_diagnostic);
}

TEST_F(MutationInstructions, MoveCompositeUsesOneAdmissionAndPublishesInstructionEffects) {
  const auto record = document();
  const auto destination = directory();
  ipc::TestAccessInstructions access{catalog, repository, coordinator};
  auto submission = ipc::command_submission(
      ipc::MutationRequest{app::MutationId::generate(),
                           ipc::MoveRecordRequest{record.id, destination.id, modified, {}}},
      {});
  auto contracts = ipc::make_instruction_contracts(mutations.edit_locks, repository, coordinator);
  ipc::TestRequestCoordinator scheduler(1, 1, {}, {}, {}, contracts);
  std::optional<ipc::OperationResponse> response;
  auto execution_context = submission.context;
  auto program = ipc::make_command(std::move(submission));
  auto ticket = scheduler.submit<ipc::OperationResponse>(
      {ipc::TestRequestCoordinator::Lane::Query, {}}, std::move(execution_context),
      std::move(program), [&](ipc::ProcessCompletion<ipc::OperationResponse> result) {
        EXPECT_TRUE(std::holds_alternative<ipc::OperationResponse>(result.business));
        response = std::get<ipc::OperationResponse>(std::move(result.business));
        return ipc::TestRequestCoordinator::Result{ipc::Message{ipc::MessageKind::Response, {}}};
      });
  ASSERT_TRUE(ticket);
  scheduler.drain();
  ASSERT_TRUE(response);
  if (const auto* error = std::get_if<app::ApplicationError>(&*response))
    ADD_FAILURE() << "Unexpected Move error: " << error->message
                  << " reason=" << static_cast<int>(error->reason);
  ASSERT_TRUE(std::holds_alternative<ipc::NormalMutationResponse>(*response));
  const auto& outcome = std::get<ipc::NormalMutationResponse>(*response);
  ASSERT_TRUE(std::holds_alternative<ipc::MutationValue>(outcome.result));
  EXPECT_EQ(
      std::get<core::DocumentMetadata>(std::get<ipc::MutationValue>(outcome.result)).directory_id,
      destination.id);
  ASSERT_TRUE(ticket->effects);
  ASSERT_EQ(ticket->effects->size(), 1u);
  EXPECT_EQ(ticket->effects->at(0).evidence.entry_id, record.id);
}

TEST_F(MutationInstructions, BackendCreateHasNoFabricatedSessionAndUsesReservedIdentity) {
  ipc::TestAccessInstructions access{catalog, repository, coordinator};
  auto submission = ipc::command_submission(
      ipc::MutationRequest{
          app::MutationId::generate(),
          ipc::CreateDocumentRequest{{"internal", "body", {}}, time, modified, {}}},
      {});
  const auto allocated = submission.context.allocated_id;
  ASSERT_TRUE(allocated);
  EXPECT_FALSE(submission.context.session);
  auto contracts = ipc::make_instruction_contracts(mutations.edit_locks, repository, coordinator);
  ipc::TestRequestCoordinator scheduler(1, 1, {}, {}, {}, contracts);
  std::optional<ipc::OperationResponse> response;
  auto execution_context = submission.context;
  auto program = ipc::make_command(std::move(submission));
  auto ticket = scheduler.submit<ipc::OperationResponse>(
      {ipc::TestRequestCoordinator::Lane::Query, {}}, std::move(execution_context),
      std::move(program), [&](ipc::ProcessCompletion<ipc::OperationResponse> completion) {
        EXPECT_TRUE(std::holds_alternative<ipc::OperationResponse>(completion.business));
        response = std::get<ipc::OperationResponse>(std::move(completion.business));
        return ipc::TestRequestCoordinator::Result{ipc::Message{ipc::MessageKind::Response, {}}};
      });
  ASSERT_TRUE(ticket);
  scheduler.drain();
  EXPECT_FALSE(ticket->exception);
  ASSERT_TRUE(response);
  if (const auto* error = std::get_if<app::ApplicationError>(&*response))
    ADD_FAILURE() << "Unexpected Create error: " << error->message
                  << " reason=" << static_cast<int>(error->reason);
  EXPECT_TRUE(catalog.read_view().contains_entry(*allocated));
  ASSERT_TRUE(ticket->effects);
  ASSERT_EQ(ticket->effects->size(), 1u);
  EXPECT_EQ(ticket->effects->at(0).evidence.entry_id, *allocated);
}

TEST_F(MutationInstructions, CompatibleReadOnlyEntryReturnsNotAppliedAndEncodesItsReason) {
  const auto record = document();
  acquire(record.id);
  const auto located =
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id));
  const auto path = paths.normal_root / located.relative_path;
  std::ifstream input(path, std::ios::binary);
  std::string bytes{std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
  input.close();
  bytes.insert(4, "future_property = true\n");
  {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output << bytes;
  }
  ASSERT_TRUE(
      std::holds_alternative<std::vector<storage::ExcludedObject>>(coordinator.refresh_all()));
  const auto assessed = catalog.read_view().find_record(record.id);
  ASSERT_TRUE(assessed);
  EXPECT_TRUE(std::get<storage::DocumentMetadata>(*assessed).read_only);
  ipc::TestAccessInstructions access{catalog, repository, coordinator};
  const auto loaded = access.handle(ipc::LoadDocumentRequest{record.id});
  ASSERT_TRUE(std::holds_alternative<app::Annotated<core::Document::Snapshot>>(loaded));
  const auto& warnings = std::get<app::Annotated<core::Document::Snapshot>>(loaded).annotation;
  ASSERT_EQ(warnings.size(), 1);
  EXPECT_EQ(warnings.front().reason, app::WarningReason::EntryReadOnly);
  // Prove that rejection uses Catalog state before attempting a filesystem read.
  const auto saved_path = path.string() + ".held";
  fs::rename(path, saved_path);
  const auto result = call(ipc::UpdateDocumentRequest{
      record.id, {"new", "new body", {}}, modified, base_revision(record.id), true});
  ASSERT_TRUE(std::holds_alternative<app::MutationFailure>(result.result));
  const auto& failure = std::get<app::MutationFailure>(result.result);
  EXPECT_EQ(failure.error.reason, app::ErrorReason::EntryWriteProtected);
  EXPECT_EQ(failure.status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_EQ(coordinator.read_state().status, storage::CatalogStatus::Ready);
  const auto wire = ipc::codec::encode(result);
  ASSERT_TRUE(std::holds_alternative<std::string>(wire));
  const auto decoded = ipc::codec::decode<ipc::NormalMutationResponse>(std::get<std::string>(wire));
  ASSERT_TRUE(std::holds_alternative<ipc::NormalMutationResponse>(decoded));
  EXPECT_EQ(std::get<app::MutationFailure>(std::get<ipc::NormalMutationResponse>(decoded).result)
                .error.reason,
            app::ErrorReason::EntryWriteProtected);
  fs::rename(saved_path, path);
  std::ifstream after(path, std::ios::binary);
  EXPECT_EQ((std::string{std::istreambuf_iterator<char>{after}, std::istreambuf_iterator<char>{}}),
            bytes);
}

TEST_F(MutationInstructions, CreateAllKindsUsesBackendIdsAndPreservesBothFrontendContexts) {
  auto a = document(), b = document();
  EXPECT_NE(a.id, b.id);
  auto log = saved<core::LogMetadata>(app::internal::CreateLogRequest{
      {"Log", "body", {std::chrono::year{2027} / 1 / 15, "UTC", {}}, {{"tag"}}}, time, modified});
  auto todo = saved<core::TodoMetadata>(app::internal::CreateTodoRequest{{"Task",
                                                                          "notes",
                                                                          core::TodoStatus::Pending,
                                                                          core::TodoPriority::High,
                                                                          {},
                                                                          {{"checkbox", false}}},
                                                                         time,
                                                                         modified,
                                                                         {}});
  auto dir = directory();
  EXPECT_EQ(log.privacy, core::Privacy::Normal);
  EXPECT_EQ(todo.created.timestamp, time.timestamp);
  EXPECT_EQ(todo.modified.timestamp, modified.timestamp);
  EXPECT_EQ(a.modified.timezone, modified.timezone);
  EXPECT_EQ(a.modified.location, modified.location);
  EXPECT_TRUE(catalog.read_view().contains_entry(dir.id));
  EXPECT_TRUE(catalog.unpersisted());
  EXPECT_TRUE(fs::exists(paths.application.state / "session.marker"));
  EXPECT_FALSE(fs::exists(paths.application.state / "index/normal.msgpack"));
}

TEST_F(MutationInstructions, UpdateMoveInEitherOrderPreservesCurrentMembershipAndImmutableFields) {
  auto record = document();
  auto dir = directory();
  acquire(record.id);
  // An unrelated invalid file would break discovery. These operations use known locators.
  std::ofstream(paths.normal_root / "documents/unrelated.md") << "malformed unrelated file";
  saved<core::DocumentMetadata>(app::internal::MoveDocumentRequest{record.id, dir.id, modified});
  app::DocumentEditableFields old_fields{"Changed", "new content", {{"new-tag"}}};
  auto updated = saved<core::DocumentMetadata>(app::internal::UpdateDocumentRequest{
      record.id, old_fields, time, base_revision(record.id), true});
  EXPECT_EQ(updated.directory_id, dir.id);
  EXPECT_EQ(updated.modified.timestamp, time.timestamp); // Context is not a monotonic version.
  saved<core::DocumentMetadata>(app::internal::MoveDocumentRequest{record.id, {}, modified});
  const auto located =
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id));
  auto state = std::get<core::Document::Snapshot>(
      repository.load_document(record.id, located.relative_path));
  EXPECT_EQ(state.common.title, old_fields.title);
  EXPECT_EQ(state.content, old_fields.content);
  EXPECT_EQ(state.common.created.timestamp, record.created.timestamp);
  EXPECT_EQ(state.common.privacy, record.privacy);
  EXPECT_FALSE(state.directory_id);
  EXPECT_EQ(state.common.modified.timezone, modified.timezone);
}

TEST_F(MutationInstructions, LocksCoverRecordsAndDirectoriesAndExpireWithSessionOwnership) {
  auto record = document();
  auto dir = directory();
  acquire(record.id);
  acquire(record.id); // Same-owner acquisition is harmless and does not reload.
  saved<core::DocumentMetadata>(app::internal::MoveDocumentRequest{record.id, dir.id, modified},
                                second);
  EXPECT_EQ(failed(
                app::internal::UpdateDocumentRequest{
                    record.id, {"title", "body", {}}, modified, base_revision(record.id), true},
                second)
                .error.reason,
            app::ErrorReason::LockConflict);
  auto release = mutations.handle(ipc::ReleaseEditRequest{record.id}, second);
  EXPECT_EQ(std::get<app::ApplicationError>(release).reason, app::ErrorReason::LockConflict);
  acquire(dir.id);
  saved<core::DirectoryMetadata>(
      app::internal::RenameDirectoryRequest{dir.id, "Other", base_revision(dir.id)}, second);
  saved<core::DirectoryMetadata>(
      app::internal::RenameDirectoryRequest{dir.id, "Owner rename", base_revision(dir.id)});
  EXPECT_TRUE(std::holds_alternative<core::Document::Snapshot>(repository.load_document(
      record.id, std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id))
                     .relative_path)));
  first.reset();
  acquire(record.id, second);
  acquire(dir.id, second);
  EXPECT_TRUE(std::holds_alternative<std::monostate>(
      mutations.handle(ipc::ReleaseEditRequest{record.id}, second)));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(
      mutations.handle(ipc::ReleaseEditRequest{record.id}, second)));
}

TEST_F(MutationInstructions, ImmediateMutationsDoNotRequireLongLivedLocksButContentUpdatesDo) {
  auto record = document();
  EXPECT_EQ(failed(app::internal::UpdateDocumentRequest{
                       record.id, {"title", "body", {}}, modified, base_revision(record.id), true})
                .error.reason,
            app::ErrorReason::EditLockRequired);
  auto dir = directory();
  saved<core::DocumentMetadata>(app::internal::MoveDocumentRequest{record.id, dir.id, modified});
  saved<core::DirectoryMetadata>(
      app::internal::RenameDirectoryRequest{dir.id, "Renamed", base_revision(dir.id)});
  auto task = saved<core::TodoMetadata>(app::internal::CreateTodoRequest{{"Task",
                                                                          "retain notes",
                                                                          core::TodoStatus::Pending,
                                                                          core::TodoPriority::High,
                                                                          {},
                                                                          {{"retain", true}}},
                                                                         time,
                                                                         modified,
                                                                         {}});
  saved<core::TodoMetadata>(
      app::internal::SetTodoStatusRequest{task.id, core::TodoStatus::Completed, time});
  const auto locator =
      std::get<storage::TodoMetadata>(*catalog.read_view().find_record(task.id)).relative_path;
  auto state = std::get<core::Todo::Snapshot>(repository.load_todo(task.id, locator));
  EXPECT_EQ(state.notes, "retain notes");
  ASSERT_EQ(state.checkboxes.size(), 1u);
  EXPECT_TRUE(state.checkboxes[0].completed);
  acquire(task.id);
  saved<core::TodoMetadata>(
      app::internal::SetTodoStatusRequest{task.id, core::TodoStatus::Pending, modified}, second);
}

TEST_F(MutationInstructions, PrerequisitesRejectBeforeWritingAndAcquisitionDoesNotReadFiles) {
  auto record = document();
  EXPECT_EQ(failed(app::internal::UpdateDocumentRequest{core::Id::generate(),
                                                        {"title", "body", {}},
                                                        modified,
                                                        base_revision(core::Id::generate()),
                                                        true})
                .error.reason,
            app::ErrorReason::NotFound);
  EXPECT_EQ(
      failed(app::internal::UpdateTodoRequest{
                 record.id,
                 {"title", "notes", core::TodoStatus::Pending, core::TodoPriority::None, {}, {}},
                 modified,
                 base_revision(record.id),
                 true})
          .error.reason,
      app::ErrorReason::WrongRecordType);
  auto wrong_dir = directory(core::DirectoryKind::Todo);
  auto error = failed(app::internal::MoveDocumentRequest{record.id, wrong_dir.id, modified});
  EXPECT_EQ(error.status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_EQ(error.error.reason, app::ErrorReason::WrongRecordType);
  auto locator = std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id))
                     .relative_path;
  fs::remove(paths.normal_root / locator);
  auto acquired = mutations.handle(ipc::AcquireEditRequest{record.id}, first);
  ASSERT_TRUE(std::holds_alternative<std::monostate>(acquired));
  auto loaded = ipc::TestAccessInstructions{catalog, repository, coordinator}.handle(
      ipc::LoadDocumentRequest{record.id});
  EXPECT_EQ(std::get<app::ApplicationError>(loaded).reason, app::ErrorReason::StaleLocation);
  EXPECT_EQ(
      std::get<app::ApplicationError>(mutations.handle(ipc::AcquireEditRequest{record.id}, second))
          .reason,
      app::ErrorReason::LockConflict);
  auto stale = failed(app::internal::MoveDocumentRequest{record.id, {}, modified});
  EXPECT_EQ(stale.error.reason, app::ErrorReason::StaleLocation);
  EXPECT_EQ(stale.status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_EQ(coordinator.read_state().status, storage::CatalogStatus::Ready);
}

TEST_F(MutationInstructions, AcquisitionChecksCatalogAndOwnershipWithoutAuthoritativeAccess) {
  auto missing = mutations.handle(ipc::AcquireEditRequest{core::Id::generate()}, first);
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(missing));
  EXPECT_EQ(std::get<app::ApplicationError>(missing).reason, app::ErrorReason::NotFound);
  auto dir = directory();
  fs::remove_all(paths.normal_root / "documents" / dir.id.to_string());
  acquire(dir.id);
  acquire(dir.id);
  EXPECT_EQ(
      std::get<app::ApplicationError>(mutations.handle(ipc::AcquireEditRequest{dir.id}, second))
          .reason,
      app::ErrorReason::LockConflict);
  EXPECT_TRUE(std::holds_alternative<std::monostate>(
      mutations.handle(ipc::ReleaseEditRequest{dir.id}, first)));
  acquire(dir.id, second);

  ASSERT_TRUE(std::holds_alternative<storage::SaveOutcome>(coordinator.finish_session()));
  auto unavailable = mutations.handle(ipc::AcquireEditRequest{dir.id}, second);
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(unavailable));
  EXPECT_EQ(std::get<app::ApplicationError>(unavailable).reason,
            app::ErrorReason::MetadataUnavailable);
  // Release remains available even if Catalog readiness was lost.
  EXPECT_TRUE(std::holds_alternative<std::monostate>(
      mutations.handle(ipc::ReleaseEditRequest{dir.id}, second)));
}

TEST_F(MutationInstructions, BeforePublicationAndPublishedUncertainFailuresRemainDistinct) {
  auto record = document();
  acquire(record.id);
  storage::internal::repository_test_hooks.write =
      [](const fs::path& path, std::string_view, bool) -> storage::StorageResult<std::monostate> {
    return folio::persistence::FileError{
        folio::persistence::FileErrorCode::IoError, path, "injected", {}, false};
  };
  auto before = failed(app::internal::UpdateDocumentRequest{
      record.id, {"title", "body", {}}, modified, base_revision(record.id), true});
  EXPECT_EQ(before.status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_EQ(before.evidence.steps[0].observation, app::StepObservation::NotCompleted);
  EXPECT_EQ(coordinator.read_state().status, storage::CatalogStatus::Ready);
  storage::internal::repository_test_hooks.write =
      [](const fs::path& path, std::string_view bytes,
         bool) -> storage::StorageResult<std::monostate> {
    auto written = folio::persistence::replace_file_atomic(path, bytes);
    if (auto* failure = std::get_if<folio::persistence::FileError>(&written)) return *failure;
    return folio::persistence::FileError{
        folio::persistence::FileErrorCode::DurabilityFailure, path, "injected", {}, true};
  };
  auto after = failed(app::internal::UpdateDocumentRequest{
      record.id, {"title", "written", {}}, modified, base_revision(record.id), true});
  EXPECT_EQ(after.status, app::AuthoritativeChangeStatus::Unknown);
  EXPECT_EQ(after.evidence.steps[0].observation, app::StepObservation::Published);
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
  EXPECT_TRUE(std::holds_alternative<storage::CoordinatorError>(coordinator.finish_session()));
  EXPECT_TRUE(fs::exists(paths.application.state / "session.marker"));
}

TEST_F(MutationInstructions, CatalogFailureRetainsAppliedAndPreventsFurtherWrites) {
  auto record = document();
  acquire(record.id);
  storage::internal::repository_test_hooks.before_projection = [] { throw 7; };
  try {
    (void)call(app::internal::UpdateDocumentRequest{
        record.id, {"new title", "saved content", {}}, modified, base_revision(record.id), true});
    FAIL() << "Unexpected Catalog callback exception became an ordinary mutation result";
  } catch (const ipc::InvariantError& defect) {
    ASSERT_TRUE(defect.persistence);
    EXPECT_EQ(defect.persistence->stage,
              storage::MutationFailureStage::CatalogSynchronizationFailed);
    EXPECT_EQ(defect.persistence->evidence.write,
              storage::PersistenceObservation::DurabilityConfirmed);
  }
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
  storage::internal::repository_test_hooks = {};
  const auto located = repository.locate_record(storage::RecordType::Document, record.id);
  ASSERT_TRUE(std::holds_alternative<fs::path>(located));
  EXPECT_EQ(std::get<core::Document::Snapshot>(
                repository.load_document(record.id, std::get<fs::path>(located)))
                .content,
            "saved content");
  EXPECT_EQ(
      failed(
          app::internal::UpdateDocumentRequest{
              record.id, {"later", "must not save", {}}, modified, base_revision(record.id), true})
          .status,
      app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_TRUE(std::holds_alternative<storage::CoordinatorError>(coordinator.finish_session()));
  EXPECT_TRUE(fs::exists(paths.application.state / "session.marker"));
}

TEST_F(MutationInstructions, MoveRediscoveryAfterChangedPlacementPrecedesAllPublication) {
  const auto record = document();
  const auto destination = directory();
  const auto obsolete = directory();
  unsigned inspections = 0;
  after_instruction = [&](const ipc::Command& command, auto& result) {
    if (!std::holds_alternative<ipc::InspectPlacement>(command)) return;
    // Simulate an observation made before placement changed. Protected current
    // inspection must reject that observation before any publication.
    if (++inspections == 1)
      std::get<ipc::Placement>(std::get<ipc::CommandValue>(result)).directory = obsolete.id;
  };
  saved<core::DocumentMetadata>(ipc::MoveDocumentRequest{record.id, destination.id, modified});
  EXPECT_EQ(inspections, 4u);
  EXPECT_EQ(move_instructions, (std::vector<std::string>{"publish", "remove", "synchronize"}));
  ASSERT_EQ(last_effects.size(), 1u);
  EXPECT_EQ(last_effects[0].evidence.source, app::DirectoryRef{core::RecordType::Document});
  EXPECT_EQ(last_effects[0].evidence.destination, app::DirectoryRef{destination.id});
}

TEST_F(MutationInstructions, MoveDeliveryRetainsEffectsWhenIrFailsAfterPublication) {
  const auto record = document();
  const auto dir = directory();
  const auto mutation_id = app::MutationId::generate();
  auto make = [&](ipc::CommandSubmission submission) {
    const auto command = std::get<ipc::MoveCommand>(submission.command);
    ipc::CommandBuilder<ipc::OperationResponse> builder;
    auto publication =
        builder.constant(protect(ipc::PublishRecordDestination{command.id,
                                                               core::RecordType::Document,
                                                               {},
                                                               command.directory_id,
                                                               command.modified,
                                                               *base_revision(record.id)}));
    auto result = builder.scope_for<ipc::PublishRecordDestination, ipc::OperationResponse>(
        publication, std::nullopt, [&](auto& scope) {
          [[maybe_unused]] auto receipt = scope.execute_required(publication);
          return scope.template compute<ipc::OperationResponse>(
              []() -> core::Result<ipc::OperationResponse, app::ApplicationError> {
                return app::ApplicationError{app::ErrorCategory::InvalidRequest,
                                             app::ErrorReason::ResourceLimit,
                                             "synthetic IR interruption",
                                             {}};
              });
        });
    builder.return_value(result);
    return builder.finish();
  };
  ipc::TestRequestCoordinator scheduler(
      1, 1, {}, {}, make,
      ipc::make_instruction_contracts(mutations.edit_locks, repository, coordinator));
  std::optional<ipc::OperationResponse> response;
  auto ticket = scheduler.admit_operation(
      ipc::MutationRequest{mutation_id, ipc::MoveDocumentRequest{record.id, dir.id, modified}},
      first, {}, [&](ipc::OperationResponse value, bool mutation) {
        EXPECT_TRUE(mutation);
        response = std::move(value);
        return ipc::RequestCoordinator::Result{ipc::Message{ipc::MessageKind::Response, {}}};
      });
  scheduler.drain();
  ASSERT_FALSE(ticket->exception);
  ASSERT_TRUE(response);
  const auto& result = std::get<ipc::NormalMutationResponse>(*response);
  EXPECT_EQ(result.mutation_id, mutation_id);
  const auto& failure = std::get<app::MutationFailure>(result.result);
  EXPECT_EQ(failure.status, app::AuthoritativeChangeStatus::PartiallyApplied);
  EXPECT_EQ(failure.error.reason, app::ErrorReason::ResourceLimit);
  EXPECT_EQ(failure.evidence.steps[0].observation, app::StepObservation::DurabilityConfirmed);
  EXPECT_EQ(failure.evidence.steps[1].observation, app::StepObservation::NotAttempted);
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
}

TEST_F(MutationInstructions, MoveReceiptCannotAuthorizeSourceRemovalUnderAnotherReservation) {
  const auto record = document();
  const auto dir = directory();
  const auto source =
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id))
          .relative_path;
  using Outcome = ipc::InstructionResult<std::monostate>;
  ipc::CommandBuilder<Outcome> builder;
  auto publication_instruction = builder.constant(protect(ipc::PublishRecordDestination{
      record.id, core::RecordType::Document, {}, dir.id, modified, *base_revision(record.id)}));
  auto receipt = builder.scope_for<ipc::PublishRecordDestination, ipc::PublishedMove>(
      publication_instruction, std::nullopt,
      [&](auto& scope) { return scope.execute_required(publication_instruction); });
  auto removal = builder.compute<ipc::RemoveMovedSource>(
      [](const ipc::PublishedMove& value) { return ipc::RemoveMovedSource{value}; }, receipt);
  auto outcome = builder.scope_for<ipc::RemoveMovedSource, Outcome>(
      removal, std::nullopt, [&](auto& scope) { return scope.execute(removal); });
  builder.return_value(outcome);
  const auto result = synthetic(builder.finish());
  const auto& removed = std::get<Outcome>(result.business);
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(removed.result));
  EXPECT_EQ(std::get<app::ApplicationError>(removed.result).reason,
            app::ErrorReason::InvalidReservation);
  ASSERT_EQ(result.effects.size(), 1u);
  EXPECT_EQ(result.effects[0].status, app::AuthoritativeChangeStatus::PartiallyApplied);
  EXPECT_TRUE(fs::exists(paths.normal_root / source));
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
}

TEST_F(MutationInstructions, PublicationInstructionIndependentlyRejectsStaleRevision) {
  const auto record = document();
  const auto dir = directory();
  const auto stale = *base_revision(record.id);
  saved<core::DocumentMetadata>(
      ipc::UpdateDocumentRequest{record.id, {"changed", "changed", {}}, modified, stale, false});
  using Outcome = ipc::InstructionResult<ipc::PublishedMove>;
  ipc::CommandBuilder<Outcome> builder;
  auto instruction = builder.constant(ipc::PublishRecordDestination{
      record.id, core::RecordType::Document, {}, dir.id, modified, stale});
  auto outcome = builder.scope_for<ipc::PublishRecordDestination, Outcome>(
      instruction, std::nullopt, [&](auto& scope) { return scope.execute(instruction); });
  builder.return_value(outcome);
  const auto result = synthetic(builder.finish());
  const auto& published = std::get<Outcome>(result.business);
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(published.result));
  EXPECT_EQ(std::get<app::ApplicationError>(published.result).reason,
            app::ErrorReason::RevisionConflict);
  ASSERT_EQ(result.effects.size(), 1u);
  EXPECT_EQ(result.effects[0].status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Ready);
}

TEST_F(MutationInstructions, MovePlanningFailureBetweenStepsKeepsEarlierPublicationEvidence) {
  const auto record = document();
  const auto dir = directory();
  reject_plan = [](const ipc::Command& command) -> std::optional<app::ApplicationError> {
    if (std::holds_alternative<ipc::RemoveMovedSource>(command))
      return app::ApplicationError{app::ErrorCategory::InvalidRequest,
                                   app::ErrorReason::DependenciesChanged,
                                   "injected planning failure",
                                   {}};
    return {};
  };
  const auto failure = failed(ipc::MoveDocumentRequest{record.id, dir.id, modified});
  EXPECT_EQ(failure.error.reason, app::ErrorReason::DependenciesChanged);
  EXPECT_EQ(failure.status, app::AuthoritativeChangeStatus::PartiallyApplied);
  EXPECT_EQ(failure.evidence.steps[0].observation, app::StepObservation::DurabilityConfirmed);
  EXPECT_EQ(failure.evidence.steps[1].observation, app::StepObservation::NotAttempted);
  ASSERT_EQ(last_effects.size(), 1u);
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
}

TEST_F(MutationInstructions, UnconfirmedMovePublicationPreservesSourceAndDoesNotContinue) {
  const auto record = document();
  const auto dir = directory();
  const auto source =
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id))
          .relative_path;
  storage::internal::repository_test_hooks.write =
      [](const fs::path& path, std::string_view bytes,
         bool create_only) -> storage::StorageResult<std::monostate> {
    EXPECT_TRUE(create_only);
    auto written = folio::persistence::create_file_atomic(path, bytes);
    if (auto* error = std::get_if<folio::persistence::FileError>(&written)) return *error;
    // Injected loss of confirmation, not proof that the actual sync failed.
    return folio::persistence::FileError{folio::persistence::FileErrorCode::DurabilityFailure,
                                         path,
                                         "injected durability confirmation failure",
                                         {},
                                         true};
  };
  const auto failure = failed(ipc::MoveDocumentRequest{record.id, dir.id, modified});
  EXPECT_EQ(failure.status, app::AuthoritativeChangeStatus::Unknown);
  EXPECT_EQ(failure.evidence.steps[0].observation, app::StepObservation::Published);
  EXPECT_EQ(failure.evidence.steps[1].observation, app::StepObservation::NotAttempted);
  EXPECT_EQ(move_instructions, (std::vector<std::string>{"publish"}));
  EXPECT_TRUE(fs::exists(paths.normal_root / source));
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
}

#ifndef _WIN32
TEST_F(MutationInstructions, MoveCatalogFailureRetainsOneAppliedLogicalEffect) {
  const auto record = document();
  const auto dir = directory();
  before_instruction = [&](const ipc::Command& command) {
    if (std::holds_alternative<ipc::SynchronizeMovedRecord>(command)) {
      // Deterministic Catalog failure after both authoritative steps.
      (void)catalog.remove_record(record.id);
    }
  };
  const auto failure = failed(ipc::MoveDocumentRequest{record.id, dir.id, modified});
  EXPECT_EQ(failure.error.reason, app::ErrorReason::CatalogSynchronizationFailed);
  EXPECT_EQ(failure.status, app::AuthoritativeChangeStatus::Applied);
  EXPECT_EQ(failure.evidence.steps[0].observation, app::StepObservation::DurabilityConfirmed);
  EXPECT_EQ(failure.evidence.steps[1].observation, app::StepObservation::DurabilityConfirmed);
  ASSERT_EQ(last_effects.size(), 1u);
  EXPECT_EQ(last_effects[0].status, app::AuthoritativeChangeStatus::Applied);
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
}
#endif

TEST_F(MutationInstructions, FailedMoveDestinationDoesNotExecuteSourceRemoval) {
  const auto record = document();
  const auto dir = directory();
  storage::internal::repository_test_hooks.write =
      [](const fs::path& path, std::string_view, bool) -> storage::StorageResult<std::monostate> {
    return folio::persistence::FileError{folio::persistence::FileErrorCode::IoError, path,
                                         "publication refused",
                                         std::make_error_code(std::errc::permission_denied), false};
  };
  const auto result = failed(ipc::MoveDocumentRequest{record.id, dir.id, modified});
  EXPECT_EQ(result.status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_EQ(move_instructions, (std::vector<std::string>{"publish"}));
  ASSERT_EQ(last_effects.size(), 1u);
  EXPECT_EQ(last_effects[0].evidence.steps[0].observation, app::StepObservation::NotCompleted);
  EXPECT_EQ(last_effects[0].evidence.steps[1].observation, app::StepObservation::NotAttempted);
}

TEST_F(MutationInstructions, MoveComposesPublicationRemovalAndCatalogUnderOneLogicalEffect) {
  const auto record = document();
  const auto dir = directory();
  const auto source =
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id))
          .relative_path;
  const auto destination = fs::path("documents") / dir.id.to_string() / source.filename();
  before_instruction = [&](const ipc::Command& command) {
    if (std::holds_alternative<ipc::RemoveMovedSource>(command)) {
      EXPECT_TRUE(fs::exists(paths.normal_root / source));
      EXPECT_TRUE(fs::exists(paths.normal_root / destination));
      EXPECT_EQ(std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id))
                    .relative_path,
                source);
    }
    if (std::holds_alternative<ipc::SynchronizeMovedRecord>(command)) {
      EXPECT_FALSE(fs::exists(paths.normal_root / source));
      EXPECT_TRUE(fs::exists(paths.normal_root / destination));
      EXPECT_EQ(std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id))
                    .relative_path,
                source);
    }
  };
  saved<core::DocumentMetadata>(ipc::MoveDocumentRequest{record.id, dir.id, modified});
  EXPECT_EQ(move_instructions, (std::vector<std::string>{"publish", "remove", "synchronize"}));
  ASSERT_EQ(last_effects.size(), 1u);
#ifndef _WIN32
  EXPECT_EQ(last_effects[0].status, app::AuthoritativeChangeStatus::Applied);
#endif
  EXPECT_EQ(last_effects[0].evidence.entry_id, record.id);
  EXPECT_EQ(last_effects[0].evidence.steps.size(), 2u);
}

TEST_F(MutationInstructions, FatalBetweenMoveInstructionsRetainsPublicationAndInvalidatesCatalog) {
  const auto record = document();
  const auto dir = directory();
  before_instruction = [](const ipc::Command& command) {
    if (std::holds_alternative<ipc::RemoveMovedSource>(command))
      throw ipc::InvariantError("between Move steps");
  };
  EXPECT_THROW(call(ipc::MoveDocumentRequest{record.id, dir.id, modified}), ipc::InvariantError);
  ASSERT_EQ(last_effects.size(), 1u);
  EXPECT_EQ(last_effects[0].status, app::AuthoritativeChangeStatus::PartiallyApplied);
  EXPECT_EQ(last_effects[0].evidence.steps[0].observation,
            app::StepObservation::DurabilityConfirmed);
  EXPECT_EQ(last_effects[0].evidence.steps[1].observation, app::StepObservation::NotAttempted);
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
}

TEST_F(MutationInstructions, FatalMoveRemovalRetainsUnknownSourceAndOriginalDefect) {
  const auto record = document();
  const auto dir = directory();
  storage::internal::repository_test_hooks.remove_source = [](const fs::path&,
                                                              std::error_code&) -> bool {
    throw ipc::InvariantError("source removal defect");
  };
  try {
    (void)call(ipc::MoveDocumentRequest{record.id, dir.id, modified});
    FAIL();
  } catch (const ipc::InvariantError& error) {
    EXPECT_STREQ(error.what(), "source removal defect");
    ASSERT_TRUE(error.persistence);
  }
  ASSERT_EQ(last_effects.size(), 1u);
  EXPECT_EQ(last_effects[0].status, app::AuthoritativeChangeStatus::Unknown);
  EXPECT_EQ(last_effects[0].evidence.steps[0].observation,
            app::StepObservation::DurabilityConfirmed);
  EXPECT_EQ(last_effects[0].evidence.steps[1].observation, app::StepObservation::Unknown);
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
}

#ifndef _WIN32
TEST_F(MutationInstructions, FatalMoveProjectionRetainsBothDurableSteps) {
  const auto record = document();
  const auto dir = directory();
  storage::internal::repository_test_hooks.before_projection = [] {
    throw ipc::InvariantError("Move projection defect");
  };
  EXPECT_THROW(call(ipc::MoveDocumentRequest{record.id, dir.id, modified}), ipc::InvariantError);
  ASSERT_EQ(last_effects.size(), 1u);
  EXPECT_EQ(last_effects[0].status, app::AuthoritativeChangeStatus::Applied);
  EXPECT_EQ(last_effects[0].evidence.steps[1].observation,
            app::StepObservation::DurabilityConfirmed);
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
}
#endif

TEST_F(MutationInstructions, MoveFailureRetainsDurableDestinationAndUnremovedSource) {
  auto record = document();
  auto dir = directory();
  auto source = std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id))
                    .relative_path;
  storage::internal::repository_test_hooks.remove_source = [](const fs::path&,
                                                              std::error_code& ec) {
    ec = std::make_error_code(std::errc::permission_denied);
    return false;
  };
  auto failure = failed(app::internal::MoveDocumentRequest{record.id, dir.id, modified});
  EXPECT_EQ(failure.status, app::AuthoritativeChangeStatus::PartiallyApplied);
  ASSERT_EQ(failure.evidence.steps.size(), 2u);
  EXPECT_EQ(failure.evidence.steps[0].observation, app::StepObservation::DurabilityConfirmed);
  EXPECT_EQ(failure.evidence.steps[1].observation, app::StepObservation::NotCompleted);
  EXPECT_TRUE(fs::exists(paths.normal_root / source));
  EXPECT_TRUE(fs::exists(paths.normal_root / "documents" / dir.id.to_string() / source.filename()));
  EXPECT_EQ(std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id))
                .relative_path,
            source);
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
}

#ifndef _WIN32
TEST_F(MutationInstructions, MoveRemovalSyncFailureIsUnknownRatherThanApplied) {
  auto record = document();
  auto dir = directory();
  storage::internal::repository_test_hooks.sync_source = [](int) {
    errno = EIO;
    return false;
  };
  auto failure = failed(app::internal::MoveDocumentRequest{record.id, dir.id, modified});
  EXPECT_EQ(failure.status, app::AuthoritativeChangeStatus::Unknown);
  EXPECT_EQ(failure.evidence.steps[1].observation, app::StepObservation::Published);
}
#endif

TEST_F(MutationInstructions, DirectoryCreationFailureDoesNotCallEmptyFolderAnAppliedEntry) {
  storage::internal::repository_test_hooks.write =
      [](const fs::path& path, std::string_view, bool) -> storage::StorageResult<std::monostate> {
    return folio::persistence::FileError{
        folio::persistence::FileErrorCode::IoError, path, "injected", {}, false};
  };
  auto failure =
      failed(app::internal::CreateDirectoryRequest{core::DirectoryKind::Document, "Folder"});
  EXPECT_EQ(failure.status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_FALSE(fs::exists(paths.normal_root / "documents" / failure.evidence.entry_id.to_string()));
  // Protected creation leaves only its owned assembly folder, never a bare
  // canonical UUID folder that could be mistaken for logical completion.
  if (recovery_system) {
    bool staged = false;
    for (const auto& object : fs::directory_iterator(paths.normal_root))
      staged |= object.path().filename().string().starts_with(".directory-create-");
    EXPECT_TRUE(staged);
  }
  EXPECT_FALSE(catalog.read_view().contains_entry(failure.evidence.entry_id));
  EXPECT_TRUE(fs::exists(paths.application.state / "session.marker"));
}

TEST_F(MutationInstructions, MutationAndLockWireTypesRoundTripUsingExistingProtocol) {
  auto record = document();
  auto dir = directory();
  std::vector<ipc::OperationRequest> requests{
      ipc::AcquireEditRequest{record.id}, ipc::ReleaseEditRequest{record.id},
      ipc::MutationRequest{
          app::MutationId::generate(),
          app::internal::UpdateDocumentRequest{
              record.id, {"title", "body", {{"tag"}}}, modified, base_revision(record.id), true}},
      ipc::MutationRequest{app::MutationId::generate(),
                           app::internal::MoveDocumentRequest{record.id, dir.id, modified}}};
  for (const auto& request : requests) {
    auto bytes = std::get<std::string>(ipc::codec::encode<ipc::OperationRequest>(request));
    auto decoded = ipc::codec::decode<ipc::OperationRequest>(bytes);
    ASSERT_TRUE(std::holds_alternative<ipc::OperationRequest>(decoded));
    EXPECT_EQ(std::get<std::string>(ipc::codec::encode<ipc::OperationRequest>(
                  std::get<ipc::OperationRequest>(decoded))),
              bytes);
    EXPECT_TRUE(std::holds_alternative<ipc::IpcError>(
        ipc::codec::decode<ipc::OperationRequest>(bytes + "x")));
  }
}
} // namespace

TEST_F(MutationInstructions,
       AcceptedActionKeepsOwnershipAfterDisconnectAndCleanupFollowsExecution) {
  auto record = document();
  acquire(record.id);
  ipc::TestRequestCoordinator coordinator(4);
  std::promise<void> entered, release;
  auto gate = release.get_future().share();
  auto blocking = coordinator.admit([&]() -> ipc::TestRequestCoordinator::Result {
    entered.set_value();
    gate.wait();
    return ipc::Message{ipc::MessageKind::Response, {}};
  });
  entered.get_future().wait();
  std::optional<app::ApplicationError> other_failure;
  auto other = coordinator.admit([&]() -> ipc::TestRequestCoordinator::Result {
    other_failure = std::get<app::ApplicationError>(
        mutations.handle(ipc::AcquireEditRequest{record.id}, second));
    return ipc::Message{ipc::MessageKind::Response, {}};
  });
  bool saved_after_disconnect = false;
  auto accepted = coordinator.admit([&, owner = first]() -> ipc::TestRequestCoordinator::Result {
    saved<core::DocumentMetadata>(
        app::internal::UpdateDocumentRequest{
            record.id, {"saved", "accepted body", {}}, modified, base_revision(record.id), true},
        owner);
    saved_after_disconnect = true;
    return ipc::Message{ipc::MessageKind::Response, {}};
  });
  first.reset(); // Simulate worker exit; the accepted action still owns the session.
  release.set_value();
  coordinator.drain();
  ASSERT_TRUE(other_failure);
  EXPECT_EQ(other_failure->reason, app::ErrorReason::LockConflict);
  EXPECT_TRUE(saved_after_disconnect);
  acquire(record.id, second); // Accepted work settled; stale ownership is gone.
}

TEST_F(MutationInstructions,
       InvalidFieldsAreRejectedBeforePublicationAndSessionFinalizationBlocksWrites) {
  auto bad = failed(app::internal::CreateDocumentRequest{
      {std::string(1, char(0xff)), "body", {}}, time, modified, {}});
  EXPECT_EQ(bad.status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_EQ(bad.error.reason, app::ErrorReason::InvalidMutation);
  EXPECT_FALSE(catalog.read_view().contains_entry(bad.evidence.entry_id));
  EXPECT_FALSE(fs::exists(paths.normal_root / "documents"));
  auto record = document();
  acquire(record.id);
  ASSERT_TRUE(std::holds_alternative<storage::SaveOutcome>(coordinator.finish_session()));
  auto late = failed(app::internal::UpdateDocumentRequest{
      record.id, {"late", "must not publish", {}}, modified, base_revision(record.id), true});
  EXPECT_EQ(late.status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_EQ(late.error.reason, app::ErrorReason::MetadataUnavailable);
  EXPECT_FALSE(fs::exists(paths.application.state / "session.marker"));
}

TEST_F(MutationInstructions, DurableWriteWithCleanupFailureIsAppliedAndKeepsMarker) {
  storage::internal::repository_test_hooks.write =
      [](const fs::path& path, std::string_view bytes,
         bool) -> storage::StorageResult<std::monostate> {
    auto written = folio::persistence::create_file_atomic(path, bytes);
    if (auto* failure = std::get_if<folio::persistence::FileError>(&written)) return *failure;
    return folio::persistence::FileError{folio::persistence::FileErrorCode::DurabilityFailure,
                                         path,
                                         "injected cleanup failure",
                                         {},
                                         true,
                                         true};
  };
  auto failure = failed(
      app::internal::CreateDocumentRequest{{"title", "durable body", {}}, time, modified, {}});
  EXPECT_EQ(failure.status, app::AuthoritativeChangeStatus::Applied);
  EXPECT_EQ(failure.evidence.steps[0].observation, app::StepObservation::DurabilityConfirmed);
  EXPECT_EQ(coordinator.status(), storage::CatalogStatus::Inconsistent);
  EXPECT_TRUE(fs::exists(paths.application.state / "session.marker"));
}

TEST_F(MutationInstructions, IpcDisconnectPreservesQueuedOwnerUpdateAndExcludesCompetingEditor) {
  using Clock = std::chrono::steady_clock;
  using namespace std::chrono_literals;
  auto record = document();
  paths.application.runtime = base / "runtime";
  auto ownership_result = ipc::RepositoryOwnership::acquire(paths);
  ASSERT_TRUE(std::holds_alternative<ipc::RepositoryOwnership>(ownership_result));
  auto ownership = std::get<ipc::RepositoryOwnership>(std::move(ownership_result));
  const auto blocked_id = core::Id::generate();
  std::promise<void> entered, release;
  auto gate = release.get_future().share();
  std::stop_source shutdown;
  bool released = false;
  std::exception_ptr server_exception;
  ipc::FatalErrorReporter fatal_errors;
  ipc::RuntimeLimits limits{std::get<folio::config::EffectiveConfig>(
      folio::config::configuration_defaults(paths.application))};
  ipc::TestAccessInstructions access{catalog, repository, coordinator};
  auto base_contracts =
      ipc::make_instruction_contracts(mutations.edit_locks, repository, coordinator);
  auto blocked_contracts = std::make_shared<ipc::InstructionContracts>(*base_contracts);
  folio::application::internal::HandlerTestAccess::execute(*blocked_contracts) =
      [base_contracts, &entered, gate, blocked_id](const ipc::Command& command,
                                                   const ipc::ExecutionContext& context,
                                                   ipc::AuthoritativeEffect* effect) {
        if (const auto* load = std::get_if<ipc::LoadDocumentRequest>(&command);
            load && load->id == blocked_id) {
          entered.set_value();
          gate.wait();
        }
        return folio::application::internal::HandlerTestAccess::execute(*base_contracts)(
            command, context, effect);
      };
  auto command_factory = [](ipc::CommandSubmission submission) {
    return ipc::make_command(std::move(submission));
  };
  ipc::TestRequestCoordinator request_coordinator(
      limits.requests, limits.access_workers,
      [&](std::exception_ptr error) { fatal_errors.report(error); },
      [&](ipc::RequestPurpose purpose) {
        return purpose != ipc::RequestPurpose::Mutation ||
               coordinator.status() == storage::CatalogStatus::Ready;
      },
      command_factory, blocked_contracts);
  ipc::IpcServer server(request_coordinator, fatal_errors, ownership, "", limits);
  std::thread thread([&] {
    try {
      auto result = server.run(shutdown.get_token());
      EXPECT_TRUE(std::holds_alternative<std::monostate>(result));
      server.stop_admission();
      request_coordinator.drain();
      server.wait_for_responses();
      server.close_connections();
    } catch (...) {
      server_exception = std::current_exception();
    }
  });
  struct Cleanup {
    std::function<void()> action;
    ~Cleanup() { action(); }
  } cleanup{[&] {
    if (!released) release.set_value();
    shutdown.request_stop();
    if (thread.joinable()) thread.join();
    EXPECT_FALSE(server_exception);
  }};
  const auto settings = std::get<ipc::ConnectionSettings>(ipc::connection_settings(paths));
  auto receive = [&](ipc::IpcStream& stream) {
    ipc::MessageTransport transport;
    auto message = ipc::receive_message(stream, transport, Clock::now() + 3s);
    if (auto* result = std::get_if<ipc::Message>(&message)) return std::move(*result);
    throw std::runtime_error("Missing test response");
  };
  auto send = [&](ipc::IpcStream& stream, const ipc::OperationRequest& request) {
    auto bytes = std::get<std::string>(ipc::codec::encode<ipc::OperationRequest>(request));
    EXPECT_TRUE(std::holds_alternative<std::monostate>(ipc::send_message(
        stream, {ipc::MessageKind::Request, ipc::payload_bytes(bytes)}, Clock::now() + 3s)));
  };
  std::vector<std::unique_ptr<folio::test::PushPeer>> push_receivers;
  auto connect = [&] {
    auto stream = std::get<ipc::IpcStream>(ipc::IpcStream::connect(settings.endpoint));
    auto hello = ipc::exchange_message(
        stream,
        {ipc::MessageKind::Hello, ipc::payload_bytes(std::get<std::string>(
                                      ipc::codec::encode(ipc::HelloPayload{ipc::RequestHello{}})))},
        Clock::now() + 3s);
    EXPECT_EQ(std::get<ipc::Message>(hello).kind, ipc::MessageKind::Ready);
    push_receivers.push_back(folio::test::pair_push(settings, std::get<ipc::Message>(hello)));
    return stream;
  };
  auto owner = connect(), blocker = connect(), competitor = connect();
  send(owner, ipc::AcquireEditRequest{record.id});
  EXPECT_EQ(receive(owner).kind, ipc::MessageKind::Accepted);
  EXPECT_TRUE(std::holds_alternative<std::monostate>(std::get<ipc::OperationResponse>(
      ipc::codec::decode<ipc::OperationResponse>(ipc::payload_text(receive(owner).payload)))));
  send(blocker, ipc::LoadDocumentRequest{blocked_id});
  EXPECT_EQ(receive(blocker).kind, ipc::MessageKind::Accepted);
  ASSERT_EQ(entered.get_future().wait_for(3s), std::future_status::ready);
  // A competing Editor cannot bypass the ownership retained by an accepted Save.
  send(competitor, ipc::AcquireEditRequest{record.id});
  EXPECT_EQ(receive(competitor).kind, ipc::MessageKind::Accepted);
  send(owner,
       ipc::MutationRequest{app::MutationId::generate(),
                            app::internal::UpdateDocumentRequest{record.id,
                                                                 {"saved", "after disconnect", {}},
                                                                 modified,
                                                                 base_revision(record.id),
                                                                 true}});
  EXPECT_EQ(receive(owner).kind, ipc::MessageKind::Accepted);
  owner = ipc::IpcStream{};
  release.set_value();
  released = true;
  EXPECT_EQ(receive(blocker).kind, ipc::MessageKind::Response);
  const auto conflict = std::get<ipc::OperationResponse>(
      ipc::codec::decode<ipc::OperationResponse>(ipc::payload_text(receive(competitor).payload)));
  EXPECT_EQ(std::get<app::ApplicationError>(conflict).reason, app::ErrorReason::LockConflict);
  send(competitor, ipc::LoadDocumentRequest{record.id});
  EXPECT_EQ(receive(competitor).kind, ipc::MessageKind::Accepted);
  const auto loaded = std::get<app::Annotated<core::Document::Snapshot>>(
      std::get<ipc::OperationResponse>(ipc::codec::decode<ipc::OperationResponse>(
          ipc::payload_text(receive(competitor).payload))));
  EXPECT_EQ(loaded.value.content, "after disconnect");
  send(competitor, ipc::AcquireEditRequest{record.id});
  EXPECT_EQ(receive(competitor).kind, ipc::MessageKind::Accepted);
  EXPECT_TRUE(std::holds_alternative<std::monostate>(std::get<ipc::OperationResponse>(
      ipc::codec::decode<ipc::OperationResponse>(ipc::payload_text(receive(competitor).payload)))));
}

TEST_F(MutationInstructions, LogAndTodoFullEditableFieldsReplaceOnlyTheirSupportedState) {
  auto log = saved<core::LogMetadata>(app::internal::CreateLogRequest{
      {"Log", "old", {std::chrono::year{2027} / 1 / 15, "UTC", {}}, {{"old"}}}, time, time});
  acquire(log.id);
  const core::DateContext new_date{std::chrono::year{2027} / 2 / 3, "Asia/Shanghai",
                                   "date context"};
  auto updated_log = saved<core::LogMetadata>(app::internal::UpdateLogRequest{
      log.id, {"New log", "new body", new_date, {}}, modified, base_revision(log.id), true});
  EXPECT_EQ(updated_log.log_date.date, new_date.date);
  EXPECT_TRUE(updated_log.tags.empty());
  const auto log_locator =
      std::get<storage::LogMetadata>(*catalog.read_view().find_record(log.id)).relative_path;
  const auto log_state = std::get<core::Log::Snapshot>(repository.load_log(log.id, log_locator));
  EXPECT_EQ(log_state.content, "new body");
  EXPECT_EQ(log_state.common.created.timestamp, time.timestamp);
  auto todo =
      saved<core::TodoMetadata>(app::internal::CreateTodoRequest{{"Task",
                                                                  "old notes",
                                                                  core::TodoStatus::Pending,
                                                                  core::TodoPriority::High,
                                                                  {},
                                                                  {{"old checkbox", false}}},
                                                                 time,
                                                                 time,
                                                                 {}});
  acquire(todo.id);
  const core::DueDate due = new_date;
  auto updated =
      saved<core::TodoMetadata>(app::internal::UpdateTodoRequest{todo.id,
                                                                 {"New task",
                                                                  "new notes",
                                                                  core::TodoStatus::Completed,
                                                                  core::TodoPriority::Low,
                                                                  due,
                                                                  {{"new checkbox", true}}},
                                                                 modified,
                                                                 base_revision(todo.id),
                                                                 true});
  EXPECT_EQ(updated.status, core::TodoStatus::Completed);
  EXPECT_EQ(updated.priority, core::TodoPriority::Low);
  EXPECT_TRUE(updated.due_date);
  const auto todo_locator =
      std::get<storage::TodoMetadata>(*catalog.read_view().find_record(todo.id)).relative_path;
  const auto todo_state =
      std::get<core::Todo::Snapshot>(repository.load_todo(todo.id, todo_locator));
  EXPECT_EQ(todo_state.notes, "new notes");
  ASSERT_EQ(todo_state.checkboxes.size(), 1u);
  EXPECT_EQ(todo_state.checkboxes[0].content, "new checkbox");
  EXPECT_TRUE(todo_state.checkboxes[0].completed);
  EXPECT_EQ(todo_state.common.modified.location, modified.location);
}

TEST_F(MutationInstructions, AuthoritativeMetadataDisagreementRejectsWithoutImplicitRepair) {
  auto record = document();
  acquire(record.id);
  const auto located =
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id));
  auto external = std::get<core::Document::Snapshot>(
      repository.load_document(record.id, located.relative_path));
  external.common.title = "externally changed";
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      repository.update_document(external, located.relative_path)));
  auto failure = failed(app::internal::UpdateDocumentRequest{
      record.id, {"edit", "body", {}}, modified, base_revision(record.id), true});
  EXPECT_EQ(failure.status, app::AuthoritativeChangeStatus::NotApplied);
  EXPECT_EQ(failure.error.reason, app::ErrorReason::RevisionConflict);
  EXPECT_EQ(std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id))
                .metadata.title,
            record.title);
  EXPECT_EQ(
      std::get<core::Document::Snapshot>(repository.load_document(record.id, located.relative_path))
          .common.title,
      external.common.title);
  EXPECT_EQ(coordinator.read_state().status, storage::CatalogStatus::Ready);
}

TEST_F(MutationInstructions, UnifiedMoveResolvesTypeAndRejectsIncompatibleTargets) {
  auto record = document();
  auto folder = directory();
  auto wrong = directory(core::DirectoryKind::Todo);
  auto rejected = failed(ipc::MoveRecordRequest{record.id, wrong.id, modified});
  EXPECT_EQ(rejected.status, app::AuthoritativeChangeStatus::NotApplied);
  auto wire = ipc::OperationRequest{ipc::MutationRequest{
      app::MutationId::generate(), ipc::MoveRecordRequest{record.id, folder.id, modified}}};
  EXPECT_TRUE(ipc::codec::fits_message(wire));
  auto moved = call(ipc::MoveRecordRequest{record.id, folder.id, modified});
#ifndef _WIN32
  ASSERT_TRUE(std::holds_alternative<ipc::MutationValue>(moved.result));
#endif
  EXPECT_EQ(std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id))
                .metadata.directory_id,
            folder.id);
  auto denied = failed(ipc::MoveRecordRequest{folder.id, {}, modified});
  EXPECT_EQ(denied.error.reason, app::ErrorReason::WrongRecordType);
  EXPECT_EQ(denied.status, app::AuthoritativeChangeStatus::NotApplied);
}

TEST_F(MutationInstructions, DirectPersistenceCannotOmitRevisionOrOwnershipValidation) {
  auto record = document();
  const auto before = base_revision(record.id);
  const auto locator =
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id))
          .relative_path;
  const auto original =
      std::get<std::string>(folio::io::read_file(paths.normal_root / locator, 1024 * 1024));
  for (int scenario = 0; scenario != 5; ++scenario) {
    SCOPED_TRACE(scenario);
    const auto child = core::Id::generate();
    std::string candidate =
        scenario == 0   ? "new body"
        : scenario == 1 ? "[Child](folio://document/?id=" + child.to_string() + "&rel=owned)"
        : scenario == 2 ? "[Child](folio://document/?id=bad&rel=owned)"
                        : "new body";
    if (scenario == 4) candidate = "[Event](folio://event/?id=" + child.to_string() + "&rel=owned)";
    auto expected = scenario == 0 ? std::optional<app::Revision>{} : before;
    if (scenario == 3) expected = app::entry_revision("document", "stale");
    auto outcome = raw_persist(ipc::UpdateDocumentRequest{
        record.id, {"replacement", candidate, {}}, modified, expected, false});
    ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(outcome.result));
    EXPECT_EQ(std::get<app::ApplicationError>(outcome.result).reason,
              (scenario == 1 || scenario == 4) ? app::ErrorReason::UnsupportedCreationIntent
              : scenario == 2                  ? app::ErrorReason::OwnershipInvalid
                                               : app::ErrorReason::RevisionConflict);
    ASSERT_TRUE(outcome.effect);
    EXPECT_EQ(outcome.effect->status, app::AuthoritativeChangeStatus::NotApplied);
    EXPECT_EQ(std::get<std::string>(folio::io::read_file(paths.normal_root / locator, 1024 * 1024)),
              original);
    EXPECT_FALSE(catalog.read_view().contains_entry(child));
  }
}

TEST_F(MutationInstructions, DirectCreateCannotBypassUnsupportedOwnershipResolution) {
  const auto allocated = core::Id::generate(), child = core::Id::generate();
  for (const auto* type : {"todo", "event", "habit"}) {
    SCOPED_TRACE(type);
    ipc::CreateDocumentRequest request{
        {"new",
         "[Child](folio://" + std::string{type} + "/?id=" + child.to_string() + "&rel=owned)",
         {}},
        time,
        modified,
        {}};
    auto outcome = raw_persist(request, allocated);
    ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(outcome.result));
    EXPECT_EQ(std::get<app::ApplicationError>(outcome.result).reason,
              app::ErrorReason::UnsupportedCreationIntent);
    auto managed = failed(request);
    EXPECT_EQ(managed.error.reason, app::ErrorReason::UnsupportedCreationIntent);
    EXPECT_EQ(managed.status, app::AuthoritativeChangeStatus::NotApplied);
    EXPECT_FALSE(catalog.read_view().contains_entry(allocated));
    EXPECT_FALSE(catalog.read_view().contains_entry(child));
    EXPECT_FALSE(fs::exists(paths.normal_root / "documents" / (allocated.to_string() + ".md")));
  }
}

TEST_F(MutationInstructions, ProtectedSaveResolvesEstablishedConflictMissingAndAmbiguousStates) {
  auto owner = document();
  auto child = saved<core::TodoMetadata>(ipc::CreateTodoRequest{
      {"Child", "notes", core::TodoStatus::Pending, core::TodoPriority::None, {}, {}},
      time,
      modified,
      {}});
  const auto owner_path =
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(owner.id)).relative_path;
  const auto child_path =
      std::get<storage::TodoMetadata>(*catalog.read_view().find_record(child.id)).relative_path;
  auto owner_state =
      std::get<core::Document::Snapshot>(repository.load_document(owner.id, owner_path));
  auto child_state = std::get<core::Todo::Snapshot>(repository.load_todo(child.id, child_path));
  const std::string declaration =
      "[Child](folio://todo/?id=" + child.id.to_string() + "&rel=owned)";
  owner_state.content = declaration;
  child_state.common.root_owned = false;
  ASSERT_TRUE(
      std::holds_alternative<std::monostate>(repository.update_document(owner_state, owner_path)));
  ASSERT_TRUE(
      std::holds_alternative<std::monostate>(repository.update_todo(child_state, child_path)));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      ipc::HandlerTestAccess::refresh(coordinator.maintenance(), coordinator, {})));
  app::Revision owner_revision{}, child_revision{};
  (void)repository.load_document(owner.id, owner_path, &owner_revision);
  (void)repository.load_todo(child.id, child_path, &child_revision);
  observed_revisions[owner.id.to_string()] = owner_revision;
  observed_revisions[child.id.to_string()] = child_revision;
  // Owner type differs from the declaration's child type; this must succeed.
  saved<core::TodoMetadata>(ipc::UpdateTodoRequest{
      child.id,
      {"Child", "updated notes", core::TodoStatus::Pending, core::TodoPriority::None, {}, {}},
      modified,
      child_revision,
      false});
  saved<core::DocumentMetadata>(ipc::UpdateDocumentRequest{
      owner.id, {"Document", declaration, {{"tag"}}}, modified, owner_revision, false});
  owner_revision = *base_revision(owner.id);
  const auto before =
      std::get<std::string>(folio::io::read_file(paths.normal_root / owner_path, 1024 * 1024));
  const auto root = document();
  core::Todo external{"External", "notes", time};
  ASSERT_TRUE(std::holds_alternative<std::monostate>(repository.create_todo(external.snapshot())));
  for (int state = 0; state != 5; ++state) {
    SCOPED_TRACE(state);
    std::string candidate = declaration;
    if (state == 0)
      candidate += "\n[Root](folio://document/?id=" + root.id.to_string() + "&rel=owned)";
    if (state == 1)
      candidate += "\n[External](folio://todo/?id=" + external.id().to_string() + "&rel=owned)";
    if (state == 2)
      candidate += "\n[New](folio://todo/?id=" + core::Id::generate().to_string() + "&rel=owned)";
    if (state == 3) candidate = "removed declaration";
    if (state == 4) ASSERT_TRUE(fs::remove(paths.normal_root / child_path));
    auto failure = failed(ipc::UpdateDocumentRequest{
        owner.id, {"replacement", candidate, {}}, modified, owner_revision, false});
    EXPECT_EQ(failure.error.reason, state == 2 ? app::ErrorReason::UnsupportedCreationIntent
                                               : app::ErrorReason::OwnershipInvalid);
    EXPECT_EQ(failure.status, app::AuthoritativeChangeStatus::NotApplied);
    EXPECT_EQ(
        std::get<std::string>(folio::io::read_file(paths.normal_root / owner_path, 1024 * 1024)),
        before);
  }
}

TEST_F(MutationInstructions,
       DirectPersistenceRevalidatesAuthoritativeOwnerAndActualCandidateResources) {
  auto owner = document(), child = document();
  auto owner_path =
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(owner.id)).relative_path;
  auto child_path =
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(child.id)).relative_path;
  auto parent = std::get<core::Document::Snapshot>(repository.load_document(owner.id, owner_path));
  auto current = std::get<core::Document::Snapshot>(repository.load_document(child.id, child_path));
  parent.content = "[Child](folio://document/?id=" + child.id.to_string() + "&rel=owned)";
  current.common.root_owned = false;
  ASSERT_TRUE(
      std::holds_alternative<std::monostate>(repository.update_document(parent, owner_path)));
  ASSERT_TRUE(
      std::holds_alternative<std::monostate>(repository.update_document(current, child_path)));
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      ipc::HandlerTestAccess::refresh(coordinator.maintenance(), coordinator, {})));
  app::Revision revision{};
  (void)repository.load_document(child.id, child_path, &revision);
  const auto before =
      std::get<std::string>(folio::io::read_file(paths.normal_root / child_path, 1024 * 1024));
  parent.content = "declaration removed externally";
  ASSERT_TRUE(
      std::holds_alternative<std::monostate>(repository.update_document(parent, owner_path)));
  auto outcome = raw_persist(
      ipc::UpdateDocumentRequest{child.id, {"Child", "changed", {}}, modified, revision, false});
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(outcome.result));
  EXPECT_EQ(std::get<app::ApplicationError>(outcome.result).reason,
            app::ErrorReason::OwnershipInvalid);
  EXPECT_EQ(
      std::get<std::string>(folio::io::read_file(paths.normal_root / child_path, 1024 * 1024)),
      before);
}

TEST_F(MutationInstructions, ChangedCandidateCannotReuseWeakerScopeOrAnEarlierRevision) {
  auto record = document();
  ipc::UpdateDocumentRequest update{
      record.id, {"Document", "changed", {{"tag"}}}, modified, base_revision(record.id), false};
  auto first = raw_persist(update);
  ASSERT_TRUE(std::holds_alternative<ipc::NormalMutationResponse>(first.result));
  auto repeated = raw_persist(update);
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(repeated.result));
  EXPECT_EQ(std::get<app::ApplicationError>(repeated.result).reason,
            app::ErrorReason::RevisionConflict);
  const auto locator =
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id))
          .relative_path;
  app::Revision current{};
  (void)repository.load_document(record.id, locator, &current);
  update.expected = current;
  using Outcome = ipc::InstructionResult<ipc::NormalMutationResponse>;
  ipc::CommandBuilder<Outcome> builder;
  auto planned = builder.constant(ipc::PersistMutation{update});
  update.fields.content =
      "[New](folio://document/?id=" + core::Id::generate().to_string() + "&rel=owned)";
  auto actual = builder.constant(ipc::PersistMutation{update});
  auto result = builder.scope_for<ipc::PersistMutation, Outcome>(
      planned, std::nullopt, [&](auto& scope) { return scope.execute(actual); });
  builder.return_value(result);
  ipc::TestRequestCoordinator scheduler(
      1, 1, {}, {}, {},
      ipc::make_instruction_contracts(mutations.edit_locks, repository, coordinator));
  std::optional<Outcome> completed;
  auto ticket = scheduler.submit<Outcome>({}, {ipc::Session{}, app::MutationId::generate(), {}},
                                          builder.finish(), [&](auto completion) {
                                            completed = std::get<Outcome>(completion.business);
                                            return ipc::RequestCoordinator::Result{
                                                ipc::Message{ipc::MessageKind::Response, {}}};
                                          });
  scheduler.drain();
  ASSERT_FALSE(ticket->exception);
  ASSERT_TRUE(completed);
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(completed->result));
  EXPECT_EQ(std::get<app::ApplicationError>(completed->result).reason,
            app::ErrorReason::DependenciesChanged);
  EXPECT_FALSE(completed->effect);
  EXPECT_EQ(
      std::get<core::Document::Snapshot>(repository.load_document(record.id, locator)).content,
      "changed");
}

TEST_F(MutationInstructions, EncodingFailuresRemainFatalWithUnattemptedPersistenceEvidence) {
  auto record = document();
  const auto before = base_revision(record.id);
  const auto locator =
      std::get<storage::DocumentMetadata>(*catalog.read_view().find_record(record.id))
          .relative_path;
  storage::internal::repository_test_hooks.before_encode = [] {
    throw ipc::InvariantError("synthetic encoding defect");
  };
  try {
    (void)raw_persist(ipc::UpdateDocumentRequest{
        record.id, {"Document", "must not save", {}}, modified, before, false});
    FAIL() << "Encoding defect became an operational result";
  } catch (const ipc::InvariantError& defect) {
    ASSERT_TRUE(defect.persistence);
    EXPECT_EQ(defect.persistence->stage, storage::MutationFailureStage::BeforeAuthoritativeChange);
    EXPECT_EQ(defect.persistence->evidence.write, storage::PersistenceObservation::NotAttempted);
  }
  storage::internal::repository_test_hooks = {};
  app::Revision after{};
  (void)repository.load_document(record.id, locator, &after);
  EXPECT_EQ(after, before);
}
