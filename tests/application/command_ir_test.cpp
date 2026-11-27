#include "instruction_test_access.hpp"
#include "execution/request_coordinator.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <optional>

namespace {
namespace runtime = folio::application::internal;
namespace app = folio::application;

struct ProgramResult {
  std::optional<runtime::OperationResponse> response;
  std::shared_ptr<const std::vector<runtime::AuthoritativeEffect>> effects;
  std::exception_ptr exception;
};

runtime::TestRequestCoordinator::Result empty_result() {
  return runtime::Message{runtime::MessageKind::Response, {}};
}

template <class T>
std::optional<T> run_program(runtime::CommandProgram<T> program,
                             std::shared_ptr<const runtime::InstructionContracts> contracts = {},
                             runtime::TestRequestCoordinator::Plan plan = {}) {
  runtime::TestRequestCoordinator coordinator(
      4, 2, {}, {}, runtime::TestRequestCoordinator::MakeCommand{}, contracts);
  std::optional<T> completed;
  auto ticket = coordinator.submit<T>(plan, {}, std::move(program),
                                      [&](runtime::ProcessCompletion<T> result) {
                                        if (auto* value = std::get_if<T>(&result.business))
                                          completed = std::move(*value);
                                        return empty_result();
                                      });
  if (!ticket) return std::nullopt;
  coordinator.drain();
  if (ticket->exception) std::rethrow_exception(ticket->exception);
  return completed;
}

template <class T> struct CapturedRun {
  std::optional<folio::core::Result<T, app::ApplicationError>> business;
  std::vector<runtime::AuthoritativeEffect> effects;
  std::exception_ptr exception;
};

template <class T>
CapturedRun<T> run_captured(runtime::CommandProgram<T> program,
                            std::shared_ptr<const runtime::InstructionContracts> contracts = {},
                            runtime::TestRequestCoordinator::Plan plan = {}) {
  runtime::TestRequestCoordinator coordinator(
      4, 2, {}, {}, runtime::TestRequestCoordinator::MakeCommand{}, contracts);
  CapturedRun<T> captured;
  auto ticket = coordinator.submit<T>(plan, {}, std::move(program),
                                      [&](runtime::ProcessCompletion<T> completion) {
                                        captured.business = std::move(completion.business);
                                        captured.effects = completion.effects;
                                        return empty_result();
                                      });
  if (!ticket) throw std::runtime_error("Command was not admitted");
  coordinator.drain();
  captured.exception = ticket->exception;
  return captured;
}

std::shared_ptr<runtime::InstructionContracts>
existence_contracts(const folio::core::Id& id,
                    std::function<folio::core::Result<runtime::CommandValue, app::ApplicationError>(
                        runtime::AuthoritativeEffect*)>
                        execute = {}) {
  auto contracts = std::make_shared<runtime::InstructionContracts>();
  folio::application::internal::HandlerTestAccess::plan(*contracts) =
      [id](const runtime::Command& command, const runtime::ExecutionContext&)
      -> folio::core::Result<runtime::InstructionPlan, app::ApplicationError> {
    if (!std::holds_alternative<runtime::InspectExistence>(command))
      return runtime::process_error("Unexpected instruction");
    return runtime::InstructionPlan{
        {runtime::entry_resource(id.to_string(), runtime::ResourceAccess::Read)},
        runtime::RequestPurpose::Access,
        std::nullopt,
        false};
  };
  folio::application::internal::HandlerTestAccess::execute(*contracts) =
      [execute = std::move(execute)](const runtime::Command&, const runtime::ExecutionContext&,
                                     runtime::AuthoritativeEffect* effect)
      -> folio::core::Result<runtime::CommandValue, app::ApplicationError> {
    if (execute) return execute(effect);
    return runtime::CommandValue{true};
  };
  return contracts;
}
} // namespace

TEST(CommandIrTest, SequenceAndTypedDataDependencies) {
  runtime::CommandBuilder<int> builder;
  auto two = builder.constant(2);
  auto six = builder.compute<int>([](int value) { return value * 3; }, two);
  auto ten = builder.compute<int>([](int value) { return value + 4; }, six);
  builder.return_value(ten);

  EXPECT_EQ(run_program(builder.finish()), 10);
}

TEST(CommandIrTest, ConditionalSelectsOneTypedBranch) {
  runtime::CommandBuilder<int> builder;
  auto condition = builder.constant(true);
  auto selected = builder.if_<int>(
      condition, [](auto& branch) { return branch.constant(11); },
      [](auto& branch) { return branch.constant(22); });
  builder.return_value(selected);

  EXPECT_EQ(run_program(builder.finish()), 11);
}

TEST(CommandIrTest, CompositeCallSharesProcessAndKeepsCallValuesIsolated) {
  const runtime::CommandDefinition<int, int> add_seven{
      [](runtime::CommandBuilder<int>& builder, runtime::ValueRef<int> input) {
        return builder.compute<int>([](int value) { return value + 7; }, input);
      }};

  runtime::CommandBuilder<int> builder;
  auto first = builder.call(add_seven, builder.constant(1));
  auto second = builder.call(add_seven, builder.constant(2));
  auto total =
      builder.compute<int>([](int left, int right) { return left + right; }, first, second);
  builder.return_value(total);

  EXPECT_EQ(run_program(builder.finish()), 17);
}

TEST(CommandIrTest, BoundedLoopCarriesExplicitStateAndBreaks) {
  runtime::CommandBuilder<int> builder;
  auto result = builder.bounded_loop<int, int>(
      4, builder.constant(1),
      [](auto& body, auto state) {
        return body.template compute<runtime::LoopSignal>(
            [](int value) {
              if (value < 3) return runtime::LoopSignal{false, runtime::RuntimeValue{value + 1}};
              return runtime::LoopSignal{true, runtime::RuntimeValue{value * 10}};
            },
            state);
      },
      runtime::process_error(app::ErrorReason::ResourceLimit, "loop exhausted"));
  builder.return_value(result);

  EXPECT_EQ(run_program(builder.finish()), 30);
}

TEST(CommandIrTest, ResourceScopesAcquireAndReleaseAroundInstructions) {
  const auto id = folio::core::Id::generate();
  std::atomic<unsigned> calls = 0;
  auto contracts =
      existence_contracts(id,
                          [&](runtime::AuthoritativeEffect*)
                              -> folio::core::Result<runtime::CommandValue, app::ApplicationError> {
                            ++calls;
                            return runtime::CommandValue{true};
                          });

  runtime::CommandBuilder<bool> builder;
  auto first = builder.constant(runtime::InspectExistence{folio::core::RecordType::Log, id});
  auto first_value =
      builder.scope_for<runtime::InspectExistence, bool>(first, std::nullopt, [&](auto& scope) {
        return scope.require_success(scope.execute(first));
      });
  auto second = builder.constant(runtime::InspectExistence{folio::core::RecordType::Log, id});
  auto second_value =
      builder.scope_for<runtime::InspectExistence, bool>(second, std::nullopt, [&](auto& scope) {
        return scope.require_success(scope.execute(second));
      });
  auto result = builder.compute<bool>([](bool left, bool right) { return left && right; },
                                      first_value, second_value);
  builder.return_value(result);

  EXPECT_TRUE(run_program(builder.finish(), contracts));
  EXPECT_EQ(calls, 2u);
}

TEST(CommandIrTest, OrdinaryFailureCanBeHandledWhileFatalFailureIsNot) {
  const auto id = folio::core::Id::generate();
  auto ordinary = existence_contracts(
      id,
      [](runtime::AuthoritativeEffect*)
          -> folio::core::Result<runtime::CommandValue, app::ApplicationError> {
        return app::ApplicationError{
            app::ErrorCategory::TargetUnavailable, app::ErrorReason::NotFound, "ordinary", {}};
      });

  runtime::CommandBuilder<int> builder;
  auto handled = builder.recover<int>(
      [&](auto& body) {
        auto instruction =
            body.constant(runtime::InspectExistence{folio::core::RecordType::Log, id});
        auto value = body.template scope_for<runtime::InspectExistence, bool>(
            instruction, std::nullopt,
            [&](auto& scope) { return scope.require_success(scope.execute(instruction)); });
        return body.template compute<int>([](bool) { return 1; }, value);
      },
      [](auto& handler, auto error) {
        return handler.template compute<int>([](const app::ApplicationError&) { return 42; },
                                             error);
      });
  builder.return_value(handled);
  EXPECT_EQ(run_program(builder.finish(), ordinary), 42);

  auto fatal_contracts =
      existence_contracts(id,
                          [](runtime::AuthoritativeEffect*)
                              -> folio::core::Result<runtime::CommandValue, app::ApplicationError> {
                            throw std::runtime_error("fatal");
                          });
  runtime::CommandBuilder<int> fatal_builder;
  auto fatal = fatal_builder.recover<int>(
      [&](auto& body) {
        auto instruction =
            body.constant(runtime::InspectExistence{folio::core::RecordType::Log, id});
        auto value = body.template scope_for<runtime::InspectExistence, bool>(
            instruction, std::nullopt,
            [&](auto& scope) { return scope.require_success(scope.execute(instruction)); });
        return body.template compute<int>([](bool) { return 1; }, value);
      },
      [](auto& handler, auto error) {
        return handler.template compute<int>([](const app::ApplicationError&) { return 42; },
                                             error);
      });
  fatal_builder.return_value(fatal);
  EXPECT_THROW(run_program(fatal_builder.finish(), fatal_contracts), std::runtime_error);
}

TEST(CommandIrTest, InstructionEffectsRemainVisibleWhenBusinessResultFails) {
  const auto id = folio::core::Id::generate();
  auto contracts =
      existence_contracts(id,
                          [](runtime::AuthoritativeEffect* effect)
                              -> folio::core::Result<runtime::CommandValue, app::ApplicationError> {
                            EXPECT_NE(effect, nullptr);
                            effect->status = app::AuthoritativeChangeStatus::Applied;
                            return app::ApplicationError{app::ErrorCategory::InternalFailure,
                                                         app::ErrorReason::UnexpectedFailure,
                                                         "after effect",
                                                         {}};
                          });
  folio::application::internal::HandlerTestAccess::plan(*contracts) =
      [base = folio::application::internal::HandlerTestAccess::plan(*contracts),
       id](const runtime::Command& command, const runtime::ExecutionContext& context) {
        auto plan = base(command, context);
        if (auto* value = std::get_if<runtime::InstructionPlan>(&plan))
          value->initial_effect = app::MutationEvidence{
              id, {}, {}, {{app::MutationStep::WriteEntry, app::StepObservation::NotAttempted}}};
        return plan;
      };

  runtime::TestRequestCoordinator coordinator(2, 1, {}, {}, {}, contracts);
  std::optional<int> business;
  auto builder = [&] {
    runtime::CommandBuilder<int> b;
    auto instruction = b.constant(runtime::InspectExistence{folio::core::RecordType::Log, id});
    auto outcome =
        b.scope_for<runtime::InspectExistence, bool>(instruction, std::nullopt, [&](auto& scope) {
          return scope.require_success(scope.execute(instruction));
        });
    auto value = b.compute<int>([](bool) { return 7; }, outcome);
    b.return_value(value);
    return b.finish();
  }();
  auto ticket = coordinator.submit<int>({}, {}, std::move(builder),
                                        [&](runtime::ProcessCompletion<int> completion) {
                                          EXPECT_EQ(completion.effects.size(), 1u);
                                          if (auto* value = std::get_if<int>(&completion.business))
                                            business = *value;
                                          return empty_result();
                                        });
  coordinator.drain();
  EXPECT_FALSE(business);
  ASSERT_TRUE(ticket->effects);
  ASSERT_EQ(ticket->effects->size(), 1u);
  EXPECT_EQ(ticket->effects->front().status, app::AuthoritativeChangeStatus::Applied);
}

TEST(CommandIrTest, ConcurrentProcessesOwnIndependentValueStores) {
  runtime::TestRequestCoordinator coordinator(4, 2);
  std::atomic<int> completed = 0;
  auto submit = [&](int input) {
    runtime::CommandBuilder<int> builder;
    auto value = builder.constant(input);
    auto result = builder.compute<int>([](int number) { return number * number; }, value);
    builder.return_value(result);
    return coordinator.submit<int>({}, {}, builder.finish(),
                                   [&, input](runtime::ProcessCompletion<int> completion) {
                                     if (auto* result = std::get_if<int>(&completion.business)) {
                                       EXPECT_EQ(*result, input * input);
                                       ++completed;
                                     }
                                     return empty_result();
                                   });
  };
  auto one = submit(3);
  auto two = submit(5);
  coordinator.drain();
  EXPECT_EQ(completed, 2);
  EXPECT_FALSE(one->exception);
  EXPECT_FALSE(two->exception);
}

TEST(CommandIrTest, ProcessStepBudgetAcceptsBoundaryAndRejectsOverflow) {
  auto program = [](std::size_t steps) {
    runtime::CommandBuilder<int> builder;
    auto value = builder.constant(0);
    for (std::size_t index = 1; index < steps; ++index)
      value = builder.compute<int>([](int current) { return current + 1; }, value);
    builder.return_value(value);
    return builder.finish();
  };

  auto accepted = run_captured<int>(program(256));
  ASSERT_TRUE(accepted.business);
  ASSERT_TRUE(std::holds_alternative<int>(*accepted.business));
  EXPECT_EQ(std::get<int>(*accepted.business), 255);

  auto rejected = run_captured<int>(program(257));
  ASSERT_TRUE(rejected.business);
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(*rejected.business));
  EXPECT_EQ(std::get<app::ApplicationError>(*rejected.business).reason,
            app::ErrorReason::ResourceLimit);
}

TEST(CommandIrTest, InvocationDepthAcceptsBoundaryAndRejectsOverflow) {
  auto program = [](unsigned depth) {
    runtime::CommandBuilder<int> builder;
    using Definition = runtime::CommandDefinition<int, int>;
    auto next = std::make_shared<Definition>(
        [](runtime::CommandBuilder<int>& target, runtime::ValueRef<int> input) {
          return target.template compute<int>([](int value) { return value; }, input);
        });
    std::vector<std::shared_ptr<Definition>> retained;
    retained.reserve(depth);
    for (unsigned index = 0; index < depth; ++index) {
      auto child = next;
      auto definition = std::make_shared<Definition>(
          [child](runtime::CommandBuilder<int>& target, runtime::ValueRef<int> input) {
            return target.call(*child, input);
          });
      retained.push_back(definition);
      next = definition;
    }
    auto value = builder.call(*next, builder.constant(1));
    builder.return_value(value);
    return builder.finish();
  };

  std::optional<unsigned> first_rejection;
  for (unsigned depth = 1; depth <= 20; ++depth) {
    auto captured = run_captured<int>(program(depth));
    ASSERT_TRUE(captured.business);
    if (auto* error = std::get_if<app::ApplicationError>(&*captured.business)) {
      EXPECT_EQ(error->reason, app::ErrorReason::ResourceLimit);
      first_rejection = depth;
      break;
    }
    ASSERT_TRUE(std::holds_alternative<int>(*captured.business));
    EXPECT_EQ(std::get<int>(*captured.business), 1);
  }
  ASSERT_TRUE(first_rejection);
  EXPECT_GT(*first_rejection, 1u);

  auto beyond = run_captured<int>(program(*first_rejection + 1));
  ASSERT_TRUE(beyond.business);
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(*beyond.business));
  EXPECT_EQ(std::get<app::ApplicationError>(*beyond.business).reason,
            app::ErrorReason::ResourceLimit);
}

TEST(CommandIrTest, AuthoritativeEffectBudgetAcceptsBoundaryAndRejectsOverflow) {
  const auto id = folio::core::Id::generate();
  auto effectful_contracts = [&] {
    auto contracts = existence_contracts(id);
    auto base = folio::application::internal::HandlerTestAccess::plan(*contracts);
    folio::application::internal::HandlerTestAccess::plan(*contracts) =
        [base, id](const runtime::Command& command, const runtime::ExecutionContext& context) {
          auto plan = base(command, context);
          if (auto* value = std::get_if<runtime::InstructionPlan>(&plan))
            value->initial_effect = app::MutationEvidence{
                id, {}, {}, {{app::MutationStep::WriteEntry, app::StepObservation::NotAttempted}}};
          return plan;
        };
    return contracts;
  }();

  auto program = [&](std::size_t effect_count) {
    runtime::CommandBuilder<int> builder;
    auto instruction =
        builder.constant(runtime::InspectExistence{folio::core::RecordType::Log, id});
    auto result = builder.template scope<int>(
        {runtime::entry_resource(id.to_string(), runtime::ResourceAccess::Read)},
        runtime::RequestPurpose::Access, [&](auto& body) {
          std::optional<runtime::ValueRef<runtime::InstructionResult<bool>>> last;
          for (std::size_t index = 0; index < effect_count; ++index)
            last = body.execute(instruction);
          auto success = body.require_success(*last);
          return body.template compute<int>([](bool) { return 1; }, success);
        });
    builder.return_value(result);
    return builder.finish();
  };

  auto accepted = run_captured<int>(program(64), effectful_contracts);
  ASSERT_TRUE(accepted.business);
  EXPECT_TRUE(std::holds_alternative<int>(*accepted.business));
  EXPECT_EQ(accepted.effects.size(), 64u);

  auto rejected = run_captured<int>(program(65), effectful_contracts);
  ASSERT_TRUE(rejected.business);
  ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(*rejected.business));
  EXPECT_EQ(std::get<app::ApplicationError>(*rejected.business).reason,
            app::ErrorReason::ResourceLimit);
  EXPECT_EQ(rejected.effects.size(), 64u);
}

TEST(CommandIrTest, CheckedExecutionRejectsMissingOrInsufficientReservationCoverage) {
  const auto id = folio::core::Id::generate();
  struct Case {
    runtime::ResourceSet required;
    runtime::ResourceSet granted;
    runtime::RequestPurpose purpose;
    runtime::RequestPurpose scope_purpose;
    bool use_scope;
    app::ErrorReason reason;
  };
  const runtime::ResourceRequirement entry_write =
      runtime::entry_resource(id.to_string(), runtime::ResourceAccess::Write);
  const runtime::ResourceRequirement entry_read =
      runtime::entry_resource(id.to_string(), runtime::ResourceAccess::Read);
  const runtime::ResourceRequirement placement_write{
      {runtime::ResourceKind::Placement, id.to_string()}, runtime::ResourceAccess::Write};
  const runtime::ResourceRequirement ownership_write{{runtime::ResourceKind::Ownership, {}},
                                                     runtime::ResourceAccess::Write};
  const std::vector<Case> cases{
      {{entry_write},
       {},
       runtime::RequestPurpose::Access,
       runtime::RequestPurpose::Access,
       false,
       app::ErrorReason::InvalidReservation},
      {{entry_write},
       {entry_read},
       runtime::RequestPurpose::Access,
       runtime::RequestPurpose::Access,
       true,
       app::ErrorReason::DependenciesChanged},
      {{entry_write},
       {},
       runtime::RequestPurpose::Access,
       runtime::RequestPurpose::Access,
       true,
       app::ErrorReason::InvalidReservation},
      {{entry_write},
       {runtime::entry_resource("another-entry", runtime::ResourceAccess::Write)},
       runtime::RequestPurpose::Access,
       runtime::RequestPurpose::Access,
       true,
       app::ErrorReason::DependenciesChanged},
      {{placement_write},
       {},
       runtime::RequestPurpose::Access,
       runtime::RequestPurpose::Access,
       true,
       app::ErrorReason::InvalidReservation},
      {{ownership_write},
       {},
       runtime::RequestPurpose::Access,
       runtime::RequestPurpose::Access,
       true,
       app::ErrorReason::InvalidReservation},
      {{entry_write},
       {entry_write},
       runtime::RequestPurpose::Mutation,
       runtime::RequestPurpose::Access,
       true,
       app::ErrorReason::DependenciesChanged},
  };

  for (const auto& test : cases) {
    auto contracts = existence_contracts(id);
    folio::application::internal::HandlerTestAccess::plan(*contracts) =
        [required = test.required, purpose = test.purpose](const runtime::Command& command,
                                                           const runtime::ExecutionContext&)
        -> folio::core::Result<runtime::InstructionPlan, app::ApplicationError> {
      if (!std::holds_alternative<runtime::InspectExistence>(command))
        return runtime::process_error("unexpected instruction");
      return runtime::InstructionPlan{required, purpose, std::nullopt, false};
    };
    runtime::CommandBuilder<int> builder;
    auto instruction =
        builder.constant(runtime::InspectExistence{folio::core::RecordType::Log, id});
    auto value = test.use_scope
                     ? builder.template scope<int>(test.granted, test.scope_purpose,
                                                   [&](auto& scope) {
                                                     auto outcome = scope.execute(instruction);
                                                     auto success = scope.require_success(outcome);
                                                     return scope.template compute<int>(
                                                         [](bool) { return 1; }, success);
                                                   })
                     : builder.template recover<int>(
                           [&](auto& body) {
                             auto outcome = body.execute(instruction);
                             auto success = body.require_success(outcome);
                             return body.template compute<int>([](bool) { return 1; }, success);
                           },
                           [](auto& handler, auto error) {
                             return handler.template compute<int>(
                                 [](const app::ApplicationError&) { return 0; }, error);
                           });
    builder.return_value(value);
    auto captured = run_captured<int>(builder.finish(), contracts);
    if (test.use_scope) {
      ASSERT_TRUE(captured.business);
      ASSERT_TRUE(std::holds_alternative<app::ApplicationError>(*captured.business));
      EXPECT_EQ(std::get<app::ApplicationError>(*captured.business).reason, test.reason);
    } else {
      ASSERT_TRUE(captured.business);
      EXPECT_EQ(std::get<int>(*captured.business), 0);
    }
  }
}

TEST(CommandIrTest, RejectsForeignReferencesInEveryPreviouslyUncheckedOverload) {
  runtime::CommandBuilder<int> other;
  auto instruction_result = other.constant(runtime::InstructionResult<int>{1, {}});
  auto result = other.constant(folio::core::Result<int, app::ApplicationError>{1});
  auto command = other.constant(runtime::Command{
      runtime::InspectExistence{folio::core::RecordType::Document, folio::core::Id::generate()}});
  runtime::CommandBuilder<int> builder;
  EXPECT_THROW(builder.require_success(instruction_result), std::invalid_argument);
  EXPECT_THROW(builder.require_success(result), std::invalid_argument);
  EXPECT_THROW(
      builder.scope_for<int>(command, std::nullopt, [](auto& body) { return body.constant(1); }),
      std::invalid_argument);
}

TEST(CommandIrTest, RejectsEscapedBranchAndSiblingValues) {
  runtime::CommandBuilder<int> builder;
  std::optional<runtime::ValueRef<int>> escaped;
  auto conditional = builder.if_<int>(
      builder.constant(true),
      [&](auto& branch) {
        auto value = branch.constant(7);
        escaped = value;
        return value;
      },
      [&](auto& branch) {
        EXPECT_THROW(branch.template compute<int>([](int v) { return v; }, *escaped),
                     std::invalid_argument);
        return branch.constant(8);
      });
  EXPECT_THROW(builder.return_value(*escaped), std::invalid_argument);
  builder.return_value(conditional);
  EXPECT_EQ(run_program(builder.finish()), 7);
}

TEST(CommandIrTest, RuntimeRejectsUninitializedAndIncorrectSlotTypes) {
  runtime::ValueStore values(std::vector<std::type_index>{typeid(int)});
  EXPECT_THROW(values.get_slot<int>(0), std::logic_error);
  EXPECT_THROW(values.set_slot(0, runtime::RuntimeValue{std::string{"wrong"}}), std::logic_error);
  values.set(0, 9);
  EXPECT_EQ(values.get_slot<int>(0), 9);
  EXPECT_THROW(values.get_slot<std::string>(0), std::logic_error);
  EXPECT_THROW(values.get_slot<int>(1), std::logic_error);
}

TEST(CommandIrTest, OneImmutableProgramSupportsRepeatedAndConcurrentProcesses) {
  runtime::CommandBuilder<std::string> builder;
  auto original = builder.constant(std::string{"retained"});
  auto result = builder.compute<std::string>(
      [counter = 0](const std::string& value) mutable { return value + std::to_string(++counter); },
      original);
  builder.return_value(result);
  auto program = builder.finish();
  EXPECT_THROW(builder.constant(3), std::logic_error);
  EXPECT_THROW(builder.finish(), std::logic_error);
  EXPECT_EQ(run_program(program), "retained1");
  EXPECT_EQ(run_program(program), "retained1");
  runtime::TestRequestCoordinator coordinator(4, 2);
  std::atomic<unsigned> completed = 0;
  for (int index = 0; index != 4; ++index) {
    ASSERT_TRUE(coordinator.submit<std::string>({}, {}, program, [&](auto completion) {
      EXPECT_EQ(std::get<std::string>(completion.business), "retained1");
      ++completed;
      return empty_result();
    }));
  }
  coordinator.drain();
  EXPECT_EQ(completed, 4u);
}

TEST(CommandIrTest, ReturningOuterValuesAndUnwrappingDoNotConsumeTheirInputs) {
  runtime::CommandBuilder<std::string> builder;
  auto outer = builder.constant(std::string{"outer"});
  runtime::CommandDefinition<std::string, std::string> identity{
      [](auto&, auto argument) { return argument; }};
  auto first = builder.call(identity, outer);
  auto second = builder.call(identity, outer);
  auto result = builder.compute<std::string>(
      [](const auto& a, const auto& b, const auto& c) { return a + b + c; }, first, second, outer);
  builder.return_value(result);
  EXPECT_EQ(run_program(builder.finish()), "outerouterouter");

  runtime::CommandBuilder<std::string> unwrap;
  auto outcome = unwrap.constant(runtime::InstructionResult<std::string>{std::string{"value"}, {}});
  auto a = unwrap.require_success(outcome);
  auto b = unwrap.require_success(outcome);
  unwrap.return_value(
      unwrap.compute<std::string>([](const auto& a, const auto& b) { return a + b; }, a, b));
  EXPECT_EQ(run_program(unwrap.finish()), "valuevalue");
}

TEST(CommandIrTest, ResultValuedComputationsKeepTheirDeclaredType) {
  using Result = folio::core::Result<int, app::ApplicationError>;
  runtime::CommandBuilder<int> builder;
  auto result = builder.compute<Result>([]() -> Result { return 42; });
  builder.return_value(builder.require_success(result));
  EXPECT_EQ(run_program(builder.finish()), 42);
}

TEST(CommandIrTest, LoopConstantsAndChildReturnsAreFreshEachIteration) {
  runtime::CommandBuilder<std::string> builder;
  auto result = builder.bounded_loop<int, std::string>(
      3, builder.constant(0),
      [](auto& body, auto state) {
        auto text = body.constant(std::string{"loop"});
        return body.template if_<runtime::LoopSignal>(
            body.template compute<bool>([](int i) { return i == 2; }, state),
            [&](auto& done) { return done.loop_break(text); },
            [&](auto& again) {
              return again.loop_continue(
                  again.template compute<int>([](int i) { return i + 1; }, state));
            });
      },
      runtime::process_error("exhausted"));
  builder.return_value(result);
  auto program = builder.finish();
  EXPECT_EQ(run_program(program), "loop");
  EXPECT_EQ(run_program(program), "loop");
}

namespace {
template <class T>
concept HasUncheckedHandle =
    requires(T& owner, runtime::OperationRequest request) { owner.handle(request); };
template <class T>
concept HasUncheckedMutation = requires(T& owner, runtime::OperationRequest request) {
  owner.handle(request, runtime::Session{});
};
template <class T>
concept HasUncheckedAdmission =
    requires(T& owner, runtime::RequestCoordinator::Action action) { owner.admit(action); };
template <class T>
concept HasUncheckedContract = requires(T& contracts) { contracts.execute; };
template <class T>
concept HasUncheckedRefresh =
    requires(T& maintenance, folio::core::storage::CatalogCoordinator& coordinator) {
      maintenance.refresh(coordinator, app::RefreshScope{});
    };
static_assert(!HasUncheckedHandle<runtime::AccessOrchestrator>);
static_assert(!HasUncheckedMutation<runtime::MutationOrchestrator>);
static_assert(!HasUncheckedAdmission<runtime::RequestCoordinator>);
static_assert(!HasUncheckedContract<runtime::InstructionContracts>);
static_assert(!HasUncheckedRefresh<runtime::CatalogMaintenance>);
} // namespace

TEST(CommandIrTest, RecoveryErrorsAndLoopStateCannotEscapeTheirRegions) {
  runtime::CommandBuilder<int> builder;
  std::optional<runtime::ValueRef<app::ApplicationError>> escaped_error;
  auto recovered = builder.recover<int>([](auto& body) { return body.constant(1); },
                                        [&](auto& handler, auto error) {
                                          escaped_error = error;
                                          return handler.constant(2);
                                        });
  EXPECT_THROW(builder.compute<int>([](const app::ApplicationError&) { return 0; }, *escaped_error),
               std::invalid_argument);
  std::optional<runtime::ValueRef<int>> escaped_state;
  auto looped = builder.bounded_loop<int, int>(
      1, recovered,
      [&](auto& body, auto state) {
        escaped_state = state;
        return body.loop_break(state);
      },
      runtime::process_error("exhausted"));
  EXPECT_THROW(builder.return_value(*escaped_state), std::invalid_argument);
  builder.return_value(looped);
  EXPECT_EQ(run_program(builder.finish()), 1);
}
