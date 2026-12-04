#pragma once

#include "execution/command.hpp"

#include <any>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <typeindex>
#include <utility>
#include <variant>
#include <vector>

namespace folio::application::internal {

using IrBlockIndex = std::uint32_t;
using IrSlotIndex = std::uint32_t;

template <class T> class CommandBuilder;

/// In-memory IR value. The Builder exposes typed references; this erasure is
/// confined to the interpreter and never crosses IPC or persistence.
class RuntimeValue {
public:
  RuntimeValue() = default;
  template <class T> explicit RuntimeValue(T value) : value_(std::move(value)) {}

  explicit operator bool() const noexcept { return value_.has_value(); }
  std::type_index type() const {
    if (!value_.has_value()) throw std::logic_error("Command IR value is unavailable");
    return value_.type();
  }

  template <class T> const T& get() const {
    if (!value_.has_value()) throw std::logic_error("Command IR value is unavailable");
    if (value_.type() != typeid(T))
      throw std::logic_error(std::string("Command IR value has type ") + value_.type().name() +
                             ", expected " + typeid(T).name());
    return std::any_cast<const T&>(value_);
  }

  template <class T> T& get() {
    if (!value_.has_value()) throw std::logic_error("Command IR value is unavailable");
    if (value_.type() != typeid(T))
      throw std::logic_error(std::string("Command IR value has type ") + value_.type().name() +
                             ", expected " + typeid(T).name());
    return std::any_cast<T&>(value_);
  }

  template <class T> T take() {
    if (!value_.has_value()) throw std::logic_error("Command IR value is unavailable");
    if (value_.type() != typeid(T))
      throw std::logic_error(std::string("Command IR value has type ") + value_.type().name() +
                             ", expected " + typeid(T).name());
    return std::move(std::any_cast<T&>(value_));
  }

private:
  std::any value_;
};

/// Builder-checked reference to one Process-local value slot.
template <class T> class ValueRef {
public:
  ValueRef() = delete;
  IrSlotIndex slot() const noexcept { return slot_; }

private:
  template <class> friend class CommandBuilder;
  ValueRef(std::weak_ptr<const void> owner, IrSlotIndex slot)
      : owner_(std::move(owner)), slot_(slot) {}

  std::weak_ptr<const void> owner_;
  IrSlotIndex slot_;
};

class ValueStore {
public:
  explicit ValueStore(std::size_t slot_count) {
    if (slot_count > 512) throw std::length_error("Command IR value-slot limit exceeded");
    slots_.resize(slot_count);
  }

  explicit ValueStore(const std::vector<std::type_index>& types) : ValueStore(types.size()) {
    types_ = types;
  }

  template <class T> void set(IrSlotIndex slot, T value) {
    if (slot >= slots_.size()) throw std::logic_error("Command IR slot is out of range");
    set_slot(slot, RuntimeValue{std::move(value)});
  }

  template <class T> const T& get(ValueRef<T> reference) const {
    if (reference.slot() >= slots_.size())
      throw std::logic_error("Command IR reference is out of range");
    const auto& value = slots_[reference.slot()];
    if (!value) throw std::logic_error("Command IR reference was not initialized");
    return value.template get<T>();
  }

  template <class T> T& get(ValueRef<T> reference) {
    return const_cast<T&>(std::as_const(*this).get(reference));
  }

  template <class T> const T& get_slot(IrSlotIndex slot) const {
    if (slot >= slots_.size()) throw std::logic_error("Command IR reference is out of range");
    if (!slots_[slot]) throw std::logic_error("Command IR reference was not initialized");
    return slots_[slot].get<T>();
  }

  template <class T> T take(ValueRef<T> reference) {
    auto& value = get(reference);
    return std::move(value);
  }

  RuntimeValue copy_slot(IrSlotIndex slot) {
    if (slot >= slots_.size()) throw std::logic_error("Command IR slot is out of range");
    auto value = slots_[slot];
    if (!value) throw std::logic_error("Command IR result was not initialized");
    return value;
  }

  void set_slot(IrSlotIndex slot, RuntimeValue value) {
    if (slot >= slots_.size()) throw std::logic_error("Command IR slot is out of range");
    if (!types_.empty() && value.type() != types_[slot])
      throw std::logic_error("Command IR slot type mismatch");
    slots_[slot] = std::move(value);
  }

private:
  std::vector<RuntimeValue> slots_;
  std::vector<std::type_index> types_;
};

struct LoopSignal {
  bool finished = false;
  RuntimeValue value;
};

using IrCompute = std::function<core::Result<RuntimeValue, ApplicationError>(ValueStore&)>;
using IrCommandFactory = std::function<core::Result<Command, ApplicationError>(ValueStore&)>;
using IrResultPacker = std::function<RuntimeValue(const InstructionResult<CommandValue>&)>;

struct ComputeNode {
  IrSlotIndex output = 0;
  IrCompute compute;
};

struct InstructionNode {
  IrSlotIndex output = 0;
  IrCommandFactory command;
  IrResultPacker pack;
};

struct ScopeNode {
  IrCommandFactory instruction;
  std::optional<IrSlotIndex> additional_resources;
  ResourceSet resources;
  RequestPurpose purpose = RequestPurpose::Access;
  IrBlockIndex body = 0;
  IrSlotIndex output = 0;
  std::type_index output_type = typeid(void);
};

struct ConditionalNode {
  IrSlotIndex condition = 0;
  IrBlockIndex then_block = 0;
  IrBlockIndex else_block = 0;
  IrSlotIndex output = 0;
  std::type_index output_type = typeid(void);
};

struct CallNode {
  IrBlockIndex callee = 0;
  IrSlotIndex output = 0;
  std::type_index output_type = typeid(void);
};

struct RecoverNode {
  IrBlockIndex body = 0;
  IrBlockIndex handler = 0;
  IrSlotIndex error = 0;
  IrSlotIndex output = 0;
  std::type_index output_type = typeid(void);
};

struct LoopNode {
  IrSlotIndex state = 0;
  std::uint32_t maximum_iterations = 0;
  IrBlockIndex body = 0;
  IrSlotIndex output = 0;
  std::type_index state_type = typeid(void);
  std::type_index output_type = typeid(void);
  ApplicationError exhausted;
};

struct ReturnNode {
  IrSlotIndex value = 0;
};

struct ReturnErrorNode {
  ApplicationError error;
};

using IrNode = std::variant<ComputeNode, InstructionNode, ScopeNode, ConditionalNode, CallNode,
                            RecoverNode, LoopNode, ReturnNode, ReturnErrorNode>;

struct IrBlock {
  std::vector<IrNode> nodes;
};

/// Immutable after Builder::finish(). Nodes and blocks use local indices; values
/// and references never acquire process-wide identity or persistence.
struct CommandProgramState {
  std::vector<IrBlock> blocks;
  IrBlockIndex root = 0;
  std::size_t slot_count = 0;
  std::vector<std::type_index> slot_types;
  std::vector<IrBlockIndex> slot_blocks;
  std::vector<IrBlockIndex> block_parents{0};
  bool sealed = false;
};

template <class Result> class CommandProgram {
public:
  CommandProgram() = default;
  const CommandProgramState& state() const {
    if (!state_) throw std::logic_error("Command program is empty");
    if (state_->slot_count > 512)
      throw std::logic_error("Command program exceeds its value-slot limit: " +
                             std::to_string(state_->slot_count));
    if (state_->slot_count != state_->slot_types.size())
      throw std::logic_error("Command program has inconsistent value-slot metadata");
    if (state_->blocks.size() > 256)
      throw std::logic_error("Command program exceeds its block limit");
    if (!state_->sealed) throw std::logic_error("Command program is not sealed");
    return *state_;
  }

private:
  template <class> friend class CommandBuilder;
  explicit CommandProgram(std::shared_ptr<const CommandProgramState> state)
      : state_(std::move(state)) {}
  std::shared_ptr<const CommandProgramState> state_;
};

template <class Result, class... Args> class CommandDefinition {
public:
  using Build = std::function<ValueRef<Result>(CommandBuilder<Result>&, ValueRef<Args>...)>;
  explicit CommandDefinition(Build build) : build_(std::move(build)) {}

private:
  template <class> friend class CommandBuilder;
  Build build_;
};

namespace detail {
template <class T> struct is_result : std::false_type {};
template <class T, class E> struct is_result<core::Result<T, E>> : std::true_type {
  using value_type = T;
  using error_type = E;
};
} // namespace detail

template <class Result> class CommandBuilder {
public:
  CommandBuilder() : state_(std::make_shared<CommandProgramState>()) {
    state_->blocks.emplace_back();
  }

  CommandBuilder(const CommandBuilder&) = delete;
  CommandBuilder& operator=(const CommandBuilder&) = delete;
  CommandBuilder(CommandBuilder&& other) noexcept
      : state_(std::move(other.state_)), block_(other.block_) {
    other.state_.reset();
  }
  CommandBuilder& operator=(CommandBuilder&& other) noexcept {
    if (this != &other) {
      state_ = std::move(other.state_);
      block_ = other.block_;
    }
    return *this;
  }

  template <class T> ValueRef<T> constant(T value) {
    static_assert(!std::is_same_v<T, PublishedMove> && !std::is_same_v<T, RemoveMovedSource> &&
                      !std::is_same_v<T, SynchronizeMovedRecord> &&
                      !std::is_same_v<T, RuntimeTicket> && !std::is_same_v<T, ReadJournalHistory> &&
                      !std::is_same_v<T, AppendJournalInformation> &&
                      !std::is_same_v<T, CloseJournalTicket> &&
                      !std::is_same_v<T, ContinueMoveDestination> &&
                      !std::is_same_v<T, ContinueEntryWrite> &&
                      !std::is_same_v<T, std::optional<RuntimeTicket>>,
                  "Native Ticket access belongs in Process values, not IR constants");
    const auto slot = allocate_slot<T>();
    add(ComputeNode{slot, [value = std::move(value)](ValueStore&) {
                      return core::Result<RuntimeValue, ApplicationError>{RuntimeValue{value}};
                    }});
    return reference<T>(slot);
  }

  template <class T, class... Args, class Fn> ValueRef<T> compute(Fn fn, ValueRef<Args>... args) {
    if constexpr (sizeof...(Args) != 0) require_same_program(args...);
    const auto output = allocate_slot<T>();
    add(ComputeNode{
        output,
        [fn = std::move(fn), slots = std::array<IrSlotIndex, sizeof...(Args)>{args.slot()...}](
            ValueStore& store) mutable -> core::Result<RuntimeValue, ApplicationError> {
          return compute_typed<T, Args...>(fn, store, slots, std::index_sequence_for<Args...>{});
        }});
    return reference<T>(output);
  }

  template <class T> ValueRef<T> require_success(ValueRef<InstructionResult<T>> outcome) {
    require_same_program(outcome);
    const auto output = allocate_slot<T>();
    add(ComputeNode{output,
                    [outcome](ValueStore& store) -> core::Result<RuntimeValue, ApplicationError> {
                      auto& value = store.get(outcome);
                      if (auto* error = std::get_if<ApplicationError>(&value.result)) return *error;
                      return RuntimeValue{std::get<T>(value.result)};
                    }});
    return reference<T>(output);
  }

  template <class T>
  ValueRef<T> require_success(ValueRef<core::Result<T, ApplicationError>> result) {
    require_same_program(result);
    const auto output = allocate_slot<T>();
    add(ComputeNode{output,
                    [result](ValueStore& store) -> core::Result<RuntimeValue, ApplicationError> {
                      auto& value = store.get(result);
                      if (auto* error = std::get_if<ApplicationError>(&value)) return *error;
                      return RuntimeValue{std::get<T>(value)};
                    }});
    return reference<T>(output);
  }

  template <class I>
    requires Instruction<I>
  ValueRef<InstructionResult<typename InstructionTraits<std::decay_t<I>>::Value>>
  execute(ValueRef<I> instruction) {
    using Value = typename InstructionTraits<std::decay_t<I>>::Value;
    require_same_program(instruction);
    const auto output = allocate_slot<InstructionResult<Value>>();
    add(InstructionNode{
        output,
        [instruction](ValueStore& store) -> core::Result<Command, ApplicationError> {
          return Command{store.get(instruction)};
        },
        [](const InstructionResult<CommandValue>& broad) {
          if (auto* error = std::get_if<ApplicationError>(&broad.result))
            return RuntimeValue{
                InstructionResult<Value>{*error, broad.effect, broad.journal_effect}};
          const auto& command_value = std::get<CommandValue>(broad.result);
          const auto* value = std::get_if<Value>(&command_value);
          if (!value) throw std::logic_error("Instruction returned the wrong typed result");
          return RuntimeValue{InstructionResult<Value>{*value, broad.effect, broad.journal_effect}};
        }});
    return reference<InstructionResult<Value>>(output);
  }

  template <class I>
    requires Instruction<I>
  ValueRef<InstructionResult<typename InstructionTraits<std::decay_t<I>>::Value>>
  execute(I instruction) {
    return execute(constant(std::move(instruction)));
  }

  /// Ordinary persistence-dependent execution; execute() remains inspectable.
  template <Instruction I> auto execute_required(I instruction) {
    return require_success(execute(std::move(instruction)));
  }
  template <Instruction I> auto execute_required(ValueRef<I> instruction) {
    return require_success(execute(instruction));
  }

  template <class T, class Then, class Else>
  ValueRef<T> if_(ValueRef<bool> condition, Then then_body, Else else_body) {
    require_same_program(condition);
    const auto then_block = subblock<T>(std::move(then_body));
    const auto else_block = subblock<T>(std::move(else_body));
    const auto output = allocate_slot<T>();
    add(ConditionalNode{condition.slot(), then_block, else_block, output, typeid(T)});
    return reference<T>(output);
  }

  template <class R, class... Args>
  ValueRef<R> call(const CommandDefinition<R, Args...>& definition, ValueRef<Args>... args) {
    if constexpr (sizeof...(Args) != 0) require_same_program(args...);
    const auto body = new_block();
    CommandBuilder<R> nested{state_, body};
    auto value = definition.build_(nested, args...);
    nested.require_same_program(value);
    nested.return_value(value);
    const auto output = allocate_slot<R>();
    add(CallNode{body, output, typeid(R)});
    return reference<R>(output);
  }

  template <class T, class Body, class Handler> ValueRef<T> recover(Body body, Handler handler) {
    const auto body_block = new_block();
    CommandBuilder<T> body_builder{state_, body_block};
    auto body_value = body(body_builder);
    body_builder.require_same_program(body_value);
    body_builder.return_value(body_value);

    const auto handler_block = new_block();
    CommandBuilder<T> handler_builder{state_, handler_block};
    const auto error = handler_builder.template allocate_slot<ApplicationError>();
    auto handler_value = handler(handler_builder, reference<ApplicationError>(error));
    handler_builder.require_same_program(handler_value);
    handler_builder.return_value(handler_value);

    const auto output = allocate_slot<T>();
    add(RecoverNode{body_block, handler_block, error, output, typeid(T)});
    return reference<T>(output);
  }

  template <class R, class Body>
  ValueRef<R> scope_for(ValueRef<Command> instruction,
                        std::optional<ValueRef<ResourceSet>> additional, Body body) {
    require_same_program(instruction);
    return add_scope<R>(
        [instruction](ValueStore& store) -> core::Result<Command, ApplicationError> {
          return store.get(instruction);
        },
        additional, {}, RequestPurpose::Access, body);
  }

  template <Instruction I, class R, class Body>
  ValueRef<R> scope_for(ValueRef<I> instruction, std::optional<ValueRef<ResourceSet>> additional,
                        Body body) {
    require_same_program(instruction);
    if (additional) require_same_program(*additional);
    return add_scope<R>(
        [instruction](ValueStore& store) -> core::Result<Command, ApplicationError> {
          return Command{store.get(instruction)};
        },
        additional, {}, RequestPurpose::Access, body);
  }

  template <Instruction I, class R, class Body>
  ValueRef<R> scope_for(I instruction, std::optional<ValueRef<ResourceSet>> additional, Body body) {
    return scope_for(constant(std::move(instruction)), additional, body);
  }

  template <class R, class Body>
  ValueRef<R> scope(ResourceSet resources, RequestPurpose purpose, Body body) {
    return add_scope<R>({}, std::nullopt, std::move(resources), purpose, body);
  }

  template <class R, class Body>
  ValueRef<R> scope(ValueRef<ResourceSet> resources, RequestPurpose purpose, Body body) {
    require_same_program(resources);
    return add_scope<R>({}, resources, {}, purpose, body);
  }

  template <class State, class LoopResult, class Body>
  ValueRef<LoopResult> bounded_loop(std::uint32_t maximum_iterations, ValueRef<State> initial,
                                    Body body, ApplicationError exhausted) {
    require_same_program(initial);
    if (maximum_iterations == 0)
      throw std::invalid_argument("A bounded Command loop needs at least one iteration");

    const auto state = allocate_slot<State>();
    add(ComputeNode{state,
                    [initial](ValueStore& store) -> core::Result<RuntimeValue, ApplicationError> {
                      return RuntimeValue{store.get(initial)};
                    }});
    const auto state_ref = reference<State>(state);

    const auto body_block = new_block();
    state_->slot_blocks[state] = body_block;
    CommandBuilder<LoopSignal> nested{state_, body_block};
    auto signal = body(nested, state_ref);
    nested.require_same_program(signal);
    nested.return_value(signal);

    const auto output = allocate_slot<LoopResult>();
    add(LoopNode{state, maximum_iterations, body_block, output, typeid(State), typeid(LoopResult),
                 std::move(exhausted)});
    return reference<LoopResult>(output);
  }

  template <class T> ValueRef<LoopSignal> loop_continue(ValueRef<T> state) {
    return compute<LoopSignal>(
        [](const T& value) { return LoopSignal{false, RuntimeValue{value}}; }, state);
  }

  template <class T> ValueRef<LoopSignal> loop_break(ValueRef<T> result) {
    return compute<LoopSignal>([](const T& value) { return LoopSignal{true, RuntimeValue{value}}; },
                               result);
  }

  void return_value(ValueRef<Result> value) {
    require_same_program(value);
    add(ReturnNode{value.slot()});
  }

  void return_error(ApplicationError error) { add(ReturnErrorNode{std::move(error)}); }

  CommandProgram<Result> finish() {
    if (!state_) throw std::logic_error("Command Builder has already been moved");
    if (state_->sealed) throw std::logic_error("Command IR has already been finished");
    if (block_ != state_->root) throw std::logic_error("Only the root Builder may finish IR");
    state_->sealed = true;
    return CommandProgram<Result>{std::shared_ptr<const CommandProgramState>(std::move(state_))};
  }

  const CommandProgramState* program_state() const noexcept { return state_.get(); }

private:
  template <class> friend class CommandBuilder;

  CommandBuilder(std::shared_ptr<CommandProgramState> state, IrBlockIndex block)
      : state_(std::move(state)), block_(block) {}

  template <class T> ValueRef<T> reference(IrSlotIndex slot) { return ValueRef<T>{state_, slot}; }

  template <class T> IrSlotIndex allocate_slot() {
    if (!state_ || state_->sealed) throw std::logic_error("Command Builder is not writable");
    const auto slot = static_cast<IrSlotIndex>(state_->slot_count++);
    if (state_->slot_count > 512) throw std::length_error("Command IR value-slot limit exceeded");
    state_->slot_types.emplace_back(typeid(T));
    state_->slot_blocks.push_back(block_);
    return slot;
  }

  IrBlockIndex new_block() {
    if (!state_ || state_->sealed) throw std::logic_error("Command Builder is not writable");
    const auto index = static_cast<IrBlockIndex>(state_->blocks.size());
    if (state_->blocks.size() >= 256) throw std::length_error("Command IR block limit exceeded");
    state_->blocks.emplace_back();
    state_->block_parents.push_back(block_);
    return index;
  }

  void add(IrNode node) {
    if (!state_ || state_->sealed) throw std::logic_error("Command Builder is not writable");
    auto& nodes = state_->blocks.at(block_).nodes;
    if (nodes.size() >= 512) throw std::length_error("Command IR node limit exceeded");
    nodes.emplace_back(std::move(node));
  }

  template <class T, class Body> IrBlockIndex subblock(Body body) {
    const auto block = new_block();
    CommandBuilder<T> nested{state_, block};
    auto value = body(nested);
    nested.require_same_program(value);
    nested.return_value(value);
    return block;
  }

  template <class R, class Body>
  ValueRef<R> add_scope(IrCommandFactory instruction,
                        std::optional<ValueRef<ResourceSet>> additional, ResourceSet resources,
                        RequestPurpose purpose, Body body) {
    if (additional) require_same_program(*additional);
    const auto body_block = new_block();
    CommandBuilder<R> nested{state_, body_block};
    auto value = body(nested);
    nested.require_same_program(value);
    nested.return_value(value);
    const auto output = allocate_slot<R>();
    add(ScopeNode{std::move(instruction),
                  additional ? std::optional<IrSlotIndex>{additional->slot()} : std::nullopt,
                  std::move(resources), purpose, body_block, output, typeid(R)});
    return reference<R>(output);
  }

  template <class First, class... Rest>
  void require_same_program(ValueRef<First> first, ValueRef<Rest>... rest) const {
    if (!state_ || first.owner_.lock().get() != state_.get())
      throw std::invalid_argument("Command IR reference belongs to another Program");
    if (first.slot_ >= state_->slot_types.size() ||
        state_->slot_types[first.slot_] != typeid(First))
      throw std::invalid_argument("Command IR reference has invalid slot metadata");
    auto visible = block_;
    while (visible != state_->slot_blocks[first.slot_] && visible != state_->root)
      visible = state_->block_parents.at(visible);
    if (visible != state_->slot_blocks[first.slot_])
      throw std::invalid_argument("Command IR reference is outside its lexical scope");
    (require_same_program(rest), ...);
  }

  template <class T, class... Args, class Fn, std::size_t... I>
  static core::Result<RuntimeValue, ApplicationError>
  compute_typed(Fn& fn, ValueStore& store, const std::array<IrSlotIndex, sizeof...(Args)>& slots,
                std::index_sequence<I...>) {
    using Return = std::invoke_result_t<Fn&, const Args&...>;
    if constexpr (std::is_same_v<T, std::remove_cvref_t<Return>>) {
      return RuntimeValue{std::invoke(fn, store.get_slot<Args>(slots[I])...)};
    } else if constexpr (detail::is_result<Return>::value) {
      static_assert(std::is_same_v<T, typename detail::is_result<Return>::value_type>);
      auto result = std::invoke(fn, store.get_slot<Args>(slots[I])...);
      if (auto* error = std::get_if<ApplicationError>(&result)) return std::move(*error);
      return RuntimeValue{
          std::move(std::get<typename detail::is_result<Return>::value_type>(result))};
    } else {
      static_assert(std::is_same_v<T, std::remove_cvref_t<Return>>);
      return RuntimeValue{std::invoke(fn, store.get_slot<Args>(slots[I])...)};
    }
  }

  std::shared_ptr<CommandProgramState> state_;
  IrBlockIndex block_ = 0;
};

} // namespace folio::application::internal
