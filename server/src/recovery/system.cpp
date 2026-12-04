#include "recovery/system.hpp"
#include "codec/move_recovery.hpp"
#include "codec/record_write_recovery.hpp"
#include "operations/record_write_recovery.hpp"
#include <folio/core/types.hpp>
#include <folio/io/path.hpp>
#include <sodium.h>
#include <mutex>
#include <map>
#include <set>
#include <stdexcept>

namespace folio::recovery {
struct RecoverySystem::WorkState {
  std::mutex mutex;
  std::set<std::string> open;
  std::set<std::string> active;
  std::set<std::string> recovering;
  bool discovery_required = true;
  bool last_restriction = true;
  std::string cursor;
  Diagnostics diagnostics;
  std::map<std::string, AttemptObservation> attempts;
  std::function<void(bool)> observer;
  bool restricted() const {
    if (discovery_required || !recovering.empty()) return true;
    for (const auto& id : open)
      if (!active.contains(id)) return true;
    return false;
  }
};
namespace {
std::mutex lifecycle_mutex;
RecoverySystem* active = nullptr;
JournalError failure(JournalErrorCode code, std::string message) {
  return {code, std::move(message), {}, {}};
}
// Length-prefixed canonical dataset paths separate configurations sharing State.
std::string dataset_key(const config::StoragePaths& paths) {
  std::string input;
  for (const auto& path : {paths.normal_root, paths.vault_root}) {
    auto text = path.generic_string();
    input += std::to_string(text.size()) + ":" + text;
  }
  core::ensure_sodium_initialized();
  unsigned char hash[32];
  crypto_generichash(hash, sizeof(hash), reinterpret_cast<const unsigned char*>(input.data()),
                     input.size(), nullptr, 0);
  char encoded[65];
  sodium_bin2hex(encoded, sizeof(encoded), hash, sizeof(hash));
  return encoded;
}
} // namespace
RecoverySystem::RecoverySystem(Journal journal, std::filesystem::path payload_root)
    : journal_(std::move(journal)), payload_root_(std::move(payload_root)),
      work_(std::make_shared<WorkState>()) {}
JournalResult<std::unique_ptr<RecoverySystem>>
RecoverySystem::initialize(const config::StoragePaths& paths) {
  std::lock_guard lock(lifecycle_mutex);
  if (active) return failure(JournalErrorCode::Busy, "Recovery System already initialized");
  auto validated = config::validate_effective_paths(paths);
  if (auto* error = std::get_if<config::ConfigurationError>(&validated))
    return failure(JournalErrorCode::InvalidArgument, error->message);
  std::error_code ec;
  auto state = std::filesystem::weakly_canonical(paths.application.state, ec);
  if (ec) return failure(JournalErrorCode::Io, "Cannot resolve Recovery State root");
  auto canonical = std::get<config::StoragePaths>(std::move(validated));
  for (auto* path : {&canonical.normal_root, &canonical.vault_root}) {
    *path = std::filesystem::weakly_canonical(*path, ec);
    if (ec) return failure(JournalErrorCode::Io, "Cannot resolve Recovery dataset root");
  }
  auto root = state / "recovery" / "backend" / dataset_key(canonical);
  auto payload_root = root;
  payload_root += ".payloads";
  for (const auto& transient :
       {std::optional<std::filesystem::path>{paths.application.cache}, paths.application.runtime}) {
    if (!transient) continue;
    auto resolved = std::filesystem::weakly_canonical(*transient, ec);
    if (ec) return failure(JournalErrorCode::Io, "Cannot resolve transient root");
    if (io::contains_path(resolved, root) || io::contains_path(resolved, payload_root))
      return failure(JournalErrorCode::InvalidArgument,
                     "Recovery information must be outside Cache and Runtime");
  }
  auto acquired = Journal::acquire(root);
  if (auto* error = std::get_if<JournalError>(&acquired)) return *error;
  auto owner = std::unique_ptr<RecoverySystem>(
      new RecoverySystem(std::get<Journal>(std::move(acquired)), std::move(payload_root)));
  active = owner.get();
  return owner;
}
RecoverySystem* RecoverySystem::current() {
  std::lock_guard lock(lifecycle_mutex);
  return active;
}
RecoverySystem& RecoverySystem::instance() {
  std::lock_guard lock(lifecycle_mutex);
  if (!active) throw std::logic_error("Recovery System is not initialized");
  return *active;
}
bool RecoverySystem::requires_open_validation(std::string_view key) {
  return key == codec::move_recovery::dispatch_key ||
         key == codec::record_write_recovery::save_key ||
         key == codec::record_write_recovery::create_key ||
         key == codec::record_write_recovery::directory_create_key;
}
Journal& RecoverySystem::journal() {
  if (!journal_) throw std::logic_error("Recovery System is finalized");
  return *journal_;
}
bool RecoverySystem::restricted() const {
  std::lock_guard lock(work_->mutex);
  return work_->restricted();
}
RecoverySystem::Diagnostics RecoverySystem::diagnostics() const {
  std::lock_guard lock(work_->mutex);
  auto result = work_->diagnostics;
  result.outstanding = work_->open.size();
  result.active = work_->active.size();
  result.recovering = work_->recovering.size();
  for (const auto& [id, observation] : work_->attempts)
    result.attempts.push_back({id, observation});
  return result;
}
void RecoverySystem::observe_attempt(std::string_view identity, AttemptObservation observation) {
  std::lock_guard lock(work_->mutex);
  const std::string id(identity);
  // Only unresolved identities are retained, bounded by validated discovery.
  if (work_->open.contains(id)) work_->attempts.insert_or_assign(id, observation);
}
bool RecoverySystem::claimed(const std::string& identity, bool recovery) const {
  std::lock_guard lock(work_->mutex);
  return work_->active.contains(identity) && work_->recovering.contains(identity) == recovery;
}
void RecoverySystem::refresh_restriction() {
  notify_restriction(work_);
}
void RecoverySystem::notify_restriction(const std::shared_ptr<WorkState>& work) {
  std::function<void(bool)> observer;
  bool value;
  {
    std::lock_guard lock(work->mutex);
    value = work->restricted();
    if (value == work->last_restriction) return;
    work->last_restriction = value;
    observer = work->observer;
  }
  if (observer) observer(value);
}
void RecoverySystem::set_restriction_observer(std::function<void(bool)> observer) {
  std::lock_guard lock(work_->mutex);
  work_->observer = std::move(observer);
  work_->last_restriction = work_->restricted();
}
std::shared_ptr<void> RecoverySystem::claim(const std::string& identity, bool recovery) {
  const auto work = work_;
  {
    std::lock_guard lock(work->mutex);
    if (work->active.contains(identity)) throw std::logic_error("Recovery work already active");
    try {
      work->open.insert(identity);
      work->active.insert(identity);
      if (recovery) work->recovering.insert(identity);
    } catch (...) {
      work->active.erase(identity);
      work->recovering.erase(identity);
      throw;
    }
  }
  // Keep the root lease even if a native caller retains the claim independently
  // of its handle. Shared coordination state also survives exception-cleanup
  // destruction of RecoverySystem; no deleter references a destroyed singleton.
  try {
    return std::shared_ptr<void>(
        new std::string(identity), [work, lease = journal_->state_](void* value) {
          std::unique_ptr<std::string> id(static_cast<std::string*>(value));
          {
            std::lock_guard lock(work->mutex);
            work->active.erase(*id);
            work->recovering.erase(*id);
          }
          // Runtime cleanup does not allocate/copy/invoke fallible observers.
          // Admission reads the state immediately; Backend polling notifies later.
        });
  } catch (...) {
    std::lock_guard lock(work->mutex);
    work->active.erase(identity);
    work->recovering.erase(identity);
    throw;
  }
}
void RecoverySystem::resolved(const std::string& identity) {
  {
    std::lock_guard lock(work_->mutex);
    work_->open.erase(identity);
    work_->attempts.erase(identity);
  }
}
void RecoverySystem::require_discovery() {
  {
    std::lock_guard lock(work_->mutex);
    work_->discovery_required = true;
  }
}
JournalResult<std::optional<Ticket>> RecoverySystem::discover_ticket() {
  {
    std::lock_guard lock(work_->mutex);
    work_->diagnostics.maintenance_attempted = false;
  }
  auto establishment = journal().reconcile_open();
  std::optional<JournalError> establishment_problem;
  if (auto* error = std::get_if<JournalError>(&establishment)) establishment_problem = *error;
  auto payloads = application::internal::reconcile_entry_write_payloads();
  std::optional<JournalError> payload_problem;
  if (auto* error = std::get_if<JournalError>(&payloads)) payload_problem = *error;
  // Namespace ambiguity restricts service and reclamation, but is not a reason
  // to starve independently validated existing work. Strict enumeration remains
  // mandatory for new envelope associations and ordinary Journal consumers.
  auto enumeration = journal().observe_namespace();
  std::set<std::string> open, eligible, seen, closed;
  // Uncertain payloads keep service restricted, but must not prevent independent
  // supported Tickets from receiving their bounded continuation attempt.
  std::optional<JournalError> unreadable = establishment_problem ? std::move(establishment_problem)
                                           : payload_problem     ? std::move(payload_problem)
                                                                 : enumeration.uncertainty;
  std::size_t unsupported = 0;
  for (const auto& observation : enumeration.tickets) {
    seen.insert(observation.identity);
    auto acquired = journal().access(observation.identity);
    if (auto* error = std::get_if<JournalError>(&acquired)) {
      open.insert(observation.identity);
      if (!unreadable) unreadable = *error;
      continue;
    }
    auto history = std::get<Ticket>(acquired).history();
    if (auto* error = std::get_if<JournalError>(&history)) {
      open.insert(observation.identity);
      if (!unreadable) unreadable = *error;
      continue;
    }
    const auto& events = std::get<TicketHistory>(history);
    if (events.closed) {
      closed.insert(observation.identity);
      continue;
    }
    open.insert(observation.identity);
    if (events.events.front().dispatch_key == codec::move_recovery::dispatch_key ||
        events.events.front().dispatch_key == codec::record_write_recovery::save_key ||
        events.events.front().dispatch_key == codec::record_write_recovery::create_key ||
        events.events.front().dispatch_key == codec::record_write_recovery::directory_create_key)
      eligible.insert(observation.identity);
    else
      ++unsupported;
  }
  std::optional<std::string> selected;
  {
    std::lock_guard lock(work_->mutex);
    // Discovery holds the exclusive Recovery execution slot: no normal Open/Close races.
    for (const auto& previous : work_->open) {
      if (closed.contains(previous)) continue;
      open.insert(previous);
      if (!seen.contains(previous) && !unreadable)
        unreadable =
            JournalError{JournalErrorCode::Incomplete,
                         "Previously observed Open Ticket is missing; closure is not established",
                         {previous, {}, Persistence::Unknown},
                         {}};
    }
    work_->open = std::move(open);
    std::erase_if(work_->attempts,
                  [&](const auto& item) { return !work_->open.contains(item.first); });
    work_->discovery_required = unreadable.has_value();
    work_->diagnostics.discovery_error = unreadable;
    work_->diagnostics.unsupported = unsupported;
    for (const auto& active : work_->active)
      eligible.erase(active);
    if (!eligible.empty()) {
      auto next = eligible.upper_bound(work_->cursor);
      if (next == eligible.end()) next = eligible.begin();
      selected = *next;
      work_->cursor = *next;
    }
  }
  // Reconcile/retire protected envelopes BEFORE removing their Closed association.
  // Otherwise an envelope left by an interrupted retirement could be rediscovered
  // as a fresh responsibility after its Closed Ticket has been reclaimed.
  if (!unreadable) {
    {
      std::lock_guard lock(work_->mutex);
      work_->diagnostics.maintenance_attempted = true;
    }
    auto maintained = journal().maintain(16, 4);
    std::lock_guard lock(work_->mutex);
    if (auto* error = std::get_if<JournalError>(&maintained))
      work_->diagnostics.maintenance_error = *error;
    else {
      work_->diagnostics.maintenance_error.reset();
      work_->diagnostics.reclaimed += std::get<std::size_t>(maintained);
    }
  }
  // Do not briefly advertise readiness between scanning and Catalog reconciliation.
  // Successful completion of the Recovery Composite calls refresh_restriction().
  if (!selected) {
    if (unreadable) return *unreadable;
    if (unsupported)
      return failure(JournalErrorCode::Unsupported,
                     "Open work has no supported dispatch semantics");
    if (restricted()) return failure(JournalErrorCode::Busy, "Open Recovery work is still active");
    return std::optional<Ticket>{};
  }
  auto acquired = journal().access(*selected);
  if (auto* error = std::get_if<JournalError>(&acquired)) return *error;
  return std::optional<Ticket>{std::get<Ticket>(std::move(acquired))};
}
JournalStatus RecoverySystem::finalize() {
  std::lock_guard lock(lifecycle_mutex);
  if (!journal_) return std::monostate{};
  if (journal_->has_handles())
    return failure(JournalErrorCode::Busy, "Recovery Ticket handles remain at finalization");
  journal_.reset();
  active = nullptr;
  return std::monostate{};
}
RecoverySystem::~RecoverySystem() {
  {
    std::lock_guard lock(work_->mutex);
    work_->observer = {};
  }
  // Exception cleanup fallback only. Outstanding handles retain the native root
  // lease; no durable responsibility is discharged even after failed finalization.
  std::lock_guard lock(lifecycle_mutex);
  if (active == this) active = nullptr;
}
} // namespace folio::recovery
