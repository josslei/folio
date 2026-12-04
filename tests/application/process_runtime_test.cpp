#include "instruction_test_access.hpp"
#include "execution/request_coordinator.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <future>

namespace {
namespace runtime = folio::application::internal;
namespace app = folio::application;
using namespace std::chrono_literals;
using Lane = runtime::TestRequestCoordinator::Lane;

struct Gate {
  std::promise<void> promise;
  std::shared_future<void> future = promise.get_future().share();
  bool opened = false;
  void open() {
    if (!opened) {
      opened = true;
      promise.set_value();
    }
  }
  ~Gate() { open(); }
};

runtime::TestRequestCoordinator::Result response() {
  return runtime::Message{runtime::MessageKind::Response, {}};
}

bool finished(const std::shared_ptr<runtime::TestRequestCoordinator::Completion>& ticket) {
  if (!ticket) return false;
  std::promise<void> done;
  auto ready = done.get_future();
  std::stop_callback signal(ticket->completed.get_token(), [&] { done.set_value(); });
  return ready.wait_for(2s) == std::future_status::ready;
}
} // namespace

TEST(ProcessRuntimeTest, SequentialScopesRejectNestedReservation) {
  runtime::TestRequestCoordinator coordinator(2, 1);
  std::optional<app::ApplicationError> error;
  runtime::CommandBuilder<int> builder;
  auto nested = builder.scope<int>(
      {runtime::entry_resource("A", runtime::ResourceAccess::Write)},
      runtime::RequestPurpose::Access, [](auto& outer) {
        return outer.template scope<int>(
            {runtime::entry_resource("B", runtime::ResourceAccess::Read)},
            runtime::RequestPurpose::Access, [](auto& inner) { return inner.constant(7); });
      });
  builder.return_value(nested);
  auto ticket = coordinator.submit<int>(
      {}, {}, builder.finish(), [&](runtime::ProcessCompletion<int> completion) {
        if (auto* value = std::get_if<app::ApplicationError>(&completion.business)) error = *value;
        return response();
      });
  coordinator.drain();
  ASSERT_TRUE(error);
  EXPECT_EQ(error->reason, app::ErrorReason::InvalidReservation);
  EXPECT_FALSE(ticket->exception);
}

TEST(ProcessRuntimeTest, WaitingProcessDoesNotOccupyWorkerAndDrainsAfterAdmissionCloses) {
  runtime::TestRequestCoordinator coordinator(4, 2);
  Gate hold;
  std::promise<void> started, waiting;
  auto waiting_future = waiting.get_future();
  auto writer = coordinator.admit({Lane::Mutation, "A"}, [&] {
    return [&] {
      started.set_value();
      hold.future.wait();
      return response();
    };
  });
  ASSERT_EQ(started.get_future().wait_for(2s), std::future_status::ready);

  runtime::CommandBuilder<int> builder;
  auto result = builder.scope<int>({runtime::entry_resource("A", runtime::ResourceAccess::Read)},
                                   runtime::RequestPurpose::Access,
                                   [](auto& body) { return body.constant(1); });
  builder.return_value(result);
  auto process = coordinator.submit<int>({Lane::Load, "A"}, {}, builder.finish(),
                                         [&](runtime::ProcessCompletion<int>) {
                                           waiting.set_value();
                                           return response();
                                         });
  auto unrelated = coordinator.admit({Lane::Query, {}}, [] { return response; });
  EXPECT_TRUE(finished(unrelated));
  coordinator.stop_admission();
  hold.open();
  coordinator.drain();
  EXPECT_TRUE(finished(writer));
  EXPECT_TRUE(finished(process));
  EXPECT_EQ(waiting_future.wait_for(0s), std::future_status::ready);
}

TEST(ProcessRuntimeTest, LaterRefreshDoesNotWaitForTheWriterItDefers) {
  runtime::TestRequestCoordinator coordinator(4, 2);
  Gate hold;
  std::promise<void> reading;
  std::atomic<bool> refreshed = false;
  auto reader = coordinator.admit({Lane::Load, "A"}, [&] {
    return [&] {
      reading.set_value();
      hold.future.wait();
      return response();
    };
  });
  ASSERT_EQ(reading.get_future().wait_for(2s), std::future_status::ready);
  auto writer = coordinator.admit({Lane::Mutation, "A"}, [&] {
    return [&] {
      EXPECT_TRUE(refreshed);
      return response();
    };
  });
  runtime::TestRequestCoordinator::Plan refresh_plan;
  refresh_plan.lane = Lane::Maintenance;
  refresh_plan.refresh = true;
  refresh_plan.resources = {runtime::writer_permit()};
  refresh_plan.purpose = runtime::RequestPurpose::Refresh;
  auto refresh = coordinator.admit(std::move(refresh_plan), [&] {
    refreshed = true;
    return response;
  });
  EXPECT_TRUE(finished(refresh));
  hold.open();
  coordinator.drain();
  EXPECT_TRUE(finished(reader));
  EXPECT_TRUE(finished(writer));
}

TEST(ProcessRuntimeTest, FatalFailureUnwindsAcceptedResourceWaiter) {
  std::atomic<unsigned> reports = 0;
  runtime::TestRequestCoordinator coordinator(5, 2, [&](std::exception_ptr) { ++reports; });
  Gate hold;
  std::promise<void> writing;
  auto writer = coordinator.admit({Lane::Mutation, "A"}, [&] {
    return [&] {
      writing.set_value();
      hold.future.wait();
      return response();
    };
  });
  ASSERT_EQ(writing.get_future().wait_for(2s), std::future_status::ready);

  runtime::CommandBuilder<int> builder;
  auto result = builder.scope<int>({runtime::entry_resource("A", runtime::ResourceAccess::Read)},
                                   runtime::RequestPurpose::Access,
                                   [](auto& body) { return body.constant(1); });
  builder.return_value(result);
  auto process = coordinator.submit<int>(
      {}, {}, builder.finish(), [](runtime::ProcessCompletion<int>) { return response(); });
  auto fatal = coordinator.admit({Lane::Query, {}}, [] {
    return
        []() -> runtime::TestRequestCoordinator::Result { throw std::runtime_error("synthetic"); };
  });
  EXPECT_TRUE(finished(fatal));
  hold.open();
  coordinator.drain();
  EXPECT_TRUE(finished(process));
  EXPECT_GE(reports, 1u);
}

TEST(ProcessRuntimeTest, RefreshCanAcquireWriterPermitWhenOrdinaryWritesAreUnavailable) {
  std::atomic<unsigned> ordinary_calls = 0, refresh_calls = 0;
  runtime::TestRequestCoordinator coordinator(4, 1, {}, [](runtime::RequestPurpose purpose) {
    return purpose != runtime::RequestPurpose::Mutation;
  });

  runtime::CommandBuilder<int> ordinary_builder;
  auto ordinary_body =
      ordinary_builder.scope<int>(runtime::ResourceSet{}, runtime::RequestPurpose::Mutation,
                                  [](auto& body) { return body.constant(1); });
  ordinary_builder.return_value(ordinary_body);
  auto ordinary = coordinator.submit<int>(
      {}, {}, ordinary_builder.finish(), [&](runtime::ProcessCompletion<int> completion) {
        EXPECT_TRUE(std::holds_alternative<app::ApplicationError>(completion.business));
        ++ordinary_calls;
        return response();
      });

  runtime::CommandBuilder<int> refresh_builder;
  auto refresh_body =
      refresh_builder.scope<int>(runtime::ResourceSet{}, runtime::RequestPurpose::Refresh,
                                 [](auto& body) { return body.constant(2); });
  refresh_builder.return_value(refresh_body);
  auto refresh = coordinator.submit<int>(
      {}, {}, refresh_builder.finish(), [&](runtime::ProcessCompletion<int> completion) {
        EXPECT_TRUE(std::holds_alternative<int>(completion.business));
        ++refresh_calls;
        return response();
      });

  EXPECT_TRUE(finished(ordinary));
  EXPECT_TRUE(finished(refresh));
  coordinator.drain();
  EXPECT_EQ(ordinary_calls, 1u);
  EXPECT_EQ(refresh_calls, 1u);
}

TEST(ProcessRuntimeTest, MultiResourceWaitHoldsNothingAndLaterConflictsDoNotOvertake) {
  runtime::TestRequestCoordinator coordinator(5, 1);
  Gate hold;
  std::promise<void> writing, requesting;
  std::atomic<bool> acquired = false, later_started = false;
  auto writer = coordinator.admit({Lane::Mutation, "A"}, [&] {
    return [&] {
      writing.set_value();
      hold.future.wait();
      return response();
    };
  });
  ASSERT_EQ(writing.get_future().wait_for(2s), std::future_status::ready);

  runtime::CommandBuilder<int> builder;
  [[maybe_unused]] auto announce = builder.compute<std::monostate>([&] {
    requesting.set_value();
    return std::monostate{};
  });
  auto result = builder.scope<int>({runtime::entry_resource("A", runtime::ResourceAccess::Write),
                                    runtime::entry_resource("B", runtime::ResourceAccess::Write)},
                                   runtime::RequestPurpose::Access, [&](auto& body) {
                                     auto body_value = body.template compute<int>([&] {
                                       acquired = true;
                                       return 1;
                                     });
                                     return body_value;
                                   });
  builder.return_value(result);
  auto composite =
      coordinator.submit<int>({Lane::Query, {}}, {}, builder.finish(),
                              [](runtime::ProcessCompletion<int>) { return response(); });
  ASSERT_EQ(requesting.get_future().wait_for(2s), std::future_status::ready);

  auto unrelated = coordinator.admit({Lane::Load, "C"}, [] { return response; });
  ASSERT_TRUE(finished(unrelated));
  auto later = coordinator.admit({Lane::Load, "B"}, [&] {
    return [&] {
      EXPECT_TRUE(acquired);
      later_started = true;
      return response();
    };
  });
  auto barrier = coordinator.admit({Lane::Query, {}}, [] { return response; });
  ASSERT_TRUE(finished(barrier));
  EXPECT_FALSE(later_started);
  hold.open();
  coordinator.drain();
  EXPECT_TRUE(finished(writer));
  EXPECT_TRUE(finished(composite));
  EXPECT_TRUE(finished(later));
}

TEST(ProcessRuntimeTest, ResourceCountBudgetAcceptsBoundaryAndRejectsOverflow) {
  auto program = [](std::size_t count) {
    runtime::ResourceSet resources;
    for (std::size_t index = 0; index < count; ++index)
      resources.push_back(runtime::entry_resource("resource-" + std::to_string(index),
                                                  runtime::ResourceAccess::Read));
    runtime::CommandBuilder<int> builder;
    auto result = builder.scope<int>(resources, runtime::RequestPurpose::Access,
                                     [](auto& body) { return body.constant(1); });
    builder.return_value(result);
    return builder.finish();
  };

  runtime::TestRequestCoordinator accepted(2, 1);
  std::optional<int> accepted_value;
  auto ticket =
      accepted.submit<int>({}, {}, program(32), [&](runtime::ProcessCompletion<int> completion) {
        if (auto* value = std::get_if<int>(&completion.business)) accepted_value = *value;
        return response();
      });
  accepted.drain();
  EXPECT_EQ(accepted_value, 1);
  EXPECT_FALSE(ticket->exception);

  runtime::TestRequestCoordinator rejected(2, 1);
  std::optional<app::ApplicationError> error;
  auto failed =
      rejected.submit<int>({}, {}, program(33), [&](runtime::ProcessCompletion<int> completion) {
        if (auto* value = std::get_if<app::ApplicationError>(&completion.business)) error = *value;
        return response();
      });
  rejected.drain();
  ASSERT_TRUE(error);
  EXPECT_EQ(error->reason, app::ErrorReason::ResourceLimit);
  EXPECT_FALSE(failed->exception);
}
