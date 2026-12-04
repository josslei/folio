#pragma once
#include "recovery/journal.hpp"
#include <folio/config/configuration.hpp>
#include <functional>

namespace folio::recovery {
/// Backend lifecycle-owned singleton. initialize/finalize are lifecycle-thread only,
/// outside admitted execution. Callers must not retain references past finalization.
/// No static/lazy construction or destructor persistence. Automatic attempts
/// are explicitly provisioned by Backend lifecycle using existing execution.
class RecoverySystem {
public:
  [[nodiscard]] static JournalResult<std::unique_ptr<RecoverySystem>>
  initialize(const config::StoragePaths& paths);
  /// Fatal programming error before initialization or after successful finalization.
  static RecoverySystem& instance();
  /// Nullable observation; same drained-lifetime contract as instance().
  static RecoverySystem* current();
  /// Reserved business dispatch semantics require their trusted execution guard.
  /// Journal itself continues treating all dispatch keys/payloads as opaque.
  static bool requires_open_validation(std::string_view dispatch_key);
  /// Borrowed capability; no ownership transfer. Execution must drain before finalize.
  Journal& journal();
  /// Dataset-isolated protected business payload namespace. Covered by the same
  /// Backend/root ownership; never inside Journal's Ticket namespace.
  const std::filesystem::path& payload_root() const { return payload_root_; }
  /// Runtime-only exclusive claim. Release makes unresolved work eligible; it
  /// neither closes the Ticket nor discharges durable responsibility. Identity
  /// must come from this System's validated native Ticket. Release claims before
  /// finalization; live claims retain the root lease and cause Busy. Exception-
  /// cleanup destruction safely orphans runtime claims without granting service access.
  [[nodiscard]] std::shared_ptr<void> claim(const std::string& identity, bool recovery = false);
  /// Runtime association check; coordination only, never business authorization.
  [[nodiscard]] bool claimed(const std::string& identity, bool recovery) const;
  /// Called only after confirmed durable closure. Closed work ceases restricting service.
  void resolved(const std::string& identity);
  /// Conservatively require discovery after a failed/uncertain establishment.
  void require_discovery();
  /// True while unknown or inactive outstanding work may affect service safety.
  [[nodiscard]] bool restricted() const;
  /// One bounded complete scan, selecting at most one inactive supported business Ticket using
  /// a rotating identity cursor. Run under exclusive Backend Recovery execution.
  /// Unsupported/unreadable work remains restricting, never treated as absent.
  /// After successful evidence reconciliation, also examines at most 16 Tickets
  /// and reclaims at most four Closed files; maintenance errors are diagnostic.
  [[nodiscard]] JournalResult<std::optional<Ticket>> discover_ticket();
  /// In-memory observations only; counts are from the latest complete discovery.
  /// Error codes/evidence never duplicate business payloads or establish fulfillment.
  enum class AttemptObservation { Completed, Blocked, Conflict, InvalidEvidence, Unavailable };
  struct AttemptDiagnostic {
    std::string identity;
    AttemptObservation observation;
  };
  /// Record a completed bounded attempt; observations never affect discharge or admission.
  void observe_attempt(std::string_view identity, AttemptObservation observation);
  struct Diagnostics {
    std::size_t outstanding = 0;
    std::size_t active = 0;
    std::size_t recovering = 0;
    std::size_t unsupported = 0;
    // Cumulative confirmed removals; a failed invocation may have removed more.
    std::size_t reclaimed = 0;
    bool maintenance_attempted = false;
    std::vector<AttemptDiagnostic> attempts;
    std::optional<JournalError> discovery_error;
    std::optional<JournalError> maintenance_error;
  };
  [[nodiscard]] Diagnostics diagnostics() const;
  /// Publish the current restriction after successful Catalog reconciliation.
  void refresh_restriction();
  /// Install with execution drained; callback must only enqueue notifications.
  void set_restriction_observer(std::function<void(bool)> observer);
  /// Refuses outstanding Ticket handles; no closure or maintenance is performed.
  [[nodiscard]] JournalStatus finalize();
  ~RecoverySystem();
  RecoverySystem(const RecoverySystem&) = delete;
  RecoverySystem& operator=(const RecoverySystem&) = delete;

private:
  explicit RecoverySystem(Journal journal, std::filesystem::path payload_root);
  struct WorkState;
  static void notify_restriction(const std::shared_ptr<WorkState>& work);
  std::optional<Journal> journal_;
  std::filesystem::path payload_root_;
  std::shared_ptr<WorkState> work_;
};
} // namespace folio::recovery
