#include "instruction_test_access.hpp"
#include "recovery/system.hpp"
#include "execution/request_coordinator.hpp"
#include "ipc/ipc_server.hpp"
#include "blocking_frontend.hpp"
#include "frontend/connection/connection_session.hpp"
#include "operations/access_instructions.hpp"
#include "operations/write_instructions.hpp"
#include "operations/record_processes.hpp"
#include "storage/normal_repository_test_hooks.hpp"
#include <gtest/gtest.h>
#include <atomic>
#include <future>
#include <fstream>

namespace {
namespace ipc = folio::application::internal;
namespace app = folio::application;
namespace core = folio::core;
namespace storage = core::storage;
namespace fs = std::filesystem;
using namespace std::chrono_literals;
using Lane = ipc::TestRequestCoordinator::Lane;
using Completion = std::shared_ptr<ipc::TestRequestCoordinator::Completion>;

// Release even after an early assertion, before the coordinator is destroyed.
struct Gate {
  std::promise<void> release;
  std::shared_future<void> ready = release.get_future().share();
  bool opened = false;
  void open() {
    if (!opened) {
      opened = true;
      release.set_value();
    }
  }
  ~Gate() { open(); }
};
ipc::TestRequestCoordinator::Result empty_result() {
  return ipc::Message{ipc::MessageKind::Response, {}};
}
bool finished(const Completion& ticket) {
  std::promise<void> ready;
  auto future = ready.get_future();
  std::stop_callback signal(ticket->completed.get_token(), [&] { ready.set_value(); });
  return future.wait_for(2s) == std::future_status::ready;
}

TEST(ConcurrentExecution, SlowMutationDoesNotBlockControlQueryOrUnrelatedLoads) {
  ipc::TestRequestCoordinator coordinator(12, 2);
  Gate hold;
  std::promise<void> writing;
  std::thread::id coordination_thread, writer_thread, query_thread, load_thread;
  const auto caller = std::this_thread::get_id();
  auto mutation = coordinator.admit({Lane::Mutation, "A"}, [&] {
    coordination_thread = std::this_thread::get_id();
    return [&, wait = hold.ready] {
      writer_thread = std::this_thread::get_id();
      writing.set_value();
      wait.wait();
      return empty_result();
    };
  });
  ASSERT_EQ(writing.get_future().wait_for(2s), std::future_status::ready);
  auto control = coordinator.admit({Lane::Control, "A"}, [&] {
    EXPECT_EQ(std::this_thread::get_id(), coordination_thread);
    return [&] {
      EXPECT_EQ(std::this_thread::get_id(), coordination_thread);
      return empty_result();
    };
  });
  auto query = coordinator.admit({Lane::Query, {}}, [&] {
    EXPECT_NE(std::this_thread::get_id(), coordination_thread);
    return [&] {
      query_thread = std::this_thread::get_id();
      return empty_result();
    };
  });
  auto load = coordinator.admit({Lane::Load, "B"}, [&] {
    return [&] {
      load_thread = std::this_thread::get_id();
      return empty_result();
    };
  });
  EXPECT_TRUE(finished(control));
  EXPECT_TRUE(finished(query));
  EXPECT_TRUE(finished(load));
  EXPECT_NE(coordination_thread, caller);
  EXPECT_NE(query_thread, coordination_thread);
  EXPECT_NE(load_thread, coordination_thread);
  EXPECT_NE(writer_thread, coordination_thread);
  EXPECT_NE(query_thread, writer_thread);
  EXPECT_NE(load_thread, writer_thread);
  hold.open();
  coordinator.drain();
  EXPECT_TRUE(finished(mutation));
}

TEST(ConcurrentExecution, WaitingWriterPreventsLaterLoadsFromOvertakingAndCapturesCurrentLocation) {
  ipc::TestRequestCoordinator coordinator(10, 2);
  Gate reading, writing;
  std::promise<void> reader_started, writer_started;
  std::string location = "old";
  std::atomic<bool> later_prepared = false;
  auto first = coordinator.admit({Lane::Load, "A"}, [&] {
    EXPECT_EQ(location, "old");
    return [&, wait = reading.ready] {
      reader_started.set_value();
      wait.wait();
      return empty_result();
    };
  });
  ASSERT_EQ(reader_started.get_future().wait_for(2s), std::future_status::ready);
  auto writer = coordinator.admit({Lane::Mutation, "A"}, [&] {
    return [&, wait = writing.ready] {
      writer_started.set_value();
      wait.wait();
      location = "new";
      return empty_result();
    };
  });
  auto later = coordinator.admit({Lane::Load, "A"}, [&] {
    later_prepared = true;
    EXPECT_EQ(location, "new");
    return [] { return empty_result(); };
  });
  auto other = coordinator.admit({Lane::Load, "B"}, [] { return [] { return empty_result(); }; });
  EXPECT_TRUE(finished(other));
  EXPECT_FALSE(later_prepared.load());
  reading.open();
  ASSERT_EQ(writer_started.get_future().wait_for(2s), std::future_status::ready);
  EXPECT_FALSE(later_prepared.load());
  writing.open();
  coordinator.drain();
  EXPECT_TRUE(finished(first));
  EXPECT_TRUE(finished(writer));
  EXPECT_TRUE(finished(later));
}

TEST(ConcurrentExecution, ConfiguredLoadCapacityIsBoundedWhileQueryAndControlProgress) {
  for (std::size_t workers : {1u, 3u}) {
    ipc::TestRequestCoordinator coordinator(10, workers);
    Gate hold;
    std::atomic<std::size_t> started = 0;
    std::promise<void> full;
    std::vector<Completion> tickets;
    for (std::size_t i = 0; i < workers + 1; ++i) {
      tickets.push_back(coordinator.admit({Lane::Load, std::to_string(i)}, [&] {
        return [&, wait = hold.ready] {
          if (++started == workers) full.set_value();
          wait.wait();
          return empty_result();
        };
      }));
    }
    ASSERT_EQ(full.get_future().wait_for(2s), std::future_status::ready);
    auto control =
        coordinator.admit({Lane::Control, {}}, [] { return [] { return empty_result(); }; });
    EXPECT_TRUE(finished(control));
    EXPECT_EQ(started.load(), workers);
    coordinator.stop_admission();
    EXPECT_FALSE(coordinator.admit([] { return empty_result(); }));
    hold.open();
    coordinator.drain();
    EXPECT_EQ(started.load(), workers + 1);
    for (const auto& ticket : tickets)
      EXPECT_TRUE(finished(ticket));
  }
  EXPECT_THROW(ipc::TestRequestCoordinator(1, 0), std::invalid_argument);
  EXPECT_NO_THROW(ipc::TestRequestCoordinator(1, 17));
}

TEST(ConcurrentExecution, PreparationAndExecutionExceptionsReleaseReservationsAndDrainAllLanes) {
  ipc::TestRequestCoordinator coordinator(8);
  auto bad_prepare =
      coordinator.admit({Lane::Mutation, "A"}, []() -> ipc::TestRequestCoordinator::Action {
        throw std::runtime_error("synthetic preparation failure");
      });
  auto bad_execute = coordinator.admit({Lane::Load, "A"}, [] {
    return []() -> ipc::TestRequestCoordinator::Result {
      throw std::runtime_error("synthetic read failure");
    };
  });
  auto next =
      coordinator.admit({Lane::Mutation, "A"}, [] { return [] { return empty_result(); }; });
  auto query = coordinator.admit({Lane::Query, {}}, [] { return [] { return empty_result(); }; });
  coordinator.drain();
  EXPECT_TRUE(bad_prepare->exception);
  EXPECT_TRUE(bad_execute->exception);
  EXPECT_FALSE(next->exception);
  EXPECT_TRUE(finished(next));
  EXPECT_TRUE(finished(query));
}

TEST(ConcurrentExecution, QueriesAndLoadsShareCapacityAndPrepareOnTheirExecutingWorker) {
  ipc::TestRequestCoordinator coordinator(8, 1);
  Gate hold;
  std::promise<void> entered;
  std::thread::id load_thread;
  std::atomic<bool> query_prepared = false;
  auto load = coordinator.admit({Lane::Load, "A"}, [&] {
    load_thread = std::this_thread::get_id();
    return [&, wait = hold.ready] {
      EXPECT_EQ(std::this_thread::get_id(), load_thread);
      entered.set_value();
      wait.wait();
      return empty_result();
    };
  });
  ASSERT_EQ(entered.get_future().wait_for(2s), std::future_status::ready);
  auto query = coordinator.admit({Lane::Query, {}}, [&] {
    query_prepared = true;
    EXPECT_EQ(std::this_thread::get_id(), load_thread);
    return [&] {
      EXPECT_EQ(std::this_thread::get_id(), load_thread);
      return empty_result();
    };
  });
  auto control =
      coordinator.admit({Lane::Control, {}}, [] { return [] { return empty_result(); }; });
  EXPECT_TRUE(finished(control));
  EXPECT_FALSE(query_prepared.load());
  hold.open();
  coordinator.drain();
  EXPECT_TRUE(finished(load));
  EXPECT_TRUE(finished(query));
  EXPECT_TRUE(query_prepared.load());
}

TEST(ConcurrentExecution, MultipleQueriesRunConcurrentlyInSharedAccessPool) {
  ipc::TestRequestCoordinator coordinator(8, 2);
  Gate hold;
  std::promise<void> first_started, second_started;
  auto first = coordinator.admit({Lane::Query, {}}, [&] {
    return [&, wait = hold.ready] {
      first_started.set_value();
      wait.wait();
      return empty_result();
    };
  });
  ASSERT_EQ(first_started.get_future().wait_for(2s), std::future_status::ready);
  auto second = coordinator.admit({Lane::Query, {}}, [&] {
    return [&, wait = hold.ready] {
      second_started.set_value();
      wait.wait();
      return empty_result();
    };
  });
  EXPECT_EQ(second_started.get_future().wait_for(2s), std::future_status::ready);
  hold.open();
  coordinator.drain();
  EXPECT_TRUE(finished(first));
  EXPECT_TRUE(finished(second));
}

class ConcurrentOperations : public testing::Test {
protected:
  fs::path base = fs::weakly_canonical(fs::temp_directory_path()) /
                  ("fconc-" + core::Id::generate().to_string().substr(0, 8));
  storage::StoragePaths paths{base / "normal",
                              base / "vault",
                              {base / "config", base / "data", base / "state", base / "cache",
                               base / "logs", base / "runtime"}};
  std::unique_ptr<folio::recovery::RecoverySystem> recovery_system;
  storage::MetadataCatalog catalog;
  storage::NormalRepository repository{paths.normal_root};
  storage::CatalogCoordinator catalog_coordinator{paths, catalog};
  ipc::TestAccessInstructions access{catalog, repository, catalog_coordinator};
  ipc::TestMutationInstructions mutations{catalog, repository, catalog_coordinator};
  ipc::Session owner = std::make_shared<ipc::ConnectionSession>();
  ipc::Session other = std::make_shared<ipc::ConnectionSession>();
  core::TimestampContext time{core::Timestamp{std::chrono::seconds{1800000000}}, "UTC", {}};
  core::Document::Snapshot document = core::Document{"original", "body", time}.snapshot();
  std::optional<app::Revision> initial_revision;
  void SetUp() override {
    fs::create_directories(paths.normal_root);
#ifndef _WIN32
    auto acquired = folio::recovery::RecoverySystem::initialize(paths);
    ASSERT_TRUE(std::holds_alternative<std::unique_ptr<folio::recovery::RecoverySystem>>(acquired));
    recovery_system =
        std::get<std::unique_ptr<folio::recovery::RecoverySystem>>(std::move(acquired));
#endif
    ASSERT_TRUE(
        std::holds_alternative<storage::InitializationOutcome>(catalog_coordinator.initialize()));
    ASSERT_TRUE(std::holds_alternative<std::monostate>(
        repository.create_document(document, catalog_coordinator.document_creation_callback(),
                                   catalog_coordinator.creation_check())));
    auto loaded = access.handle(ipc::LoadDocumentRequest{document.common.id});
    ASSERT_TRUE(std::holds_alternative<app::Annotated<core::Document::Snapshot>>(loaded));
    initial_revision = std::get<app::Annotated<core::Document::Snapshot>>(loaded).revision;
  }
  void TearDown() override {
    if (recovery_system) {
      EXPECT_TRUE(std::holds_alternative<std::monostate>(recovery_system->finalize()));
      recovery_system.reset();
    }
    std::error_code ignored;
    fs::remove_all(base, ignored);
  }
  ipc::OperationResponse mutate(ipc::MutationPayload payload) {
    return mutations.handle(ipc::MutationRequest{app::MutationId::generate(), std::move(payload)},
                            owner);
  }
  Completion submit(ipc::TestRequestCoordinator& coordinator, ipc::OperationRequest request,
                    ipc::OperationResponse& result, ipc::Session session = {}) {
    auto plan = ipc::TestRequestCoordinator::plan(request);
    return coordinator.admit(
        plan,
        [&, request = std::move(request),
         session = session ? session : owner]() mutable -> ipc::RequestCoordinator::Action {
          if (std::holds_alternative<ipc::MutationRequest>(request) ||
              std::holds_alternative<ipc::AcquireEditRequest>(request) ||
              std::holds_alternative<ipc::ReleaseEditRequest>(request)) {
            auto run = mutations.prepare(std::move(request), session);
            return [&, run = std::move(run)] {
              result = run();
              return empty_result();
            };
          }
          auto run = access.prepare(std::move(request));
          return [&, run = std::move(run)] {
            result = run();
            return empty_result();
          };
        });
  }

  Completion submit_command(ipc::TestRequestCoordinator& coordinator, ipc::OperationRequest request,
                            ipc::OperationResponse& result, ipc::Session session = {}) {
    const auto plan = ipc::TestRequestCoordinator::plan(request);
    auto submission =
        ipc::command_submission(std::move(request), session ? std::move(session) : owner);
    auto context = submission.context;
    auto program = ipc::make_command(std::move(submission));
    return coordinator.submit<ipc::OperationResponse>(
        plan, std::move(context), std::move(program),
        [&result](ipc::ProcessCompletion<ipc::OperationResponse> completion) {
          if (auto* error = std::get_if<app::ApplicationError>(&completion.business))
            result = ipc::OperationResponse{std::move(*error)};
          else
            result = std::get<ipc::OperationResponse>(std::move(completion.business));
          return empty_result();
        });
  }
};

TEST_F(ConcurrentOperations, PreparedQueryUsesOneOldViewWhileNewQuerySeesPublishedUpdate) {
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      mutations.handle(ipc::AcquireEditRequest{document.common.id}, owner)));
  ipc::TestRequestCoordinator coordinator(8);
  Gate hold;
  std::promise<void> captured;
  ipc::OperationResponse old_result, changed, fresh;
  auto old = coordinator.admit({Lane::Query, {}}, [&] {
    auto query = access.prepare(ipc::BrowseRequest{core::RecordType::Document, {}});
    captured.set_value();
    return [&, query = std::move(query), wait = hold.ready] {
      wait.wait();
      old_result = query();
      return empty_result();
    };
  });
  ASSERT_EQ(captured.get_future().wait_for(2s), std::future_status::ready);
  auto update = submit(
      coordinator,
      ipc::MutationRequest{
          app::MutationId::generate(),
          ipc::UpdateDocumentRequest{
              document.common.id, {"changed", "new body", {}}, time, initial_revision, true}},
      changed);
  ASSERT_TRUE(finished(update));
  auto response = std::get<ipc::NormalMutationResponse>(changed);
  EXPECT_TRUE(std::holds_alternative<ipc::MutationValue>(response.result));
  hold.open();
  ASSERT_TRUE(finished(old));
  auto next = submit(coordinator, ipc::BrowseRequest{core::RecordType::Document, {}}, fresh);
  EXPECT_TRUE(finished(next));
  coordinator.drain();
  EXPECT_EQ(std::get<core::DocumentMetadata>(
                std::get<app::Annotated<app::BrowseResult>>(old_result).value.records.at(0))
                .title,
            "original");
  EXPECT_EQ(std::get<core::DocumentMetadata>(
                std::get<app::Annotated<app::BrowseResult>>(fresh).value.records.at(0))
                .title,
            "changed");
}

TEST_F(ConcurrentOperations, LoadMoveLoadUsesFreshLocatorWithoutDiscoveryOrBusy) {
  auto created = std::get<ipc::NormalMutationResponse>(
      mutate(ipc::CreateDirectoryRequest{core::DirectoryKind::Document, "destination"}));
  auto directory = std::get<core::DirectoryMetadata>(std::get<ipc::MutationValue>(created.result));
  Gate hold;
  std::promise<void> loaded;
  auto base_contracts =
      ipc::make_instruction_contracts(mutations.edit_locks, repository, catalog_coordinator);
  auto held_contracts = std::make_shared<ipc::InstructionContracts>(*base_contracts);
  std::atomic<bool> first_load = true;
  folio::application::internal::HandlerTestAccess::execute(
      *held_contracts) = [base_contracts, &loaded, wait = hold.ready,
                          first_load = &first_load](const ipc::Command& command,
                                                    const ipc::ExecutionContext& context,
                                                    ipc::AuthoritativeEffect* effect) mutable {
    if (std::holds_alternative<ipc::LoadDocumentRequest>(command) && first_load->exchange(false)) {
      loaded.set_value();
      wait.wait();
    }
    return folio::application::internal::HandlerTestAccess::execute(*base_contracts)(
        command, context, effect);
  };
  ipc::TestRequestCoordinator coordinator(
      8, 4, {}, {},
      [](ipc::CommandSubmission submission) { return ipc::make_command(std::move(submission)); },
      held_contracts);
  ipc::OperationResponse before, moved, after;
  auto first = submit_command(coordinator, ipc::LoadDocumentRequest{document.common.id}, before);
  ASSERT_EQ(loaded.get_future().wait_for(2s), std::future_status::ready);
  std::atomic<bool> move_completed = false;
  std::atomic<bool> load_started_before_move_completion = false;
  ipc::OperationRequest move_request =
      ipc::MutationRequest{app::MutationId::generate(),
                           ipc::MoveDocumentRequest{document.common.id, directory.id, time}};
  auto move_plan = ipc::TestRequestCoordinator::plan(move_request);
  ASSERT_EQ(move_plan.conflict_intent.size(), 1u);
  EXPECT_EQ(move_plan.conflict_intent[0].key.identity, document.common.id.to_string());
  EXPECT_EQ(move_plan.conflict_intent[0].access, ipc::ResourceAccess::Write);
  auto move_submission = ipc::command_submission(std::move(move_request), owner);
  auto move_context = move_submission.context;
  auto move_program = ipc::make_command(std::move(move_submission));
  auto move = coordinator.submit<ipc::OperationResponse>(
      std::move(move_plan), std::move(move_context), std::move(move_program),
      [&](ipc::ProcessCompletion<ipc::OperationResponse> completion) {
        if (auto* error = std::get_if<app::ApplicationError>(&completion.business))
          moved = ipc::OperationResponse{std::move(*error)};
        else
          moved = std::get<ipc::OperationResponse>(std::move(completion.business));
        move_completed = true;
        return empty_result();
      });
  ipc::OperationRequest last_request = ipc::LoadDocumentRequest{document.common.id};
  auto last_plan = ipc::TestRequestCoordinator::plan(last_request);
  ASSERT_EQ(last_plan.conflict_intent.size(), 1u);
  EXPECT_EQ(last_plan.conflict_intent[0].key.identity, document.common.id.to_string());
  auto last_submission = ipc::command_submission(std::move(last_request), owner);
  auto last_context = last_submission.context;
  auto last_program = ipc::make_command(std::move(last_submission));
  auto last = coordinator.submit<ipc::OperationResponse>(
      std::move(last_plan), std::move(last_context), std::move(last_program),
      [&](ipc::ProcessCompletion<ipc::OperationResponse> completion) {
        load_started_before_move_completion = !move_completed.load();
        if (auto* error = std::get_if<app::ApplicationError>(&completion.business))
          after = ipc::OperationResponse{std::move(*error)};
        else
          after = std::get<ipc::OperationResponse>(std::move(completion.business));
        return empty_result();
      });
  hold.open();
  coordinator.drain();
  EXPECT_TRUE(finished(first));
  EXPECT_TRUE(finished(move));
  EXPECT_TRUE(finished(last));
  EXPECT_FALSE(load_started_before_move_completion);
  if (const auto* error = std::get_if<app::ApplicationError>(&moved))
    ADD_FAILURE() << "Move failed: " << static_cast<int>(error->reason) << " " << error->message;
  else
    ASSERT_TRUE(std::holds_alternative<ipc::NormalMutationResponse>(moved));
  if (auto* response = std::get_if<ipc::NormalMutationResponse>(&moved)) {
    if (auto* failure = std::get_if<app::MutationFailure>(&response->result))
      ADD_FAILURE() << "Move mutation failed: " << static_cast<int>(failure->error.reason)
                    << " status=" << static_cast<int>(failure->status) << " "
                    << failure->error.message;
    else if (auto* value = std::get_if<ipc::MutationValue>(&response->result))
      ASSERT_EQ(std::get<core::DocumentMetadata>(*value).directory_id, directory.id);
  }
  EXPECT_FALSE(
      std::get<folio::application::Annotated<core::Document::Snapshot>>(before).value.directory_id);
  EXPECT_EQ(
      std::get<folio::application::Annotated<core::Document::Snapshot>>(after).value.directory_id,
      directory.id);
  EXPECT_EQ(std::get<folio::application::Annotated<core::Document::Snapshot>>(after).value.content,
            document.content);
}

TEST_F(ConcurrentOperations, EditingOwnershipIsIndependentOfAnActiveMutationReservation) {
  ipc::TestRequestCoordinator coordinator(8);
  Gate hold;
  std::promise<void> protected_entry;
  ipc::OperationResponse mutated, acquisition;
  auto work = coordinator.admit({Lane::Mutation, document.common.id.to_string()}, [&] {
    auto run = mutations.prepare(
        ipc::MutationRequest{app::MutationId::generate(),
                             ipc::MoveDocumentRequest{document.common.id, {}, time}},
        owner);
    protected_entry.set_value();
    return [&, run = std::move(run), wait = hold.ready] {
      wait.wait();
      mutated = run();
      return empty_result();
    };
  });
  ASSERT_EQ(protected_entry.get_future().wait_for(2s), std::future_status::ready);
  auto acquire =
      submit(coordinator, ipc::AcquireEditRequest{document.common.id}, acquisition, other);
  ASSERT_TRUE(finished(acquire));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(acquisition));
  hold.open();
  EXPECT_TRUE(finished(work));
  auto retry = submit(coordinator, ipc::AcquireEditRequest{document.common.id}, acquisition, other);
  EXPECT_TRUE(finished(retry));
  coordinator.drain();
  EXPECT_TRUE(std::holds_alternative<std::monostate>(acquisition));
}

TEST_F(ConcurrentOperations,
       PublicationFailureLeavesOldViewWithInconsistentStatusAndNoFalseSuccess) {
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      mutations.handle(ipc::AcquireEditRequest{document.common.id}, owner)));
  const auto old = catalog_coordinator.read_state().view;
  auto contracts =
      ipc::make_instruction_contracts(mutations.edit_locks, repository, catalog_coordinator);
  ipc::TestRequestCoordinator coordinator(
      8, 2, {}, {},
      [](ipc::CommandSubmission submission) { return ipc::make_command(std::move(submission)); },
      contracts);
  ipc::OperationResponse failed;
  storage::internal::repository_test_hooks.before_projection = [] {
    throw std::runtime_error("synthetic projection failure");
  };
  struct Reset {
    ~Reset() { storage::internal::repository_test_hooks = {}; }
  } reset;
  auto update = submit_command(
      coordinator,
      ipc::MutationRequest{
          app::MutationId::generate(),
          ipc::UpdateDocumentRequest{
              document.common.id, {"changed", "body", {}}, time, initial_revision, true}},
      failed);
  ASSERT_TRUE(finished(update));
  EXPECT_TRUE(update->exception);
  ASSERT_TRUE(update->effects);
  ASSERT_EQ(update->effects->size(), 1u);
  EXPECT_EQ(update->effects->front().status, app::AuthoritativeChangeStatus::Applied);
  coordinator.drain();
  EXPECT_EQ(catalog_coordinator.read_state().status, storage::CatalogStatus::Inconsistent);
  EXPECT_EQ(catalog_coordinator.read_state().view.query().size(), old.query().size());
  EXPECT_EQ(
      std::get<storage::DocumentMetadata>(*old.find_record(document.common.id)).metadata.title,
      "original");
}

TEST_F(ConcurrentOperations, IpcControlBrowseAndUnrelatedLoadProgressWhileAcceptedMutationRuns) {
  auto ownership_result = ipc::RepositoryOwnership::acquire(paths);
  ASSERT_TRUE(std::holds_alternative<ipc::RepositoryOwnership>(ownership_result));
  auto ownership = std::get<ipc::RepositoryOwnership>(std::move(ownership_result));
  Gate hold;
  std::promise<void> entered;
  std::stop_source shutdown;
  std::exception_ptr error;
  ipc::FatalErrorReporter fatal_errors;
  ipc::RuntimeLimits limits{std::get<folio::config::EffectiveConfig>(
      folio::config::configuration_defaults(paths.application))};
  auto base_contracts =
      ipc::make_instruction_contracts(mutations.edit_locks, repository, catalog_coordinator);
  auto held_contracts = std::make_shared<ipc::InstructionContracts>(*base_contracts);
  folio::application::internal::HandlerTestAccess::execute(*held_contracts) =
      [base_contracts, &entered, wait = hold.ready](const ipc::Command& command,
                                                    const ipc::ExecutionContext& context,
                                                    ipc::AuthoritativeEffect* effect) {
        if (const auto* persist = std::get_if<ipc::PersistMutation>(&command);
            persist && std::holds_alternative<ipc::UpdateDocumentRequest>(persist->mutation)) {
          entered.set_value();
          wait.wait();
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
               catalog_coordinator.status() == storage::CatalogStatus::Ready;
      },
      command_factory, held_contracts);
  ipc::IpcServer server(request_coordinator, fatal_errors, ownership, "", limits);
  std::thread thread([&] {
    try {
      EXPECT_TRUE(std::holds_alternative<std::monostate>(server.run(shutdown.get_token())));
      server.stop_admission();
      request_coordinator.drain();
      server.wait_for_responses();
      server.close_connections();
    } catch (...) {
      error = std::current_exception();
    }
  });
  struct Cleanup {
    std::function<void()> run;
    ~Cleanup() { run(); }
  } cleanup{[&] {
    hold.open();
    shutdown.request_stop();
    thread.join();
    EXPECT_FALSE(error);
  }};
  const auto settings = std::get<ipc::ConnectionSettings>(ipc::connection_settings(paths));
  auto connect = [&] {
    return std::get<std::unique_ptr<app::ConnectionSession>>(
        app::ConnectionSession::connect(settings));
  };
  auto editing_session = connect(), browsing_session = connect(), loading_session = connect(),
       acquiring_session = connect();
  folio::test::BlockingFrontend editing(editing_session), browsing(browsing_session),
      loading(loading_session), acquiring(acquiring_session);
  ASSERT_TRUE(std::holds_alternative<std::monostate>(editing.acquire_edit(document.common.id)));
  auto loaded_base = editing.load_document(document.common.id);
  ASSERT_TRUE(std::holds_alternative<app::Annotated<core::Document::Snapshot>>(loaded_base));
  const auto base_revision =
      *std::get<app::Annotated<core::Document::Snapshot>>(loaded_base).revision;
  auto save = std::async(std::launch::async, [&] {
    return editing.update(app::MutationId::generate(), document.common.id,
                          app::DocumentEditableFields{"changed", "body", {}}, time, base_revision);
  });
  // Release before the async future's destructor if an assertion exits early.
  Cleanup release_save{[&] { hold.open(); }};
  ASSERT_EQ(entered.get_future().wait_for(2s), std::future_status::ready);
  auto browse = browsing.browse(core::RecordType::Document, {});
  ASSERT_TRUE(std::holds_alternative<app::Annotated<app::BrowseResult>>(browse));
  EXPECT_EQ(std::get<core::DocumentMetadata>(
                std::get<app::Annotated<app::BrowseResult>>(browse).value.records.at(0))
                .title,
            "original");
  auto denied = acquiring.acquire_edit(document.common.id);
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(denied));
  EXPECT_EQ(std::get<app::ApplicationError>(denied).reason, app::ErrorReason::LockConflict);
  auto missing = loading.load_document(core::Id::generate());
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(missing));
  EXPECT_EQ(std::get<app::ApplicationError>(missing).reason, app::ErrorReason::NotFound);
  EXPECT_EQ(save.wait_for(0ms), std::future_status::timeout);
  hold.open();
  auto saved = save.get();
  ASSERT_TRUE(std::holds_alternative<app::MutationResponse<core::DocumentMetadata>>(saved));
  EXPECT_TRUE(std::holds_alternative<core::DocumentMetadata>(
      std::get<app::MutationResponse<core::DocumentMetadata>>(saved).result));
  auto loaded = loading.load_document(document.common.id);
  ASSERT_TRUE(
      std::holds_alternative<folio::application::Annotated<core::Document::Snapshot>>(loaded));
  EXPECT_EQ(
      std::get<folio::application::Annotated<core::Document::Snapshot>>(loaded).value.common.title,
      "changed");
  EXPECT_TRUE(fatal_errors.take_failures().empty());
}

TEST_F(ConcurrentOperations, RepeatedReadStartsObserveAtomicMetadataAndMembershipPublication) {
  auto created = std::get<ipc::NormalMutationResponse>(
      mutate(ipc::CreateDirectoryRequest{core::DirectoryKind::Document, "destination"}));
  auto directory = std::get<core::DirectoryMetadata>(std::get<ipc::MutationValue>(created.result));
  ipc::TestRequestCoordinator execution(
      4, 1, {}, {}, {},
      ipc::make_instruction_contracts(mutations.edit_locks, repository, catalog_coordinator));
  std::promise<void> started;
  auto writer = std::async(std::launch::async, [&] {
    started.set_value();
    for (unsigned i = 0; i < 64; ++i) {
      ipc::OperationResponse response;
      auto ticket = submit_command(
          execution,
          ipc::MutationRequest{
              app::MutationId::generate(),
              ipc::MoveDocumentRequest{document.common.id,
                                       i % 2 ? std::optional<core::Id>{} : directory.id, time}},
          response);
      ASSERT_TRUE(finished(ticket));
      ASSERT_FALSE(ticket->exception);
      auto result = std::get<ipc::NormalMutationResponse>(response);
#ifndef _WIN32
      EXPECT_TRUE(std::holds_alternative<ipc::MutationValue>(result.result));
#endif
    }
  });
  started.get_future().wait();
  for (unsigned i = 0; i < 1000; ++i) {
    auto state = catalog_coordinator.read_state();
    EXPECT_EQ(state.status, storage::CatalogStatus::Ready);
    const auto metadata =
        std::get<storage::DocumentMetadata>(*state.view.find_record(document.common.id)).metadata;
    const auto root = state.view.list_root(core::RecordType::Document);
    const auto members = std::get<std::vector<storage::RecordMetadata>>(
        state.view.list_directory(core::DirectoryKind::Document, directory.id));
    EXPECT_EQ(root.records.size(), metadata.directory_id ? 0u : 1u);
    EXPECT_EQ(members.size(), metadata.directory_id ? 1u : 0u);
  }
  writer.get();
}

TEST_F(ConcurrentOperations, AcceptedQueuedMutationRetainsDisconnectedOwnerUntilExecutionSettles) {
  ASSERT_TRUE(std::holds_alternative<std::monostate>(
      mutations.handle(ipc::AcquireEditRequest{document.common.id}, owner)));
  ipc::TestRequestCoordinator coordinator(8);
  Gate hold;
  std::promise<void> busy;
  auto blocker = coordinator.admit({Lane::Mutation, "unrelated"}, [&] {
    return [&, wait = hold.ready] {
      busy.set_value();
      wait.wait();
      return empty_result();
    };
  });
  ASSERT_EQ(busy.get_future().wait_for(2s), std::future_status::ready);
  ipc::OperationResponse saved, control;
  auto update =
      coordinator.admit({Lane::Mutation, document.common.id.to_string()}, [&, session = owner] {
        auto run = mutations.prepare(
            ipc::MutationRequest{app::MutationId::generate(),
                                 ipc::UpdateDocumentRequest{document.common.id,
                                                            {"saved after disconnect", "body", {}},
                                                            time,
                                                            initial_revision,
                                                            true}},
            session);
        return [&, run = std::move(run)] {
          saved = run();
          return empty_result();
        };
      });
  owner.reset(); // Accepted preparation is now the only owner of this connection session.
  auto denied = submit(coordinator, ipc::AcquireEditRequest{document.common.id}, control, other);
  ASSERT_TRUE(finished(denied));
  EXPECT_EQ(std::get<app::ApplicationError>(control).reason, app::ErrorReason::LockConflict);
  hold.open();
  ASSERT_TRUE(finished(update));
  EXPECT_TRUE(std::holds_alternative<ipc::MutationValue>(
      std::get<ipc::NormalMutationResponse>(saved).result));
  auto acquire = submit(coordinator, ipc::AcquireEditRequest{document.common.id}, control, other);
  EXPECT_TRUE(finished(acquire));
  coordinator.drain();
  EXPECT_TRUE(std::holds_alternative<std::monostate>(control));
  EXPECT_TRUE(finished(blocker));
}

} // namespace

namespace {
TEST(ConcurrentMaintenance, RefreshDefersMutationsAllowsAccessAndSharesRunningResult) {
  ipc::TestRequestCoordinator coordinator(8, 2);
  Gate mutation_gate, refresh_gate;
  std::promise<void> mutation_started, refresh_started;
  std::atomic<int> scans = 0, writes = 0;
  auto mutation = coordinator.admit({Lane::Mutation, "A"}, [&] {
    return [&] {
      mutation_started.set_value();
      mutation_gate.ready.wait();
      return empty_result();
    };
  });
  ASSERT_EQ(mutation_started.get_future().wait_for(2s), std::future_status::ready);
  auto refresh = coordinator.admit({Lane::Maintenance, {}, true, {}, true}, [&] {
    return [&] {
      ++scans;
      refresh_started.set_value();
      refresh_gate.ready.wait();
      return empty_result();
    };
  });
  auto deferred = coordinator.admit({Lane::Mutation, "B"}, [&] {
    return [&] {
      ++writes;
      return empty_result();
    };
  });
  auto read = coordinator.admit({Lane::Query, {}}, [] { return [] { return empty_result(); }; });
  EXPECT_TRUE(finished(read));
  EXPECT_EQ(scans.load(), 0);
  EXPECT_EQ(writes.load(), 0);
  mutation_gate.open();
  ASSERT_EQ(refresh_started.get_future().wait_for(2s), std::future_status::ready);
  auto joined = coordinator.admit({Lane::Maintenance, {}, true, {}, true}, [&] {
    return [&] {
      ++scans;
      return empty_result();
    };
  });
  ASSERT_TRUE(joined);
  auto another_read =
      coordinator.admit({Lane::Load, "A"}, [] { return [] { return empty_result(); }; });
  EXPECT_TRUE(finished(another_read));
  EXPECT_EQ(writes.load(), 0);
  refresh_gate.open();
  coordinator.drain();
  EXPECT_TRUE(finished(refresh));
  EXPECT_TRUE(finished(joined));
  EXPECT_TRUE(finished(deferred));
  EXPECT_EQ(scans.load(), 1);
  EXPECT_EQ(writes.load(), 1);
}
TEST(ConcurrentMaintenance, CheckReservationEndsOnFailureAndDoesNotBlockAccess) {
  ipc::TestRequestCoordinator coordinator(8, 2);
  Gate gate;
  std::promise<void> checking;
  std::atomic<bool> mutated = false;
  auto check = coordinator.admit({Lane::Maintenance, {}}, [&] {
    return [&]() -> ipc::TestRequestCoordinator::Result {
      checking.set_value();
      gate.ready.wait();
      throw std::runtime_error("check failed");
    };
  });
  ASSERT_EQ(checking.get_future().wait_for(2s), std::future_status::ready);
  auto mutation = coordinator.admit({Lane::Mutation, {}}, [&] {
    return [&] {
      mutated = true;
      return empty_result();
    };
  });
  auto query = coordinator.admit({Lane::Query, {}}, [] { return [] { return empty_result(); }; });
  EXPECT_TRUE(finished(query));
  EXPECT_FALSE(mutated.load());
  gate.open();
  coordinator.drain();
  EXPECT_TRUE(finished(check));
  EXPECT_TRUE(finished(mutation));
  EXPECT_TRUE(mutated.load());
  std::lock_guard lock(check->mutex);
  EXPECT_TRUE(check->exception);
}
TEST(ConcurrentMaintenance, CoalescedRequestsCountAgainstAdmissionAndFailureReachesEveryTicket) {
  ipc::TestRequestCoordinator coordinator(2, 1);
  Gate gate;
  std::promise<void> started;
  auto first = coordinator.admit({Lane::Maintenance, {}, true, {}, true}, [&] {
    return [&]() -> ipc::TestRequestCoordinator::Result {
      started.set_value();
      gate.ready.wait();
      throw std::runtime_error("refresh failed");
    };
  });
  ASSERT_EQ(started.get_future().wait_for(2s), std::future_status::ready);
  auto second = coordinator.admit({Lane::Maintenance, {}, true, {}, true},
                                  [] { return [] { return empty_result(); }; });
  ASSERT_TRUE(second);
  EXPECT_FALSE(coordinator.admit({Lane::Maintenance, {}, true, {}, true},
                                 [] { return [] { return empty_result(); }; }));
  coordinator.stop_admission();
  gate.open();
  coordinator.drain();
  for (const auto& ticket : {first, second}) {
    EXPECT_TRUE(finished(ticket));
    std::lock_guard lock(ticket->mutex);
    EXPECT_TRUE(ticket->exception);
    EXPECT_TRUE(std::holds_alternative<ipc::IpcError>(*ticket->result));
  }
}
} // namespace

namespace {
TEST(ConcurrentMaintenance, PendingRefreshPrecedesTheCheckItDefersWithoutPreemptingActiveWriter) {
  ipc::TestRequestCoordinator coordinator(8, 2);
  Gate writer_gate, check_gate;
  std::promise<void> writer_started, check_started;
  std::atomic<bool> refreshed = false;
  coordinator.admit({Lane::Mutation, {}}, [&] {
    return [&] {
      writer_started.set_value();
      writer_gate.ready.wait();
      return empty_result();
    };
  });
  ASSERT_EQ(writer_started.get_future().wait_for(2s), std::future_status::ready);
  auto check = coordinator.admit({Lane::Maintenance, {}}, [&] {
    return [&] {
      check_started.set_value();
      check_gate.ready.wait();
      return empty_result();
    };
  });
  auto refresh = coordinator.admit({Lane::Maintenance, {}, true, {}, true}, [&] {
    return [&] {
      refreshed = true;
      return empty_result();
    };
  });
  writer_gate.open();
  ASSERT_EQ(check_started.get_future().wait_for(2s), std::future_status::ready);
  EXPECT_TRUE(refreshed.load());
  check_gate.open();
  coordinator.drain();
  EXPECT_TRUE(finished(check));
  EXPECT_TRUE(finished(refresh));
  EXPECT_TRUE(refreshed.load());
}
} // namespace

namespace {
TEST(ConcurrentMaintenance, ChecksSharePendingExecutionButDoNotCachePolicyInCoordinator) {
  for (bool fail : {false, true}) {
    ipc::TestRequestCoordinator coordinator(8, 2);
    Gate gate;
    std::promise<void> started;
    std::atomic<int> attempts = 0;
    auto plan =
        ipc::TestRequestCoordinator::plan(ipc::CheckConsistencyRequest{core::RecordType::Document});
    auto prepare = [&] {
      return [&]() -> ipc::TestRequestCoordinator::Result {
        ++attempts;
        started.set_value();
        gate.ready.wait();
        if (fail) throw std::runtime_error("check failed");
        return empty_result();
      };
    };
    auto first = coordinator.admit(plan, prepare);
    ASSERT_EQ(started.get_future().wait_for(2s), std::future_status::ready);
    auto second = coordinator.admit(plan, prepare);
    ASSERT_TRUE(second);
    gate.open();
    EXPECT_TRUE(finished(first));
    EXPECT_TRUE(finished(second));
    auto repeated = coordinator.admit(plan, [&] {
      return [&] {
        ++attempts;
        return empty_result();
      };
    });
    ASSERT_TRUE(repeated);
    EXPECT_TRUE(finished(repeated));
    EXPECT_EQ(attempts.load(), 2);
    auto other = coordinator.admit(
        ipc::TestRequestCoordinator::plan(ipc::CheckConsistencyRequest{core::RecordType::Todo}),
        [&] {
          return [&] {
            ++attempts;
            return empty_result();
          };
        });
    EXPECT_TRUE(finished(other));
    EXPECT_EQ(attempts.load(), 3);
    coordinator.drain();
  }
}
} // namespace

namespace {
TEST(ConcurrentMaintenance, SharedLanePreservesRefreshAndCheckSchedulingIdentity) {
  const auto check =
      ipc::TestRequestCoordinator::plan(ipc::CheckConsistencyRequest{core::RecordType::Document});
  const auto full = ipc::TestRequestCoordinator::plan(ipc::RefreshRequest{});
  const auto scoped = ipc::TestRequestCoordinator::plan(
      ipc::RefreshRequest{folio::application::DirectoryScanScope{core::RecordType::Document}});
  EXPECT_EQ(check.lane, Lane::Maintenance);
  EXPECT_EQ(full.lane, check.lane);
  EXPECT_EQ(scoped.lane, check.lane);
  EXPECT_FALSE(check.refresh);
  EXPECT_TRUE(check.check_scope);
  EXPECT_TRUE(full.refresh);
  EXPECT_TRUE(full.full_refresh);
  EXPECT_TRUE(scoped.refresh);
  EXPECT_FALSE(scoped.full_refresh);
}
} // namespace

namespace {
TEST_F(ConcurrentOperations, AcquireAndReleaseEditStayResponsiveWhileAccessWorkersAreFull) {
  auto ownership_result = ipc::RepositoryOwnership::acquire(paths);
  ASSERT_TRUE(std::holds_alternative<ipc::RepositoryOwnership>(ownership_result));
  auto ownership = std::get<ipc::RepositoryOwnership>(std::move(ownership_result));
  Gate hold;
  std::promise<void> entered;
  ipc::FatalErrorReporter fatal_errors;
  auto contracts =
      ipc::make_instruction_contracts(mutations.edit_locks, repository, catalog_coordinator);
  auto held = std::make_shared<ipc::InstructionContracts>(*contracts);
  folio::application::internal::HandlerTestAccess::execute(
      *held) = [contracts, &entered, wait = hold.ready](const ipc::Command& command,
                                                        const ipc::ExecutionContext& context,
                                                        ipc::AuthoritativeEffect* effect) {
    if (std::holds_alternative<ipc::LoadDocumentRequest>(command)) {
      entered.set_value();
      wait.wait();
    }
    return folio::application::internal::HandlerTestAccess::execute(*contracts)(command, context,
                                                                                effect);
  };
  ipc::TestRequestCoordinator coordinator(
      8, 1, [&](std::exception_ptr error) { fatal_errors.report(error); }, {},
      [](ipc::CommandSubmission submission) { return ipc::make_command(std::move(submission)); },
      held);

  ipc::OperationResponse load_response;
  auto load =
      submit_command(coordinator, ipc::LoadDocumentRequest{document.common.id}, load_response);
  ASSERT_EQ(entered.get_future().wait_for(2s), std::future_status::ready);

  ipc::OperationResponse acquire_response, release_response;
  auto acquire =
      submit_command(coordinator, ipc::AcquireEditRequest{document.common.id}, acquire_response);
  ASSERT_TRUE(finished(acquire));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(acquire_response));

  auto release =
      submit_command(coordinator, ipc::ReleaseEditRequest{document.common.id}, release_response);
  ASSERT_TRUE(finished(release));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(release_response));

  hold.open();
  coordinator.drain();
  EXPECT_TRUE(finished(load));
}
} // namespace

TEST(ConcurrentExecution, RecoveryBarrierDrainsAccessAndExcludesControlWithoutNewWorkers) {
  ipc::TestRequestCoordinator execution(8, 2);
  Gate access_gate, recovery_gate;
  std::promise<void> access_entered, recovery_entered, control_entered;
  auto access = execution.admit({Lane::Query, {}}, [&] {
    return [&] {
      access_entered.set_value();
      access_gate.ready.wait();
      return empty_result();
    };
  });
  ASSERT_EQ(access_entered.get_future().wait_for(2s), std::future_status::ready);
  ipc::TestRequestCoordinator::Plan plan;
  plan.purpose = ipc::RequestPurpose::Recovery;
  plan.resources = {ipc::writer_permit()};
  plan.refresh = true;
  auto recovery_started = recovery_entered.get_future();
  auto recovering = execution.admit(plan, [&] {
    return [&] {
      recovery_entered.set_value();
      recovery_gate.ready.wait();
      return empty_result();
    };
  });
  auto control_started = control_entered.get_future();
  auto control = execution.admit({Lane::Control, {}}, [&] {
    return [&] {
      control_entered.set_value();
      return empty_result();
    };
  });
  EXPECT_EQ(recovery_started.wait_for(30ms), std::future_status::timeout);
  EXPECT_EQ(control_started.wait_for(30ms), std::future_status::timeout);
  access_gate.open();
  ASSERT_EQ(recovery_started.wait_for(2s), std::future_status::ready);
  EXPECT_EQ(control_started.wait_for(30ms), std::future_status::timeout);
  recovery_gate.open();
  ASSERT_TRUE(finished(recovering));
  ASSERT_TRUE(finished(control));
  execution.drain();
}

TEST(ConcurrentExecution, RecoveryHasOneReservedAdmissionWhenOrdinaryCapacityIsSaturated) {
  ipc::TestRequestCoordinator execution(1, 1);
  Gate query_gate;
  std::promise<void> entered;
  auto query = execution.admit({Lane::Query, {}}, [&] {
    return [&] {
      entered.set_value();
      query_gate.ready.wait();
      return empty_result();
    };
  });
  ASSERT_EQ(entered.get_future().wait_for(2s), std::future_status::ready);
  EXPECT_FALSE(execution.admit([] { return empty_result(); }));
  ipc::TestRequestCoordinator::Plan recovery_plan;
  recovery_plan.purpose = ipc::RequestPurpose::Recovery;
  recovery_plan.resources = {ipc::writer_permit()};
  recovery_plan.refresh = true;
  auto recovering = execution.admit(recovery_plan, [] { return [] { return empty_result(); }; });
  ASSERT_TRUE(recovering);
  EXPECT_FALSE(execution.admit(recovery_plan, [] { return [] { return empty_result(); }; }));
  query_gate.open();
  EXPECT_TRUE(finished(recovering));
  execution.drain();
}
