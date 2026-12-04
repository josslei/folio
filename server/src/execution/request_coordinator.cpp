#include "execution/request_coordinator.hpp"
#include <stdexcept>
#include <algorithm>
#include <type_traits>

namespace folio::application::internal {
namespace {
std::size_t checked_workers(std::size_t workers) {
  if (workers == 0) throw std::invalid_argument("Access workers must be positive");
  return workers;
}
std::size_t lane_index(RequestCoordinator::Lane lane) {
  return static_cast<std::size_t>(lane);
}
const ResourceSet& scheduling_resources(const RequestCoordinator::Plan& plan) {
  return plan.resources.empty() ? plan.conflict_intent : plan.resources;
}
} // namespace
RequestCoordinator::Plan RequestCoordinator::plan(const OperationRequest& request) {
  auto result = std::visit(
      [](const auto& operation) -> Plan {
        using T = std::decay_t<decltype(operation)>;
        if constexpr (std::is_same_v<T, RefreshRequest>) {
          return {Lane::Maintenance,
                  {},
                  std::holds_alternative<RepositoryScope>(operation.scope),
                  {},
                  true};
        } else if constexpr (std::is_same_v<T, CheckConsistencyRequest>) {
          auto key = std::visit(
              [](const auto& scope) -> std::string {
                using S = std::decay_t<decltype(scope)>;
                if constexpr (std::is_same_v<S, core::RecordType>)
                  return "root:" + std::to_string(static_cast<unsigned>(scope));
                else
                  return "directory:" + scope.to_string();
              },
              operation.scope);
          return {Lane::Maintenance, {}, false, std::move(key)};
        } else if constexpr (std::is_same_v<T, MutationRequest>) {
          // Save parsing and Move discovery run before exclusive protection.
          // The runtime Process requests its checked mutation Reservation.
          return {Lane::Query, {}};
        } else if constexpr (std::is_same_v<T, AcquireEditRequest> ||
                             std::is_same_v<T, ReleaseEditRequest>) {
          return {Lane::Control, operation.id.to_string()};
        } else if constexpr (std::is_same_v<T, LoadLogRequest> ||
                             std::is_same_v<T, LoadDocumentRequest> ||
                             std::is_same_v<T, LoadTodoRequest> ||
                             std::is_same_v<T, LoadDirectoryRequest>) {
          return {Lane::Load, operation.id.to_string()};
        } else if constexpr (std::is_same_v<T, BrowseRequest> ||
                             std::is_same_v<T, QueryRecordsRequest> ||
                             std::is_same_v<T, ListDirectoriesRequest>) {
          return {Lane::Query, {}};
        } else {
          static_assert(sizeof(T) == 0, "Define execution requirements before dispatch");
        }
      },
      request);
  if (result.lane == Lane::Load && result.entry)
    result.conflict_intent.push_back(entry_resource(*result.entry, ResourceAccess::Read));
  if (const auto* mutation = std::get_if<MutationRequest>(&request)) {
    const auto id = std::visit(
        [](const auto& payload) -> std::optional<std::string> {
          using T = std::decay_t<decltype(payload)>;
          if constexpr (requires { payload.id; })
            return payload.id.to_string();
          else
            return std::nullopt;
        },
        mutation->payload);
    if (id) result.conflict_intent.push_back(entry_resource(*id, ResourceAccess::Write));
  }
  result.conflict_intent = normalize_resources(std::move(result.conflict_intent));
  return result;
}
RequestCoordinator::RequestCoordinator(std::size_t capacity, std::size_t access_workers,
                                       std::function<void(std::exception_ptr)> fatal_error,
                                       std::function<bool(RequestPurpose)> can_grant,
                                       MakeCommand make_command,
                                       std::shared_ptr<const InstructionContracts> contracts,
                                       std::function<void(RequestCoordinator&)> recovery_poll)
    : make_command_(std::move(make_command)), fatal_error_(std::move(fatal_error)),
      can_grant_(std::move(can_grant)), contracts_(std::move(contracts)), capacity_(capacity),
      completed_([&] {
        std::vector<Work> result;
        result.reserve(capacity + 1);
        return result;
      }()),
      grants_([&] {
        std::vector<std::shared_ptr<Grant>> grants;
        grants.reserve(capacity + 1);
        return grants;
      }()),
      recovery_poll_(std::move(recovery_poll)), access_workers_(checked_workers(access_workers)),
      access_(access_workers_), coordination_([this] { coordinate(); }) {
  // grants_ is mutated only after admission; initialization precedes all admitted work.
}
std::shared_ptr<RequestCoordinator::Completion>
RequestCoordinator::admit_operation(OperationRequest request, Session session,
                                    std::shared_ptr<void> reservation,
                                    std::function<Result(OperationResponse, bool)> encode) {
  if (!make_command_ || !contracts_) return {};
  auto scheduling = plan(request);
  const bool mutation = std::holds_alternative<MutationRequest>(request);
  auto submission = command_submission(std::move(request), std::move(session));
  std::optional<std::pair<MutationId, core::Id>> move;
  if (const auto* command = std::get_if<MoveCommand>(&submission.command))
    move.emplace(*submission.context.mutation_id, command->id);
  auto program =
      make_command_(CommandSubmission{std::move(submission.command), submission.context});
  auto context = std::move(submission.context);
  return submit<OperationResponse>(
      std::move(scheduling), std::move(context), std::move(program),
      [encode = std::move(encode), mutation, move,
       reservation](ProcessCompletion<OperationResponse> completion) {
        OperationResponse response =
            std::holds_alternative<ApplicationError>(completion.business)
                ? OperationResponse{std::get<ApplicationError>(std::move(completion.business))}
                : std::get<OperationResponse>(std::move(completion.business));
        // An interpreter/scope failure can occur between Move instructions.
        // Preserve its cause while using the one retained logical Move effect,
        // rather than fabricating NotApplied or losing evidence at delivery.
        if (move) {
          const ApplicationError* cause = std::get_if<ApplicationError>(&response);
          if (const auto* result = std::get_if<NormalMutationResponse>(&response))
            if (const auto* failure = std::get_if<MutationFailure>(&result->result))
              cause = &failure->error;
          if (cause) {
            for (auto effect = completion.effects.rbegin(); effect != completion.effects.rend();
                 ++effect) {
              if (effect->move_publication && effect->evidence.entry_id == move->second) {
                auto error = *cause;
                response = NormalMutationResponse{
                    move->first,
                    MutationFailure{std::move(error), effect->status, effect->evidence}};
                break;
              }
            }
          }
        }
        return encode(std::move(response), mutation);
      });
}

void RequestCoordinator::start_recovery_poll() {
  {
    std::lock_guard lock(mutex_);
    recovery_poll_enabled_ = true;
  }
  changed_.notify_one();
}

RequestCoordinator::~RequestCoordinator() {
  drain();
}

std::shared_ptr<RequestCoordinator::Completion> RequestCoordinator::admit(Action action) {
  // Explicit generic actions retain sequential semantics, including test/control callers.
  return admit({}, [action = std::move(action)]() mutable { return std::move(action); });
}
std::shared_ptr<RequestCoordinator::Completion> RequestCoordinator::admit(Plan plan,
                                                                          Preparation prepare) {
  return admit_work(std::move(plan), std::move(prepare));
}
std::shared_ptr<RequestCoordinator::Completion>
RequestCoordinator::admit_work(Plan plan, Preparation prepare,
                               std::shared_ptr<ProcessJob> process) {
  if (!process && plan.resources.empty()) {
    if (plan.lane == Lane::Load && plan.entry)
      plan.resources.push_back(entry_resource(*plan.entry, ResourceAccess::Read));
    if (plan.lane == Lane::Mutation) {
      plan.purpose = RequestPurpose::Mutation;
      plan.resources.push_back(writer_permit());
      if (plan.entry) plan.resources.push_back(entry_resource(*plan.entry, ResourceAccess::Write));
    }
    if (plan.lane == Lane::Maintenance) {
      plan.purpose = plan.refresh ? RequestPurpose::Refresh : RequestPurpose::Check;
      plan.resources.push_back(writer_permit());
      plan.resources.push_back({{ResourceKind::Ownership, {}}, ResourceAccess::Write});
    }
  }
  plan.resources = normalize_resources(std::move(plan.resources));
  auto grant = std::make_shared<Grant>();
  grant->resources = plan.resources;
  if (process) process->grant = grant;
  auto ticket = std::make_shared<Completion>();
  {
    std::lock_guard lock(mutex_);
    const bool recovery_admission = plan.purpose == RequestPurpose::Recovery;
    if (!accepting_ || (recovery_admission ? outstanding_recovery_ != 0
                                           : outstanding_ - outstanding_recovery_ >= capacity_))
      return {};
    if (plan.check_scope) {
      if (auto found = checks_.find(*plan.check_scope); found != checks_.end()) {
        if (auto execution = found->second.lock()) {
          ticket->stage = execution->executing ? ExecutionStage::Executing : ExecutionStage::Queued;
          execution->subscribers.push_back({ticket, std::move(prepare)});
          ++outstanding_;
          return ticket;
        }
      }
    }
    // Only pending/running Full Refresh is shared. Completed work is not reused:
    // a late request before future Push delivery may legitimately scan again.
    if (plan.full_refresh) {
      if (auto execution = full_refresh_.lock()) {
        ticket->stage = execution->executing ? ExecutionStage::Executing : ExecutionStage::Queued;
        execution->subscribers.push_back({ticket, std::move(prepare)});
        ++outstanding_;
        return ticket;
      }
    }
    auto execution = std::make_shared<Execution>();
    execution->recovery_admission = recovery_admission;
    execution->subscribers.push_back({ticket, {}});
    queue_.push_back({plan, std::move(prepare), execution, std::move(grant), std::move(process)});
    if (recovery_admission) ++outstanding_recovery_;
    if (plan.full_refresh) full_refresh_ = execution;
    if (plan.check_scope) checks_.emplace(*plan.check_scope, execution);
    ++outstanding_;
  }
  changed_.notify_one();
  return ticket;
}
void RequestCoordinator::stop_admission() {
  {
    std::lock_guard lock(mutex_);
    accepting_ = false;
  }
  changed_.notify_one();
}
void RequestCoordinator::drain() {
  stop_admission();
  if (coordination_.joinable()) coordination_.join();
  access_.drain();
  mutations_.drain();
}

std::shared_ptr<RequestCoordinator::Completion>
RequestCoordinator::admit_process(Plan plan, std::shared_ptr<ProcessState> state,
                                  std::shared_ptr<void> owner, std::function<void()> resume,
                                  std::function<bool()> done, Action complete) {
  auto job = std::make_shared<ProcessJob>();
  job->state = std::move(state);
  job->state->system_failure = [this] {
    std::lock_guard lock(mutex_);
    return fatal_state_;
  };
  job->owner = std::move(owner);
  job->resume = std::move(resume);
  job->done = std::move(done);
  job->complete = std::move(complete);
  if (!plan.conflict_intent.empty()) {
    job->conflict_grant = std::make_shared<Grant>();
    job->conflict_grant->resources = plan.conflict_intent;
  }
  job->state->release = [this, weak = std::weak_ptr<ProcessJob>(job)] {
    if (auto process = weak.lock()) {
      {
        std::lock_guard lock(mutex_);
        release_grant(process->grant);
        process->state->granted.clear();
        process->state->slot = ProcessState::Slot::None;
      }
      changed_.notify_one();
    }
  };
  return admit_work(std::move(plan), {}, std::move(job));
}

bool RequestCoordinator::eligible(std::size_t index) const {
  const auto& work = queue_[index];
  const auto& plan = work.plan;
  const auto lane = plan.lane;
  if (work.process && fatal_state_) return true;
  const bool recovery_pending = std::any_of(queue_.begin(), queue_.end(), [](const Work& pending) {
    return pending.plan.purpose == RequestPurpose::Recovery;
  });
  if (recovery_pending && plan.purpose != RequestPurpose::Recovery) return false;
  // Recovery runs one quiescent segment using existing scoped Reservations. This
  // conservative barrier also excludes Control and empty-resource Catalog reads.
  if (active_recovery_) return false;
  if (plan.purpose == RequestPurpose::Recovery &&
      std::any_of(active_.begin(), active_.end(), [](auto count) { return count != 0; }))
    return false;
  if (lane == Lane::Control) return true;
  const bool access = lane == Lane::Query || lane == Lane::Load || lane == Lane::Maintenance;
  if (access) {
    if (active_[lane_index(Lane::Query)] + active_[lane_index(Lane::Load)] +
            active_[lane_index(Lane::Maintenance)] >=
        access_workers_)
      return false;
  } else if (active_[lane_index(lane)] >= 1)
    return false;
  // Fatal waiters are resumed without a grant to unwind, never left suspended.
  if (work.process && fatal_state_) return true;
  for (const auto& grant : grants_)
    if (grant->active && resource_conflict(scheduling_resources(plan), grant->resources))
      return false;
  const bool refresh_pending = std::any_of(
      queue_.begin(), queue_.end(), [](const Work& pending) { return pending.plan.refresh; });
  const bool writer = std::any_of(
      scheduling_resources(plan).begin(), scheduling_resources(plan).end(),
      [](const auto& resource) { return resource.key.kind == ResourceKind::WriterPermit; });
  if (writer && refresh_pending && !plan.refresh) return false;
  for (std::size_t i = 0; i < index; ++i) {
    const auto& older = queue_[i].plan;
    // A Refresh barrier precedes all ungranted non-Refresh writers, including older ones.
    // Otherwise an older writer deferred by this Refresh would block its own releaser.
    if (plan.refresh && !older.refresh) continue;
    if (resource_conflict(scheduling_resources(plan), scheduling_resources(older))) return false;
  }
  return true;
}
void RequestCoordinator::reserve(const Work& work) {
  ++active_[lane_index(work.plan.lane)];
  if (work.plan.purpose == RequestPurpose::Recovery) ++active_recovery_;
  if (work.process && fatal_state_) {
    work.process->state->fatal = fatal_state_;
    work.process->state->slot = ProcessState::Slot::None;
    return;
  }
  // Scheduler intent spans the worker segment, not only its current
  // Reservation. This keeps an earlier writer ahead while it moves between
  // discovery and final protection.
  if (work.process && work.process->conflict_grant) {
    work.process->conflict_grant->active = true;
    grants_.push_back(work.process->conflict_grant);
  }
  work.grant->active = true;
  grants_.push_back(work.grant);
  if (work.process && work.process->state->slot == ProcessState::Slot::Pending) {
    work.process->state->granted = work.grant->resources;
    work.process->state->slot = ProcessState::Slot::Granted;
  }
}
void RequestCoordinator::release_grant(const std::shared_ptr<Grant>& grant) {
  if (!grant || !grant->active) return;
  grant->active = false;
  auto found = std::find(grants_.begin(), grants_.end(), grant);
  if (found != grants_.end()) grants_.erase(found);
}
void RequestCoordinator::release(const Work& work) {
  --active_[lane_index(work.plan.lane)];
  if (work.plan.purpose == RequestPurpose::Recovery) --active_recovery_;
  release_grant(work.grant);
  if (work.process) release_grant(work.process->conflict_grant);
}
void RequestCoordinator::execute(Work work, Action action) {
  Result result = Message{MessageKind::Response, {}};
  std::exception_ptr exception;
  try {
    if (work.process) {
      if (work.process->state->slot == ProcessState::Slot::Granted && can_grant_ &&
          !can_grant_(work.process->state->purpose)) {
        work.process->state->release();
        work.process->state->grant_error = ApplicationError{ErrorCategory::ApplicationUnavailable,
                                                            ErrorReason::MetadataUnavailable,
                                                            "Command is not currently permitted",
                                                            {}};
      }
      // Check again on every segment, including a Process with no new grant.
      if (!work.process->state->fatal)
        work.process->state->fatal = work.process->state->system_failure();
      work.process->resume();
      if (work.process->state->fatal) std::rethrow_exception(work.process->state->fatal);
      if (work.process->done())
        result = work.process->complete();
      else if (work.process->state->slot != ProcessState::Slot::Pending)
        throw std::logic_error("Process suspended without a resource request");
    } else
      result = action();
  } catch (...) {
    exception = std::current_exception();
    if (fatal_error_) fatal_error_(exception);
    result = IpcError{IpcErrorCode::IoError, "Backend operation raised an unexpected exception"};
  }
  work.execution->result.emplace(std::move(result));
  work.execution->exception = exception;
  // Release request/session captures before completion makes another request eligible.
  action = {};
  work.prepare = {};
  {
    std::lock_guard lock(mutex_);
    if (exception && !fatal_state_) fatal_state_ = exception;
    completed_.push_back(std::move(work));
  }
  changed_.notify_one();
}
void RequestCoordinator::coordinate() {
  auto next_recovery = std::chrono::steady_clock::now();
  for (;;) {
    Work work;
    std::vector<std::shared_ptr<Completion>> started;
    {
      std::unique_lock lock(mutex_);
      if (recovery_poll_ && recovery_poll_enabled_ && accepting_ && !fatal_state_ &&
          std::chrono::steady_clock::now() >= next_recovery) {
        next_recovery = std::chrono::steady_clock::now() + std::chrono::seconds{1};
        lock.unlock();
        try {
          recovery_poll_(*this);
        } catch (...) {
          auto error = std::current_exception();
          if (fatal_error_) fatal_error_(error);
          lock.lock();
          if (!fatal_state_) fatal_state_ = error;
          lock.unlock();
        }
        lock.lock();
      }
      auto ready = [&] {
        if (recovery_poll_ && recovery_poll_enabled_ && accepting_ && !fatal_state_ &&
            std::chrono::steady_clock::now() >= next_recovery)
          return true;
        if (!completed_.empty() || (!accepting_ && outstanding_ == 0)) return true;
        for (std::size_t i = 0; i < queue_.size(); ++i)
          if (eligible(i)) return true;
        return false;
      };
      if (recovery_poll_ && recovery_poll_enabled_ && accepting_ && !fatal_state_) {
        if (!changed_.wait_until(lock, next_recovery, ready)) continue;
      } else {
        changed_.wait(lock, ready);
      }
      while (!completed_.empty()) {
        auto finished = std::move(completed_.back());
        completed_.pop_back();
        release(finished);
        if (finished.process && !finished.execution->exception && !finished.process->done()) {
          auto& state = *finished.process->state;
          finished.plan.resources = std::move(state.requested);
          finished.plan.purpose = state.purpose;
          finished.plan.refresh = state.purpose == RequestPurpose::Refresh;
          finished.plan.lane =
              (state.purpose == RequestPurpose::Mutation ||
               state.purpose == RequestPurpose::Recovery)
                  ? Lane::Mutation
              : state.purpose == RequestPurpose::Refresh || state.purpose == RequestPurpose::Check
                  ? Lane::Maintenance
                  : Lane::Load;
          finished.grant->resources = finished.plan.resources;
          finished.execution->executing = false;
          // A suspended continuation retains its original queue age. Putting it
          // behind work admitted after it would let a later Load overtake the
          // writer that is between discovery and its final Reservation.
          queue_.push_front(std::move(finished));
          continue; // retain the same admission/tickets across all suspensions
        }
        auto execution = std::move(finished.execution);
        std::shared_ptr<const std::vector<AuthoritativeEffect>> effects;
        std::shared_ptr<const std::vector<JournalEffect>> journal_effects;
        if (finished.process) {
          effects = {finished.process->state, &finished.process->state->effects};
          journal_effects = {finished.process->state, &finished.process->state->journal_effects};
        }
        if (finished.plan.full_refresh) full_refresh_.reset();
        outstanding_ -= execution->subscribers.size();
        if (execution->recovery_admission) --outstanding_recovery_;
        if (finished.plan.check_scope) checks_.erase(*finished.plan.check_scope);
        // One execution completes its own request tickets through the common path.
        // No worker reads the association, so admission can join a running execution.
        lock.unlock();
        for (auto& subscriber : execution->subscribers) {
          subscriber.retained = {};
          {
            std::lock_guard ticket_lock(subscriber.ticket->mutex);
            // Ordinary execution moves its sole result; shared maintenance only
            // copies for additional subscribers (Refresh results are small).
            if (&subscriber == &execution->subscribers.back())
              subscriber.ticket->result = std::move(*execution->result);
            else
              subscriber.ticket->result = *execution->result;
            subscriber.ticket->exception = execution->exception;
            subscriber.ticket->effects = effects;
            subscriber.ticket->journal_effects = journal_effects;
            subscriber.ticket->stage = ExecutionStage::Finished;
          }
          subscriber.ticket->completed.request_stop();
        }
        lock.lock();
        execution->subscribers.clear();
      }
      if (!accepting_ && outstanding_ == 0) return;
      // TODO(CONS-03): implement a coherent priority system here; Refresh must
      // retain its progress barrier over ungranted ordinary writers and Checks.
      // General priority, repeated-Refresh starvation and future Batch work remain open.
      // Select the first request eligible under that barrier and conflict fairness.
      std::size_t index = 0;
      while (index < queue_.size() && !eligible(index))
        ++index;
      if (index == queue_.size()) continue;
      work = std::move(queue_[index]);
      queue_.erase(queue_.begin() + index);
      reserve(work);
      work.execution->executing = true;
      for (const auto& subscriber : work.execution->subscribers)
        started.push_back(subscriber.ticket);
      // Snapshot tickets before releasing association lock; no nested ticket locks.
    }

    for (const auto& ticket : started) {
      std::lock_guard lock(ticket->mutex);
      ticket->stage = ExecutionStage::Executing;
    }
    // Reserve before dispatch. Access workers capture their own business state;
    // only short editing control / mutation protection runs on coordination.
    try {
      const auto lane = work.plan.lane;
      const bool access = lane == Lane::Query || lane == Lane::Load || lane == Lane::Maintenance;
      Action action;
      if (work.process) {
        action = [] { return Result{Message{MessageKind::Response, {}}}; };
      } else if (access) {
        action = [prepare = std::move(work.prepare)]() mutable {
          auto run = prepare();
          prepare = {};
          return run();
        };
      } else {
        action = work.prepare();
        work.prepare = {};
      }
      if (lane == Lane::Control) {
        execute(std::move(work), std::move(action));
      } else {
        auto& pool = access ? access_ : mutations_;
        // Keep a copy until submission succeeds, so dispatch allocation failures
        // still complete the accepted ticket and release its reservation.
        pool.submit([this, work, action = std::move(action)]() mutable {
          execute(std::move(work), std::move(action));
        });
      }
    } catch (...) {
      auto exception = std::current_exception();
      execute(std::move(work), [exception]() -> Result { std::rethrow_exception(exception); });
    }
  }
}
} // namespace folio::application::internal
