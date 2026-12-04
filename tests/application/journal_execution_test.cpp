#include "instruction_test_access.hpp"
#include "recovery/system.hpp"
#include "recovery/internal/journal_test_hooks.hpp"
#include "persistence/internal/filesystem_test_hooks.hpp"
#include <folio/core/types.hpp>
#include <gtest/gtest.h>
#include <fstream>
#ifndef _WIN32
#include <unistd.h>
#include <cerrno>
#endif

namespace {
namespace rt = folio::application::internal;
namespace rec = folio::recovery;
namespace app = folio::application;
namespace fs = std::filesystem;

template <class T> T checked(rec::JournalResult<T> result) {
  if (auto* error = std::get_if<rec::JournalError>(&result))
    throw std::runtime_error(error->message);
  return std::get<T>(std::move(result));
}
template <class T> struct Run {
  std::optional<folio::core::Result<T, app::ApplicationError>> result;
  std::vector<rt::JournalEffect> journal;
  std::exception_ptr fatal;
};
// Synchronous driver of the real interpreter, for deterministic thread-local I/O
// fault injection. Journal instructions have no scheduler Reservation requirements.
template <class T> Run<T> drive(rt::CommandProgram<T> program) {
  rt::ProcessState state;
  rt::ProcessEnvironment environment(state);
  auto process = rt::run_command_program(program, environment);
  process.frame().promise().state = &state;
  state.current = process.frame();
  while (!process.frame().done())
    state.current.resume();
  return {std::move(process.frame().promise().result), state.journal_effects, state.fatal};
}

TEST(JournalExecutionUnavailable, ExplicitlyFailsBeforeInitialization) {
  ASSERT_EQ(rec::RecoverySystem::current(), nullptr);
  EXPECT_THROW(rec::RecoverySystem::instance(), std::logic_error);
  rt::CommandBuilder<rt::RuntimeTicket> builder;
  builder.return_value(builder.execute_required(rt::OpenJournalTicket{"test", "data"}));
  auto result = drive(builder.finish());
  ASSERT_FALSE(result.fatal);
  ASSERT_TRUE(result.result);
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(*result.result));
  ASSERT_EQ(result.journal.size(), 1u);
  EXPECT_EQ(result.journal.front().error->code, rec::JournalErrorCode::Unsupported);
}

class JournalExecution : public testing::Test {
protected:
  fs::path base;
  folio::config::StoragePaths paths;
  std::unique_ptr<rec::RecoverySystem> system;
  void SetUp() override {
#ifdef _WIN32
    GTEST_SKIP() << "Journal requires POSIX directory durability";
#endif
    base = fs::temp_directory_path() / ("folio-jexec-" + folio::core::Id::generate().to_string());
    fs::create_directory(base);
    base = fs::canonical(base);
    paths = {base / "normal",
             base / "vault",
             {base / "config", base / "data", base / "state", base / "cache", base / "logs", {}}};
    system = checked(rec::RecoverySystem::initialize(paths));
  }
  void TearDown() override {
    if (system) {
      EXPECT_TRUE(std::holds_alternative<std::monostate>(system->finalize()));
      system.reset();
    }
    if (!base.empty()) fs::remove_all(base);
  }
  rt::CommandProgram<std::string> open_program() {
    rt::CommandBuilder<std::string> builder;
    auto ticket = builder.execute_required(rt::OpenJournalTicket{"synthetic-v1", "initial"});
    builder.return_value(builder.compute<std::string>(
        [](const rt::RuntimeTicket& value) { return value.identity(); }, ticket));
    return builder.finish();
  }
};

TEST_F(JournalExecution, SingletonOwnershipAndExplicitLifetime) {
  EXPECT_EQ(&rec::RecoverySystem::instance(), system.get());
  EXPECT_EQ(std::get<rec::JournalError>(rec::RecoverySystem::initialize(paths)).code,
            rec::JournalErrorCode::Busy);
  {
    auto ticket = checked(system->journal().open("test", "protected"));
    EXPECT_EQ(std::get<rec::JournalError>(system->finalize()).code, rec::JournalErrorCode::Busy);
  }
  checked(system->finalize());
  EXPECT_EQ(rec::RecoverySystem::current(), nullptr);
  EXPECT_THROW(rec::RecoverySystem::instance(), std::logic_error);
  EXPECT_THROW(system->journal(), std::logic_error);
  checked(system->finalize());
  system = checked(rec::RecoverySystem::initialize(paths));
  EXPECT_EQ(checked(system->journal().enumerate()).size(), 1u);
}

TEST_F(JournalExecution, DatasetNamespacesAreIsolatedAndAcquisitionFailuresDoNotActivate) {
  auto id = checked(system->journal().open("test", "protected")).identity();
  checked(system->finalize());
  auto other = paths;
  other.normal_root = base / "other-normal";
  system = checked(rec::RecoverySystem::initialize(other));
  EXPECT_TRUE(checked(system->journal().enumerate()).empty());
  checked(system->finalize());
  system = checked(rec::RecoverySystem::initialize(paths));
  EXPECT_EQ(checked(system->journal().access(id)).identity(), id);
  checked(system->finalize());
  fs::remove_all(paths.application.state / "recovery");
  std::ofstream(paths.application.state / "recovery") << "blocked";
  EXPECT_TRUE(std::holds_alternative<rec::JournalError>(rec::RecoverySystem::initialize(paths)));
  EXPECT_EQ(rec::RecoverySystem::current(), nullptr);
}

TEST_F(JournalExecution, RepeatedIrExecutionOwnsIndependentRuntimeHandlesWithoutClosure) {
  auto program = open_program();
  auto first = drive(program);
  auto second = drive(program);
  ASSERT_FALSE(first.fatal);
  ASSERT_FALSE(second.fatal);
  auto id = std::get<std::string>(*first.result);
  EXPECT_NE(id, std::get<std::string>(*second.result));
  ASSERT_EQ(first.journal.size(), 1u);
  EXPECT_EQ(first.journal[0].evidence.persistence, rec::Persistence::Durable);
  EXPECT_EQ(first.journal[0].evidence.ticket_id, id);
  EXPECT_FALSE(checked(checked(system->journal().access(id)).history()).closed);
  // Process/ValueStore cleanup released every wrapper and native handle.
  checked(system->finalize());
}

TEST_F(JournalExecution, CallsBranchesAndHistoryUseOneRuntimeHandle) {
  rt::CommandBuilder<rec::TicketHistory> builder;
  auto ticket = builder.execute_required(rt::OpenJournalTicket{"test", "a"});
  rt::CommandDefinition<std::monostate, rt::RuntimeTicket> extend([](auto& body, auto input) {
    auto command = body.template compute<rt::AppendJournalInformation>(
        [](const rt::RuntimeTicket& value) { return rt::AppendJournalInformation{value, "b"}; },
        input);
    return body.execute_required(command);
  });
  auto branch = builder.if_<std::monostate>(
      builder.constant(true), [&](auto& body) { return body.call(extend, ticket); },
      [](auto& body) { return body.constant(std::monostate{}); });
  (void)branch;
  auto close = builder.compute<rt::CloseJournalTicket>(
      [](const rt::RuntimeTicket& value) { return rt::CloseJournalTicket{value}; }, ticket);
  (void)builder.execute_required(close);
  auto read = builder.compute<rt::ReadJournalHistory>(
      [](const rt::RuntimeTicket& value) { return rt::ReadJournalHistory{value}; }, ticket);
  builder.return_value(builder.execute_required(read));
  auto outcome = drive(builder.finish());
  ASSERT_FALSE(outcome.fatal);
  auto history = std::get<rec::TicketHistory>(*outcome.result);
  EXPECT_TRUE(history.closed);
  ASSERT_EQ(history.events.size(), 3u);
  EXPECT_EQ(history.events[1].information, "b");
  EXPECT_EQ(outcome.journal.size(), 4u);
}

TEST_F(JournalExecution, AccessAndBoundedLoopShareRuntimeState) {
  auto id = checked(system->journal().open("test", "initial")).identity();
  rt::CommandBuilder<rec::TicketHistory> builder;
  auto ticket = builder.execute_required(rt::AccessJournalTicket{id});
  auto loop = builder.bounded_loop<int, int>(
      3, builder.constant(0),
      [&](auto& body, auto iteration) {
        auto append = body.template compute<rt::AppendJournalInformation>(
            [](const rt::RuntimeTicket& value, int i) {
              return rt::AppendJournalInformation{value, std::to_string(i)};
            },
            ticket, iteration);
        (void)body.execute_required(append);
        auto next = body.template compute<int>([](int i) { return i + 1; }, iteration);
        auto done = body.template compute<bool>([](int i) { return i == 3; }, next);
        return body.template if_<rt::LoopSignal>(
            done, [&](auto& branch) { return branch.loop_break(next); },
            [&](auto& branch) { return branch.loop_continue(next); });
      },
      app::ApplicationError{app::ErrorCategory::InvalidRequest,
                            app::ErrorReason::ResourceLimit,
                            "loop exhausted",
                            {}});
  (void)loop;
  auto read = builder.compute<rt::ReadJournalHistory>(
      [](const rt::RuntimeTicket& value) { return rt::ReadJournalHistory{value}; }, ticket);
  builder.return_value(builder.execute_required(read));
  auto outcome = drive(builder.finish());
  ASSERT_FALSE(outcome.fatal);
  auto history = std::get<rec::TicketHistory>(*outcome.result);
  EXPECT_FALSE(history.closed);
  ASSERT_EQ(history.events.size(), 4u);
  EXPECT_EQ(history.events.back().information, "2");
}

TEST_F(JournalExecution, RequiredSuccessPropagatesAndRecoverHandlesOrdinaryFailure) {
  rt::CommandBuilder<int> builder;
  auto handled = builder.recover<int>(
      [](auto& body) {
        auto ticket = body.execute_required(rt::OpenJournalTicket{"", "invalid"});
        return body.template compute<int>([](const rt::RuntimeTicket&) { return 1; }, ticket);
      },
      [](auto& handler, auto) { return handler.constant(42); });
  builder.return_value(handled);
  auto outcome = drive(builder.finish());
  ASSERT_FALSE(outcome.fatal);
  EXPECT_EQ(std::get<int>(*outcome.result), 42);
  ASSERT_EQ(outcome.journal.size(), 1u);
  ASSERT_TRUE(outcome.journal.front().error);
  EXPECT_EQ(outcome.journal.front().error->code, rec::JournalErrorCode::InvalidArgument);
  EXPECT_EQ(outcome.journal.front().evidence.persistence, rec::Persistence::Unknown);

  rt::CommandBuilder<rt::RuntimeTicket> unhandled;
  unhandled.return_value(unhandled.execute_required(rt::OpenJournalTicket{"", "invalid"}));
  auto failed = drive(unhandled.finish());
  EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(*failed.result));
}

TEST_F(JournalExecution, EvidenceLimitRejectsInvocationBeforeNativeWork) {
  rt::CommandBuilder<rt::RuntimeTicket> builder;
  for (unsigned i = 0; i < 64; ++i)
    (void)builder.execute(rt::OpenJournalTicket{"", "invalid"});
  builder.return_value(builder.execute_required(rt::OpenJournalTicket{"test", "must not publish"}));
  auto outcome = drive(builder.finish());
  ASSERT_FALSE(outcome.fatal);
  ASSERT_TRUE(outcome.result);
  EXPECT_EQ(std::get<app::ApplicationError>(*outcome.result).reason,
            app::ErrorReason::ResourceLimit);
  EXPECT_EQ(outcome.journal.size(), 64u);
  EXPECT_TRUE(checked(system->journal().enumerate()).empty());
}

TEST_F(JournalExecution, ExplicitFailureResultsRetainJournalCauseAndDoNotAbortBlock) {
  rt::CommandBuilder<bool> builder;
  auto outcome = builder.execute(rt::AccessJournalTicket{"invalid-id"});
  builder.return_value(builder.compute<bool>(
      [](const rt::InstructionResult<rt::RuntimeTicket>& result) {
        return std::holds_alternative<app::ApplicationError>(result.result) &&
               result.journal_effect && result.journal_effect->error.has_value() && !result.effect;
      },
      outcome));
  auto result = drive(builder.finish());
  EXPECT_TRUE(std::get<bool>(*result.result));
}

TEST_F(JournalExecution, FailureAfterDurableOpenPreservesOpenTicketAndEvidence) {
  rt::CommandBuilder<int> builder;
  auto ticket = builder.execute_required(rt::OpenJournalTicket{"test", "protected"});
  builder.return_value(builder.compute<int>(
      [](const rt::RuntimeTicket&) -> folio::core::Result<int, app::ApplicationError> {
        return app::ApplicationError{app::ErrorCategory::InvalidRequest,
                                     app::ErrorReason::InvalidData,
                                     "synthetic failure",
                                     {}};
      },
      ticket));
  auto outcome = drive(builder.finish());
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(*outcome.result));
  ASSERT_EQ(outcome.journal.size(), 1u);
  auto native = checked(system->journal().access(outcome.journal[0].evidence.ticket_id));
  EXPECT_FALSE(checked(native.history()).closed);
}

#ifndef _WIN32
bool fail_sync(int) {
  errno = EIO;
  return false;
}
std::error_code fatal_write(folio::io::FileHandle&, std::string_view) {
  throw std::runtime_error("original injected Journal write defect");
}
TEST_F(JournalExecution, PublishedButUnconfirmedOpenRetainsPersistenceEvidence) {
  auto program = open_program();
  // Third atomic sync is the destination publication barrier.
  static thread_local unsigned calls;
  calls = 0;
  auto fail_publication = +[](int fd) -> bool {
    if (++calls == 3) return fail_sync(fd);
    return ::fsync(fd) == 0;
  };
  auto previous = folio::persistence::internal::set_atomic_sync_for_testing(fail_publication);
  auto outcome = drive(program);
  folio::persistence::internal::set_atomic_sync_for_testing(previous);
  ASSERT_FALSE(outcome.fatal);
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(*outcome.result));
  ASSERT_EQ(outcome.journal.size(), 1u);
  EXPECT_EQ(outcome.journal[0].evidence.persistence, rec::Persistence::Published);
  // Journal-specific retention leaves the alias until explicit validated access.
  EXPECT_TRUE(std::holds_alternative<rec::JournalError>(system->journal().enumerate()));
  auto retained = checked(system->journal().access(outcome.journal[0].evidence.ticket_id));
  EXPECT_FALSE(checked(retained.history()).closed);
  EXPECT_EQ(checked(system->journal().enumerate()).size(), 1u);
}
TEST_F(JournalExecution, FatalJournalFailureRetainsOriginalContextAndOpenResponsibility) {
  rt::CommandBuilder<std::monostate> builder;
  auto ticket = builder.execute_required(rt::OpenJournalTicket{"test", "protected"});
  auto append = builder.compute<rt::AppendJournalInformation>(
      [](const rt::RuntimeTicket& value) { return rt::AppendJournalInformation{value, "next"}; },
      ticket);
  builder.return_value(builder.execute_required(append));
  auto previous = rec::internal::set_journal_hooks_for_testing({fatal_write});
  auto outcome = drive(builder.finish());
  rec::internal::set_journal_hooks_for_testing(previous);
  ASSERT_TRUE(outcome.fatal);
  ASSERT_EQ(outcome.journal.size(), 2u);
  EXPECT_EQ(outcome.journal[0].evidence.persistence, rec::Persistence::Durable);
  EXPECT_EQ(outcome.journal[1].evidence.persistence, rec::Persistence::Unknown);
  try {
    std::rethrow_exception(outcome.fatal);
    FAIL() << "Expected JournalFatal";
  } catch (const rec::JournalFatal& fatal) {
    try {
      std::rethrow_exception(fatal.cause);
    } catch (const std::runtime_error& original) {
      EXPECT_STREQ(original.what(), "original injected Journal write defect");
    }
  }
  EXPECT_FALSE(
      checked(checked(system->journal().access(outcome.journal[0].evidence.ticket_id)).history())
          .closed);
}
#endif

TEST_F(JournalExecution, CoordinatorRetainsJournalEvidenceOnFatalCompletion) {
  rt::CommandBuilder<int> builder;
  auto ticket = builder.execute_required(rt::OpenJournalTicket{"test", "protected"});
  builder.return_value(builder.compute<int>(
      [](const rt::RuntimeTicket&) -> int { throw std::runtime_error("fatal after durable Open"); },
      ticket));
  rt::RequestCoordinator coordinator(4, 1);
  auto completion = coordinator.submit<int>(
      {}, {}, builder.finish(), [](auto) { return rt::Message{rt::MessageKind::Response, {}}; });
  ASSERT_TRUE(completion);
  coordinator.drain();
  ASSERT_TRUE(completion->exception);
  ASSERT_TRUE(completion->journal_effects);
  ASSERT_EQ(completion->journal_effects->size(), 1u);
  EXPECT_EQ(completion->journal_effects->front().evidence.persistence, rec::Persistence::Durable);
  EXPECT_TRUE(completion->effects->empty());
  EXPECT_FALSE(checked(checked(system->journal().access(
                                   completion->journal_effects->front().evidence.ticket_id))
                           .history())
                   .closed);
}
} // namespace

TEST_F(JournalExecution, RuntimeWorkClaimRetainsRootAndSurvivesExceptionCleanup) {
  const auto id = checked(system->journal().open("claim-test", "context")).identity();
  auto claim = system->claim(id);
  EXPECT_TRUE(system->claimed(id, false));
  EXPECT_THROW((void)system->claim(id), std::logic_error);
  EXPECT_EQ(std::get<rec::JournalError>(system->finalize()).code, rec::JournalErrorCode::Busy);
  system.reset(); // exception-cleanup fallback; claim must not hold a dangling singleton pointer
  EXPECT_EQ(rec::RecoverySystem::current(), nullptr);
  EXPECT_TRUE(std::holds_alternative<rec::JournalError>(rec::RecoverySystem::initialize(paths)));
  claim.reset();
  system = checked(rec::RecoverySystem::initialize(paths));
  auto ticket = checked(system->journal().access(id));
  EXPECT_FALSE(checked(ticket.history()).closed);
}

TEST_F(JournalExecution, ClaimDestructionDoesNotInvokeFallibleObservers) {
  (void)checked(system->discover_ticket());
  const auto id = checked(system->journal().open("claim-test", "context")).identity();
  auto claim = system->claim(id);
  system->set_restriction_observer([](bool) { throw std::logic_error("observer defect"); });
  EXPECT_NO_THROW(claim.reset());
  EXPECT_TRUE(system->restricted());
  EXPECT_THROW(system->refresh_restriction(), std::logic_error);
  system->set_restriction_observer({});
}

TEST_F(JournalExecution, DiscoveryReclaimsClosedTicketsWithBoundedProgress) {
  for (int i = 0; i < 11; ++i) {
    auto ticket = checked(system->journal().open("synthetic", "no payload"));
    checked(ticket.close());
  }
  EXPECT_FALSE(checked(system->discover_ticket()).has_value());
  EXPECT_EQ(system->diagnostics().reclaimed, 4u);
  EXPECT_TRUE(system->diagnostics().maintenance_attempted);
  EXPECT_EQ(checked(system->journal().enumerate()).size(), 7u);
  EXPECT_FALSE(system->restricted());
  checked(system->discover_ticket());
  checked(system->discover_ticket());
  EXPECT_EQ(system->diagnostics().reclaimed, 11u);
  EXPECT_TRUE(checked(system->journal().enumerate()).empty());
}
TEST_F(JournalExecution, MaintenanceNeverClosesActiveOrUnsupportedWork) {
  auto ticket = checked(system->journal().open("unsupported", "opaque"));
  auto claim = system->claim(ticket.identity());
  auto scan = system->discover_ticket();
  EXPECT_TRUE(std::holds_alternative<rec::JournalError>(scan));
  EXPECT_EQ(system->diagnostics().active, 1u);
  EXPECT_EQ(system->diagnostics().outstanding, 1u);
  EXPECT_EQ(system->diagnostics().unsupported, 1u);
  EXPECT_FALSE(checked(ticket.history()).closed);
  claim.reset();
  EXPECT_TRUE(system->restricted());
  EXPECT_EQ(system->diagnostics().active, 0u);
  checked(ticket.close());
  system->resolved(ticket.identity());
  checked(system->discover_ticket());
  EXPECT_FALSE(system->restricted());
}
TEST_F(JournalExecution, AmbiguousPayloadPreventsClosedAssociationReclamation) {
  {
    auto ticket = checked(system->journal().open("synthetic", "opaque"));
    checked(ticket.close());
  }
  fs::create_directories(system->payload_root());
  std::ofstream(system->payload_root() / "unrecognized") << "not protected context";
  EXPECT_TRUE(std::holds_alternative<rec::JournalError>(system->discover_ticket()));
  EXPECT_TRUE(system->restricted());
  EXPECT_TRUE(system->diagnostics().discovery_error.has_value());
  EXPECT_FALSE(system->diagnostics().maintenance_attempted);
  EXPECT_EQ(checked(system->journal().enumerate()).size(), 1u);
  fs::remove(system->payload_root() / "unrecognized");
  checked(system->discover_ticket());
  EXPECT_FALSE(system->restricted());
  EXPECT_TRUE(checked(system->journal().enumerate()).empty());
}
TEST_F(JournalExecution, ShutdownDoesNotDischargeOutstandingWork) {
  std::string id;
  {
    auto ticket = checked(system->journal().open("unsupported", "opaque"));
    id = ticket.identity();
  }
  checked(system->finalize());
  system.reset();
  system = checked(rec::RecoverySystem::initialize(paths));
  EXPECT_TRUE(std::holds_alternative<rec::JournalError>(system->discover_ticket()));
  auto ticket = checked(system->journal().access(id));
  EXPECT_FALSE(checked(ticket.history()).closed);
  EXPECT_TRUE(system->restricted());
}

TEST_F(JournalExecution, AttemptObservationsAreIndependentAndNeverDischargeWork) {
  auto first = checked(system->journal().open("unsupported-a", "opaque"));
  auto second = checked(system->journal().open("unsupported-b", "opaque"));
  (void)system->discover_ticket();
  using Observation = rec::RecoverySystem::AttemptObservation;
  system->observe_attempt(first.identity(), Observation::Conflict);
  system->observe_attempt(second.identity(), Observation::Unavailable);
  auto diagnostics = system->diagnostics();
  ASSERT_EQ(diagnostics.attempts.size(), 2u);
  EXPECT_TRUE(system->restricted());
  checked(first.close());
  system->resolved(first.identity());
  EXPECT_EQ(system->diagnostics().attempts.size(), 1u);
  EXPECT_EQ(system->diagnostics().attempts.front().identity, second.identity());
  EXPECT_TRUE(system->restricted());
  EXPECT_FALSE(checked(second.history()).closed);
}
#ifndef _WIN32
TEST_F(JournalExecution, MaintenanceUncertainUnlinkIsDiagnosticAndDoesNotRestrictBusiness) {
  static thread_local unsigned calls, fail_at;
  auto hook = +[](int fd) -> bool {
    if (++calls == fail_at) {
      errno = EIO;
      return false;
    }
    return ::fsync(fd) == 0;
  };
  {
    auto ticket = checked(system->journal().open("synthetic", "opaque"));
    checked(ticket.close());
  }
  calls = fail_at = 0;
  auto prior = folio::persistence::internal::set_lifecycle_sync_for_testing(hook);
  auto first = system->discover_ticket();
  const auto total = calls;
  folio::persistence::internal::set_lifecycle_sync_for_testing(prior);
  ASSERT_FALSE(std::holds_alternative<rec::JournalError>(first));
  ASSERT_GT(total, 0u);
  {
    auto ticket = checked(system->journal().open("synthetic", "opaque"));
    checked(ticket.close());
  }
  calls = 0;
  fail_at = total;
  prior = folio::persistence::internal::set_lifecycle_sync_for_testing(hook);
  auto second = system->discover_ticket();
  folio::persistence::internal::set_lifecycle_sync_for_testing(prior);
  EXPECT_FALSE(std::holds_alternative<rec::JournalError>(second));
  EXPECT_TRUE(system->diagnostics().maintenance_error.has_value());
  EXPECT_FALSE(system->restricted());
  checked(system->discover_ticket());
  EXPECT_FALSE(system->diagnostics().maintenance_error.has_value());
  EXPECT_TRUE(checked(system->journal().enumerate()).empty());
}
#endif
