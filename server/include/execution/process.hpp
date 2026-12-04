#pragma once

#include "execution/command.hpp"
#include "execution/journal_instructions.hpp"
#include "execution/command_ir.hpp"
#include <folio/application/mutation.hpp>
#include <coroutine>
#include <exception>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>

namespace folio::application::internal {

template <class T> struct ProcessCompletion {
  core::Result<T, ApplicationError> business;
  std::vector<AuthoritativeEffect> effects;
  std::vector<JournalEffect> journal_effects;
};
struct ProcessState {
  enum class Slot { None, Pending, Granted };
  Slot slot = Slot::None;
  ResourceSet requested;
  ResourceSet granted;
  RequestPurpose purpose = RequestPurpose::Access;
  std::optional<ApplicationError> grant_error;
  std::coroutine_handle<> current;
  std::exception_ptr fatal;
  std::function<std::exception_ptr()> system_failure;
  std::function<void()> release;
  std::vector<AuthoritativeEffect> effects;
  std::vector<JournalEffect> journal_effects;
  unsigned steps = 0;
  unsigned reservation_generation = 0;
  unsigned depth = 1;
  bool fatal_reported = false;
};
inline void check_process_safety(ProcessState& state) {
  if (!state.fatal && state.system_failure) state.fatal = state.system_failure();
  if (state.fatal) std::rethrow_exception(state.fatal);
}
[[noreturn]] inline void fail_process_safety(ProcessState& state, const char* message) {
  state.fatal = std::make_exception_ptr(std::logic_error(message));
  std::rethrow_exception(state.fatal);
}
inline ApplicationError process_error(ErrorReason reason, std::string message) {
  return {ErrorCategory::InvalidRequest, reason, std::move(message), {}};
}
inline ApplicationError process_error(std::string message) {
  return process_error(ErrorReason::InvalidMutation, std::move(message));
}
inline ResourceSet instruction_resources(const InstructionPlan& plan) {
  auto resources = plan.resources;
  if (plan.purpose != RequestPurpose::Access) resources.push_back(writer_permit());
  return normalize_resources(std::move(resources));
}
inline bool purpose_covers(RequestPurpose granted, RequestPurpose required) {
  if (required == RequestPurpose::Access) return true;
  if (granted == required || granted == RequestPurpose::Recovery) return true;
  return required == RequestPurpose::Check && granted == RequestPurpose::Refresh;
}
class Reservation {
public:
  Reservation(const Reservation&) = delete;
  Reservation& operator=(const Reservation&) = delete;
  Reservation(Reservation&& other) noexcept
      : state_(std::exchange(other.state_, nullptr)), contracts_(std::move(other.contracts_)),
        generation_(other.generation_) {}
  Reservation& operator=(Reservation&& other) noexcept {
    if (this != &other) {
      end();
      state_ = std::exchange(other.state_, nullptr);
      contracts_ = std::move(other.contracts_);
      generation_ = other.generation_;
    }
    return *this;
  }
  ~Reservation() { end(); }

private:
  friend class ProcessEnvironment;
  bool belongs_to(const ProcessState* state) const noexcept {
    return state_ && state_ == state && state_->slot == ProcessState::Slot::Granted;
  }
  explicit Reservation(ProcessState* state, std::shared_ptr<const InstructionContracts> contracts)
      : state_(state), contracts_(std::move(contracts)),
        generation_(state->reservation_generation) {}
  void end() noexcept {
    if (!state_) return;
    auto* state = std::exchange(state_, nullptr);
    try {
      if (contracts_ && contracts_->abandon_move) {
        for (auto& effect : state->effects) {
          if (effect.move_publication && !effect.move_finished &&
              effect.reservation_generation == generation_) {
            contracts_->abandon_move(effect);
            effect.move_finished = true;
          }
        }
      }
    } catch (...) {
      if (!state->fatal) state->fatal = std::current_exception();
    }
    try {
      state->release();
    } catch (...) {
      if (!state->fatal) state->fatal = std::current_exception();
    }
  }
  ProcessState* state_ = nullptr;
  std::shared_ptr<const InstructionContracts> contracts_;
  unsigned generation_ = 0;
};

template <class T> class Process {
public:
  struct promise_type {
    ProcessState* state = nullptr;
    std::coroutine_handle<> continuation;
    std::optional<core::Result<T, ApplicationError>> result;
    Process get_return_object() {
      return Process{std::coroutine_handle<promise_type>::from_promise(*this)};
    }
    std::suspend_always initial_suspend() noexcept { return {}; }
    struct Final {
      bool await_ready() noexcept { return false; }
      std::coroutine_handle<> await_suspend(std::coroutine_handle<promise_type> frame) noexcept {
        auto& promise = frame.promise();
        if (promise.continuation) {
          promise.state->current = promise.continuation;
          return promise.continuation;
        }
        return std::noop_coroutine();
      }
      void await_resume() noexcept {}
    };
    Final final_suspend() noexcept { return {}; }
    void return_value(T value) { result.emplace(std::move(value)); }
    void return_value(ApplicationError error) { result.emplace(std::move(error)); }
    void return_value(core::Result<T, ApplicationError> value) { result.emplace(std::move(value)); }
    void unhandled_exception() noexcept {
      if (state) state->fatal = std::current_exception();
    }
  };
  using Handle = std::coroutine_handle<promise_type>;
  explicit Process(Handle frame) : frame_(frame) {}
  Process(Process&& other) noexcept : frame_(std::exchange(other.frame_, {})) {}
  Process(const Process&) = delete;
  ~Process() {
    if (frame_) frame_.destroy();
  }
  Handle frame() const { return frame_; }
  struct Awaiter {
    Handle child;
    ProcessState* state;
    bool started = false;
    bool await_ready() noexcept {
      started = state->depth < 16;
      return !started;
    }
    std::coroutine_handle<> await_suspend(std::coroutine_handle<> parent) {
      ++state->depth;
      child.promise().state = state;
      child.promise().continuation = parent;
      state->current = child;
      return child;
    }
    core::Result<T, ApplicationError> await_resume() {
      if (!started)
        return process_error(ErrorReason::ResourceLimit, "Process nesting limit exceeded");
      --state->depth;
      check_process_safety(*state);
      if (!child.promise().result) throw std::logic_error("Process returned no result");
      return std::move(*child.promise().result);
    }
  };

private:
  Handle frame_;
};
class ProcessEnvironment {
public:
  explicit ProcessEnvironment(ProcessState& state) : state_(state) {}
  ProcessEnvironment(ProcessState& state, ExecutionContext context,
                     std::shared_ptr<const InstructionContracts> contracts)
      : state_(state), context_(std::move(context)), contracts_(std::move(contracts)) {}
  struct ReserveAwaiter {
    ProcessState* state;
    ResourceSet requirements;
    RequestPurpose purpose;
    std::optional<ApplicationError> error;
    std::shared_ptr<const InstructionContracts> contracts;
    bool await_ready() {
      check_process_safety(*state);
      if (error) return true;
      if (state->slot != ProcessState::Slot::None)
        error = process_error(ErrorReason::InvalidReservation,
                              "A Reservation is already active or pending");
      else if (++state->steps > 256)
        error = process_error(ErrorReason::ResourceLimit, "Process step limit exceeded");
      else {
        requirements = normalize_resources(std::move(requirements));
        if (requirements.size() > 32)
          error = process_error(ErrorReason::ResourceLimit, "Resource requirement limit exceeded");
      }
      return error.has_value();
    }
    void await_suspend(std::coroutine_handle<> current) {
      state->current = current;
      state->requested = std::move(requirements);
      state->purpose = purpose;
      state->slot = ProcessState::Slot::Pending;
    }
    core::Result<Reservation, ApplicationError> await_resume() {
      check_process_safety(*state);
      if (error) return std::move(*error);
      if (state->grant_error) return std::exchange(state->grant_error, std::nullopt).value();
      if (state->slot != ProcessState::Slot::Granted)
        throw std::logic_error("Process resumed without grant");
      ++state->reservation_generation;
      return Reservation{state, contracts};
    }
  };
  [[nodiscard]] const ExecutionContext& context() const noexcept { return context_; }
  /// Counts interpreter nodes that do not already consume an instruction step.
  std::optional<ApplicationError> consume_step() {
    if (++state_.steps > 256)
      return process_error(ErrorReason::ResourceLimit, "Process step limit exceeded");
    return std::nullopt;
  }
  core::Result<InstructionPlan, ApplicationError> inspect(const Command& command) const {
    return plan(command);
  }
  ReserveAwaiter reserve(ResourceSet requirements,
                         RequestPurpose purpose = RequestPurpose::Access) {
    if (purpose != RequestPurpose::Access) requirements.push_back(writer_permit());
    return {&state_, std::move(requirements), purpose, {}, contracts_};
  }
  ReserveAwaiter reserve_for(const Command& command, ResourceSet additional = {}) {
    auto planned = plan(command);
    if (auto* error = std::get_if<ApplicationError>(&planned))
      return {&state_, {}, RequestPurpose::Access, std::move(*error), contracts_};
    auto contract = std::get<InstructionPlan>(std::move(planned));
    if (contract.composite_only)
      return {&state_,
              {},
              RequestPurpose::Access,
              process_error(ErrorReason::InvalidReservation,
                            "Composite-only Command cannot execute as a leaf instruction"),
              contracts_};
    auto requirements = instruction_resources(contract);
    requirements.insert(requirements.end(), std::make_move_iterator(additional.begin()),
                        std::make_move_iterator(additional.end()));
    return {&state_, std::move(requirements), contract.purpose, {}, contracts_};
  }
  template <class T> auto invoke(Process<T>& child) {
    return typename Process<T>::Awaiter{child.frame(), &state_};
  }
  template <Instruction I>
  InstructionResult<typename InstructionTraits<std::decay_t<I>>::Value>
  execute(const I& instruction, const Reservation& reservation) {
    auto broad = execute_command(Command{instruction}, reservation);
    using Value = typename InstructionTraits<std::decay_t<I>>::Value;
    if (auto* error = std::get_if<ApplicationError>(&broad.result))
      return {std::move(*error), broad.effect, broad.journal_effect};
    auto* command_value = std::get_if<CommandValue>(&broad.result);
    if (!command_value) throw std::logic_error("Instruction returned no typed Command value");
    auto* value = std::get_if<Value>(command_value);
    if (!value) throw std::logic_error("Instruction returned the wrong typed result");
    return {std::move(*value), broad.effect, broad.journal_effect};
  }
  InstructionResult<CommandValue> execute(const Command& command, const Reservation& reservation) {
    return execute_command(command, reservation);
  }
  template <Instruction I>
  InstructionResult<typename InstructionTraits<std::decay_t<I>>::Value>
  execute_free(const I& instruction) {
    auto broad = execute_free_command(Command{instruction});
    using Value = typename InstructionTraits<std::decay_t<I>>::Value;
    if (auto* error = std::get_if<ApplicationError>(&broad.result))
      return {std::move(*error), broad.effect, broad.journal_effect};
    auto* command_value = std::get_if<CommandValue>(&broad.result);
    if (!command_value) throw std::logic_error("Instruction returned no typed Command value");
    auto* value = std::get_if<Value>(command_value);
    if (!value) throw std::logic_error("Instruction returned the wrong typed result");
    return {std::move(*value), broad.effect, broad.journal_effect};
  }
  InstructionResult<CommandValue> execute_free(const Command& command) {
    return execute_free_command(command);
  }

private:
  InstructionResult<CommandValue> execute_command(const Command& command,
                                                  const Reservation& reservation) {
    check_process_safety(state_);
    if (!reservation.belongs_to(&state_))
      return {process_error(ErrorReason::InvalidReservation,
                            "Reservation does not belong to the executing Process"),
              std::nullopt};
    auto planned = plan(command);
    if (auto* error = std::get_if<ApplicationError>(&planned))
      return {std::move(*error), std::nullopt};
    auto contract = std::get<InstructionPlan>(std::move(planned));
    if (contract.composite_only)
      return {process_error(ErrorReason::InvalidMutation, "Command requires its Composite Process"),
              std::nullopt};
    const auto requirements = instruction_resources(contract);
    if (!covers(state_.granted, requirements) || !purpose_covers(state_.purpose, contract.purpose))
      return {process_error(ErrorReason::DependenciesChanged,
                            "Instruction requirements changed after Reservation"),
              std::nullopt};
    if (++state_.steps > 256)
      return {process_error(ErrorReason::ResourceLimit, "Process step limit exceeded"),
              std::nullopt};
    if (contract.initial_effect && state_.effects.size() >= 64)
      return {
          process_error(ErrorReason::ResourceLimit, "Process authoritative-effect limit exceeded"),
          std::nullopt};
    if ((std::holds_alternative<PersistMutation>(command) ||
         std::holds_alternative<CreateDirectoryRequest>(command)) &&
        state_.journal_effects.size() >= 64)
      return {process_error(ErrorReason::ResourceLimit, "Process Journal-evidence limit exceeded"),
              std::nullopt};
    AuthoritativeEffect* recorded = nullptr;
    if (contract.move_continuation) {
      for (auto& effect : state_.effects) {
        if (effect.move_publication == contract.move_continuation &&
            effect.reservation_generation == state_.reservation_generation) {
          recorded = &effect;
          break;
        }
      }
      if (!recorded)
        return {process_error(ErrorReason::InvalidReservation,
                              "Move continuation requires its original Process Reservation"),
                std::nullopt};
    }
    if (contract.initial_effect) {
      state_.effects.push_back(
          {state_.steps, AuthoritativeChangeStatus::Unknown, std::move(*contract.initial_effect)});
      recorded = &state_.effects.back();
      recorded->reservation_generation = state_.reservation_generation;
    }
    if (JournalInstructions::accepts(command)) return execute_journal(command);
    JournalEffect* protection = nullptr;
    if ((std::holds_alternative<PersistMutation>(command) ||
         std::holds_alternative<CreateDirectoryRequest>(command)) &&
        contracts_ && contracts_->execute) {
      state_.journal_effects.push_back(
          {state_.steps, {{}, {}, recovery::Persistence::NotPublished}, {}});
      protection = &state_.journal_effects.back();
      protection->evidence.ticket_id.reserve(36);
    }
    auto invocation = context_;
    invocation.journal = protection;
    try {
      auto result =
          contracts_ && contracts_->execute
              ? contracts_->execute(command, invocation, recorded)
              : core::Result<CommandValue, ApplicationError>{process_error(
                    ErrorReason::InvalidReservation, "Instruction contracts are unavailable")};
      check_process_safety(state_);
      if (recorded)
        return {std::move(result), *recorded,
                protection ? std::optional<JournalEffect>{*protection} : std::nullopt};
      return {std::move(result), std::nullopt};
    } catch (...) {
      if (!state_.fatal) state_.fatal = std::current_exception();
      throw;
    }
  }
  InstructionResult<CommandValue> execute_free_command(const Command& command) {
    check_process_safety(state_);
    auto planned = plan(command);
    if (auto* error = std::get_if<ApplicationError>(&planned))
      return {std::move(*error), std::nullopt};
    auto contract = std::get<InstructionPlan>(std::move(planned));
    if (contract.composite_only || contract.initial_effect ||
        !instruction_resources(contract).empty())
      return {process_error(ErrorReason::InvalidReservation, "Instruction requires a Reservation"),
              std::nullopt};
    if (++state_.steps > 256)
      return {process_error(ErrorReason::ResourceLimit, "Process step limit exceeded"),
              std::nullopt};
    if (JournalInstructions::accepts(command)) return execute_journal(command);
    if (!contracts_ || !contracts_->execute)
      return {
          process_error(ErrorReason::InvalidReservation, "Instruction contracts are unavailable"),
          std::nullopt};
    try {
      auto result = contracts_->execute(command, context_, nullptr);
      check_process_safety(state_);
      return {std::move(result), std::nullopt};
    } catch (...) {
      if (!state_.fatal) state_.fatal = std::current_exception();
      throw;
    }
  }
  InstructionResult<CommandValue> execute_journal(const Command& command) {
    if (state_.journal_effects.size() >= 64)
      return {process_error(ErrorReason::ResourceLimit, "Process Journal-evidence limit exceeded"),
              std::nullopt, std::nullopt};
    state_.journal_effects.push_back(
        {state_.steps, JournalInstructions::initial_evidence(command), {}});
    auto& retained = state_.journal_effects.back();
    retained.evidence.ticket_id.reserve(36);
    try {
      if (std::holds_alternative<OpenJournalTicket>(command))
        retained.evidence.persistence = recovery::Persistence::NotPublished;
      const bool guarded = JournalInstructions::requires_business_contract(command) && contracts_ &&
                           static_cast<bool>(contracts_->validate_journal);
      if (guarded) {
        auto checked = contracts_->validate_journal(command, context_);
        check_process_safety(state_);
        if (auto* error = std::get_if<ApplicationError>(&checked))
          return {*error, std::nullopt, retained};
      }
      auto result = JournalInstructions::execute(command, retained, guarded);
      check_process_safety(state_);
      return {std::move(result), std::nullopt, retained};
    } catch (...) {
      if (!state_.fatal) state_.fatal = std::current_exception();
      throw;
    }
  }
  core::Result<InstructionPlan, ApplicationError> plan(const Command& command) const {
    if (std::holds_alternative<DiscoverRecoveryTicket>(command)) {
      InstructionPlan plan;
      plan.purpose = RequestPurpose::Recovery;
      plan.resources.push_back({{ResourceKind::Ownership, {}}, ResourceAccess::Write});
      return plan;
    }
    if (JournalInstructions::accepts(command) &&
        (!JournalInstructions::requires_business_contract(command) || !contracts_ ||
         !contracts_->plan))
      return InstructionPlan{};
    if (!contracts_ || !contracts_->plan)
      return process_error(ErrorReason::InvalidReservation,
                           "Instruction contracts are unavailable");
    auto result = contracts_->plan(command, context_);
    if (auto* error = std::get_if<ApplicationError>(&result)) return std::move(*error);
    auto& plan = std::get<InstructionPlan>(result);
    if (instruction_resources(plan).size() > 32)
      return process_error(ErrorReason::ResourceLimit, "Resource requirement limit exceeded");
    return std::move(plan);
  }
  ProcessState& state_;
  ExecutionContext context_;
  std::shared_ptr<const InstructionContracts> contracts_;
};

namespace detail {
inline Process<RuntimeValue> evaluate_command_block(const CommandProgramState& program,
                                                    IrBlockIndex block, ValueStore& values,
                                                    ProcessEnvironment& environment,
                                                    const Reservation* reservation) {
  for (const auto& node : program.blocks.at(block).nodes) {
    if (const auto* compute = std::get_if<ComputeNode>(&node)) {
      if (auto error = environment.consume_step()) co_return std::move(*error);
      auto computation = compute->compute;
      auto value = computation(values);
      if (auto* error = std::get_if<ApplicationError>(&value)) co_return std::move(*error);
      values.set_slot(compute->output, std::move(std::get<RuntimeValue>(value)));
      continue;
    }

    if (const auto* instruction = std::get_if<InstructionNode>(&node)) {
      auto command = instruction->command(values);
      if (auto* error = std::get_if<ApplicationError>(&command)) co_return std::move(*error);
      const auto& value = std::get<Command>(command);
      auto planned = environment.inspect(value);
      if (auto* error = std::get_if<ApplicationError>(&planned)) co_return std::move(*error);
      auto plan = std::get<InstructionPlan>(std::move(planned));
      const auto requirements = instruction_resources(plan);
      InstructionResult<CommandValue> result;
      if (requirements.empty() && plan.purpose == RequestPurpose::Access) {
        result = environment.execute_free(value);
      } else if (reservation) {
        result = environment.execute(value, *reservation);
      } else {
        co_return process_error(ErrorReason::InvalidReservation,
                                "Instruction requires a Resource Scope");
      }
      values.set_slot(instruction->output, instruction->pack(result));
      continue;
    }

    if (const auto* scope = std::get_if<ScopeNode>(&node)) {
      ResourceSet resources = scope->resources;
      RequestPurpose purpose = scope->purpose;
      if (scope->instruction) {
        auto command = scope->instruction(values);
        if (auto* error = std::get_if<ApplicationError>(&command)) co_return std::move(*error);
        auto planned = environment.inspect(std::get<Command>(command));
        if (auto* error = std::get_if<ApplicationError>(&planned)) co_return std::move(*error);
        auto plan = std::get<InstructionPlan>(std::move(planned));
        resources = instruction_resources(plan);
        purpose = plan.purpose;
      }
      if (scope->additional_resources) {
        const auto& additional = values.get_slot<ResourceSet>(*scope->additional_resources);
        resources.insert(resources.end(), additional.begin(), additional.end());
      }
      resources = normalize_resources(std::move(resources));
      if (resources.empty() && purpose == RequestPurpose::Access) {
        auto child = evaluate_command_block(program, scope->body, values, environment, nullptr);
        auto value = co_await environment.invoke(child);
        if (auto* error = std::get_if<ApplicationError>(&value)) co_return std::move(*error);
        auto& child_value = std::get<RuntimeValue>(value);
        if (child_value.type() != scope->output_type)
          throw std::logic_error("Resource Scope returned the wrong IR value type");
        values.set_slot(scope->output, std::move(child_value));
        continue;
      }
      auto granted = co_await environment.reserve(std::move(resources), purpose);
      if (auto* error = std::get_if<ApplicationError>(&granted)) co_return std::move(*error);
      auto held = std::get<Reservation>(std::move(granted));
      auto child = evaluate_command_block(program, scope->body, values, environment, &held);
      auto value = co_await environment.invoke(child);
      if (auto* error = std::get_if<ApplicationError>(&value)) co_return std::move(*error);
      auto& child_value = std::get<RuntimeValue>(value);
      if (child_value.type() != scope->output_type)
        throw std::logic_error("Resource Scope returned the wrong IR value type");
      values.set_slot(scope->output, std::move(child_value));
      continue;
    }

    if (const auto* conditional = std::get_if<ConditionalNode>(&node)) {
      if (auto error = environment.consume_step()) co_return std::move(*error);
      const auto condition = values.get_slot<bool>(conditional->condition);
      const auto branch = condition ? conditional->then_block : conditional->else_block;
      auto child = evaluate_command_block(program, branch, values, environment, reservation);
      auto value = co_await environment.invoke(child);
      if (auto* error = std::get_if<ApplicationError>(&value)) co_return std::move(*error);
      auto& child_value = std::get<RuntimeValue>(value);
      if (child_value.type() != conditional->output_type)
        throw std::logic_error("Conditional returned the wrong IR value type");
      values.set_slot(conditional->output, std::move(child_value));
      continue;
    }

    if (const auto* call = std::get_if<CallNode>(&node)) {
      if (auto error = environment.consume_step()) co_return std::move(*error);
      auto child = evaluate_command_block(program, call->callee, values, environment, reservation);
      auto value = co_await environment.invoke(child);
      if (auto* error = std::get_if<ApplicationError>(&value)) co_return std::move(*error);
      auto& child_value = std::get<RuntimeValue>(value);
      if (child_value.type() != call->output_type)
        throw std::logic_error("Composite Command returned the wrong IR value type");
      values.set_slot(call->output, std::move(child_value));
      continue;
    }

    if (const auto* recover = std::get_if<RecoverNode>(&node)) {
      if (auto error = environment.consume_step()) co_return std::move(*error);
      auto body = evaluate_command_block(program, recover->body, values, environment, reservation);
      auto value = co_await environment.invoke(body);
      if (auto* error = std::get_if<ApplicationError>(&value)) {
        values.set_slot(recover->error, RuntimeValue{std::move(*error)});
        auto handler =
            evaluate_command_block(program, recover->handler, values, environment, reservation);
        auto handled = co_await environment.invoke(handler);
        if (auto* handler_error = std::get_if<ApplicationError>(&handled))
          co_return std::move(*handler_error);
        auto& handled_value = std::get<RuntimeValue>(handled);
        if (handled_value.type() != recover->output_type)
          throw std::logic_error("Command error handler returned the wrong IR value type");
        values.set_slot(recover->output, std::move(handled_value));
      } else {
        auto& body_value = std::get<RuntimeValue>(value);
        if (body_value.type() != recover->output_type)
          throw std::logic_error("Recovered Command returned the wrong IR value type");
        values.set_slot(recover->output, std::move(body_value));
      }
      continue;
    }

    if (const auto* loop = std::get_if<LoopNode>(&node)) {
      bool completed = false;
      for (std::uint32_t iteration = 0; iteration != loop->maximum_iterations; ++iteration) {
        if (auto error = environment.consume_step()) co_return std::move(*error);
        auto child = evaluate_command_block(program, loop->body, values, environment, reservation);
        auto value = co_await environment.invoke(child);
        if (auto* error = std::get_if<ApplicationError>(&value)) co_return std::move(*error);
        auto signal = std::get<RuntimeValue>(std::move(value)).take<LoopSignal>();
        if (signal.finished) {
          if (signal.value.type() != loop->output_type)
            throw std::logic_error("Bounded loop returned the wrong result type");
          values.set_slot(loop->output, std::move(signal.value));
          completed = true;
          break;
        }
        if (signal.value.type() != loop->state_type)
          throw std::logic_error("Bounded loop carried the wrong state type");
        values.set_slot(loop->state, std::move(signal.value));
      }
      if (!completed) co_return loop->exhausted;
      continue;
    }

    if (const auto* result = std::get_if<ReturnNode>(&node))
      co_return values.copy_slot(result->value);
    if (const auto* error = std::get_if<ReturnErrorNode>(&node)) co_return error->error;
    throw std::logic_error("Unknown Command IR node");
  }
  throw std::logic_error("Command IR block has no return");
}
} // namespace detail

/// The coroutine is a generic IR interpreter. Business ordering and dependencies
/// remain in the immutable Command program rather than in this function.
template <class Result>
Process<Result> run_command_program(CommandProgram<Result> program,
                                    ProcessEnvironment& environment) {
  const auto& state = program.state();
  ValueStore values(state.slot_types);
  auto root = detail::evaluate_command_block(state, state.root, values, environment, nullptr);
  auto result = co_await environment.invoke(root);
  if (auto* error = std::get_if<ApplicationError>(&result)) co_return std::move(*error);
  co_return std::get<RuntimeValue>(std::move(result)).template take<Result>();
}
} // namespace folio::application::internal
