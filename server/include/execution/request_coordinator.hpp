#pragma once

#include <folio/ipc/ipc.hpp>
#include <folio/ipc/application_protocol.hpp>
#include "execution/execution_pool.hpp"
#include "execution/process.hpp"
#include "ipc/connection_session.hpp"
#include <array>
#include <map>
#include <optional>

#include <condition_variable>
#include <deque>
#include <functional>
#include <exception>
#include <mutex>
#include <thread>

namespace folio::application::internal {

/// Session-only admission and execution coordination, not Recovery or a receipt.
/// One short coordination thread dispatches bounded workers; IPC only admits/delivers.
class RequestCoordinator {
  struct ProcessJob;

public:
  using MakeCommand = std::function<CommandProgram<OperationResponse>(CommandSubmission)>;
  using Result = core::Result<Message, IpcError>;
  using Action = std::function<Result()>;
  using Preparation = std::function<Action()>;
  enum class Lane { Control, Query, Load, Mutation, Maintenance };
  struct Plan {
    Lane lane = Lane::Mutation;
    std::optional<std::string> entry;
    bool full_refresh = false;
    std::optional<std::string> check_scope; // pending/running duplicate identity
    // Operation identity is distinct from lane/reservations and future priority.
    bool refresh = false; // pending Refresh defers new Mutations; Check does not
    ResourceSet resources;
    RequestPurpose purpose = RequestPurpose::Access;
    // Scheduling fairness only. This never grants access or satisfies an
    // instruction; the Process still acquires a real Reservation before work.
    ResourceSet conflict_intent;
  };
  /// Scheduling requirements only; no Catalog lookup or business validation.
  static Plan plan(const OperationRequest& request);
  enum class ExecutionStage { Queued, Executing, Finished };
  /// Shared completion state. Read stage/result/exception under mutex; the stop
  /// token is only a wakeup signal and does not itself grant access to the fields.
  struct Completion {
    // A signal, not cancellation: publishing a final result wakes its connection.
    std::stop_source completed;
    /// Protects this completion's stage, result and exception across the executor
    /// and connection worker. Release before executing actions or signaling
    /// completion; do not nest with the coordinator queue mutex.
    std::mutex mutex;
    ExecutionStage stage = ExecutionStage::Queued;
    std::optional<Result> result;
    std::exception_ptr exception;
    std::shared_ptr<const std::vector<AuthoritativeEffect>> effects;
    std::shared_ptr<const std::vector<JournalEffect>> journal_effects;
  };

  /// Starts coordination, a shared bounded Access pool and one writer.
  /// access_workers must be positive; capacity bounds ordinary preparation/queued/active
  /// work. One additional bounded internal Recovery admission prevents saturation starvation.
  /// Captures in accepted actions must stay valid until draining completes.
  /// Fatal execution/preparation/dispatch exceptions use the injected Backend sink.
  /// The sink is called without queue locks; its target must outlive drained work.
  explicit RequestCoordinator(std::size_t capacity, std::size_t access_workers = 4,
                              std::function<void(std::exception_ptr)> fatal_error = {},
                              std::function<bool(RequestPurpose)> can_grant = {},
                              MakeCommand make_command = {},
                              std::shared_ptr<const InstructionContracts> contracts = {},
                              std::function<void(RequestCoordinator&)> recovery_poll = {});
  ~RequestCoordinator();
  RequestCoordinator(const RequestCoordinator&) = delete;

private:
  friend class TestRequestCoordinator;
  friend struct HandlerTestAccess;
  // Generic callback admission is a scheduler-test seam, not a production business API.
  // nullptr means rejected before acceptance. Capacity includes the active job.
  std::shared_ptr<Completion> admit(Action action);
  /// Access preparation and execution run on the same Access worker after reservation.
  /// Mutation protection is prepared on coordination before dispatch; Control stays there.
  /// Neither callback runs under queue/completion locks. Accepted captures survive disconnect.
  std::shared_ptr<Completion> admit(Plan plan, Preparation prepare);

public:
  template <class T, class Sink>
  std::shared_ptr<Completion> submit(Plan plan, ExecutionContext context, CommandProgram<T> program,
                                     Sink sink) {
    struct Owner {
      std::shared_ptr<ProcessState> state = std::make_shared<ProcessState>();
      ProcessEnvironment environment;
      Process<T> process;
      explicit Owner(CommandProgram<T> command, ExecutionContext execution,
                     std::shared_ptr<const InstructionContracts> contracts)
          : environment(*state, std::move(execution), std::move(contracts)),
            process(run_command_program(std::move(command), environment)) {
        state->effects.reserve(64);
        state->journal_effects.reserve(64);
        state->requested.reserve(32);
        state->granted.reserve(32);
        process.frame().promise().state = state.get();
        state->current = process.frame();
      }
    };
    auto owner = std::make_shared<Owner>(std::move(program), std::move(context), contracts_);
    return admit_process(
        std::move(plan), owner->state, owner, [owner] { owner->state->current.resume(); },
        [owner] { return owner->process.frame().done(); },
        [owner, sink = std::move(sink)]() mutable -> Result {
          auto& result = owner->process.frame().promise().result;
          if (!result) throw std::logic_error("Command interpreter returned no result");
          return sink(ProcessCompletion<T>{std::move(*result), owner->state->effects,
                                           owner->state->journal_effects});
        });
  }
  /// Admit decoded work; operation preparation belongs to scheduling, encoding to IPC.
  /// Retains session and resource reservations even if the originating peer disconnects.
  std::shared_ptr<Completion>
  admit_operation(OperationRequest request, Session session, std::shared_ptr<void> reservation,
                  std::function<Result(OperationResponse, bool)> encode);
  /// Lifecycle-only activation after all borrowed observers/resources are wired.
  /// Constructor starts workers but does not run the optional Recovery poll yet.
  void start_recovery_poll();
  /// Thread-safe admission closure; wakes coordination without cancelling work.
  void stop_admission();
  // Drains every accepted action, including actions whose connection is gone.
  // Action exceptions are retained on their tickets, never rethrown by drain;
  // failed actions do not abandon subsequent accepted work. Return means the
  // coordination and workers have joined, not that operations succeeded. Idempotent; lifecycle
  // thread only, never call from an action. Must complete before finalization.
  // Not noexcept: synchronization/thread infrastructure failures are distinct
  // from action failures and must not silently certify completed draining.
  void drain();

private:
  struct Grant {
    ResourceSet resources;
    bool active = false;
  };
  struct ProcessJob {
    std::shared_ptr<ProcessState> state;
    std::shared_ptr<void> owner;
    std::function<void()> resume;
    std::function<bool()> done;
    Action complete;
    std::shared_ptr<Grant> grant;
    std::shared_ptr<Grant> conflict_grant;
  };
  std::shared_ptr<Completion> admit_process(Plan, std::shared_ptr<ProcessState>,
                                            std::shared_ptr<void>, std::function<void()>,
                                            std::function<bool()>, Action);
  std::shared_ptr<Completion> admit_work(Plan, Preparation, std::shared_ptr<ProcessJob> = {});
  void release_grant(const std::shared_ptr<Grant>&);
  struct Subscriber {
    std::shared_ptr<Completion> ticket;
    // Retains each admitted request's session/resource captures until completion.
    Preparation retained;
  };
  struct Execution {
    bool recovery_admission = false;     // one reserved internal admission, never coalesced
    std::vector<Subscriber> subscribers; // coordinator mutex; never read by workers
    bool executing = false;
    std::optional<Result> result; // worker publishes through completed_ synchronization
    std::exception_ptr exception;
  };
  struct Work {
    Plan plan;
    Preparation prepare;
    std::shared_ptr<Execution> execution;
    std::shared_ptr<Grant> grant;
    std::shared_ptr<ProcessJob> process;
  };
  /// Coordination thread: consume completions, reserve eligible work and prepare dispatch.
  void coordinate();
  /// Worker boundary: contain failures, release captures and enqueue bounded completion.
  void execute(Work work, Action action);
  /// Caller holds mutex_; reads the coordination-thread-owned reservation state.
  bool eligible(std::size_t index) const;
  /// Coordination thread only, with mutex_ held; no business ownership decisions.
  void reserve(const Work& work);
  /// Coordination thread only, with mutex_ held, after execution and protection cleanup.
  void release(const Work& work);
  const MakeCommand make_command_;
  const std::function<void(std::exception_ptr)> fatal_error_;
  const std::function<bool(RequestPurpose)> can_grant_;
  const std::shared_ptr<const InstructionContracts> contracts_;
  const std::size_t capacity_;
  /// Protects queue_, completed_, full_refresh_, checks_, Execution subscriber lists/stages,
  /// outstanding_ and accepting_. IpcServer may enter admission
  /// while holding its connection-state lock; never call actions or IpcServer
  /// while holding this mutex. Completion locks are acquired separately, not nested.
  std::mutex mutex_;
  std::condition_variable changed_;
  std::deque<Work> queue_;
  std::vector<Work> completed_;
  std::weak_ptr<Execution> full_refresh_; // mutex_; only pending/running execution
  // Pending/running duplicate association only; Check policy belongs to maintenance.
  std::map<std::string, std::weak_ptr<Execution>> checks_;
  // The coordination thread alone owns lane counts and Entry reservations.
  std::array<std::size_t, 5> active_{};
  std::vector<std::shared_ptr<Grant>> grants_;
  std::exception_ptr fatal_state_;
  // Backend injects bounded Recovery admission only; callback performs no I/O and
  // runs without queue locks. Existing workers/IR execute all admitted recovery.
  std::function<void(RequestCoordinator&)> recovery_poll_;
  unsigned active_recovery_ = 0;
  bool recovery_poll_enabled_ = false;
  const std::size_t access_workers_;
  ExecutionPool access_;
  ExecutionPool mutations_{1};
  std::size_t outstanding_ = 0;
  std::size_t outstanding_recovery_ = 0;
  bool accepting_ = true;
  std::thread coordination_;
};

} // namespace folio::application::internal
