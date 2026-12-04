#pragma once
#include <folio/persistence/persistence.hpp>

#include <folio/core/result.hpp>
#include <folio/io/filesystem.hpp>

#include <cstdint>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace folio::recovery {
namespace internal {
struct JournalState;
}

enum class EventKind { Open, Append, Close };
struct JournalEvent {
  std::string ticket_id;
  std::uint64_t sequence;
  EventKind kind;
  std::string dispatch_key;
  std::string information;
  bool operator==(const JournalEvent&) const = default;
};
enum class Persistence { NotPublished, Published, Durable, Unknown };
struct Evidence {
  std::string ticket_id;
  std::optional<std::uint64_t> sequence;
  Persistence persistence = Persistence::NotPublished;
};
enum class JournalErrorCode {
  InvalidArgument,
  Io,
  Busy,
  NotFound,
  Closed,
  Corrupt,
  Unsupported,
  LimitExceeded,
  Incomplete
};
struct JournalError {
  JournalErrorCode code;
  std::string message;
  Evidence evidence;
  std::variant<std::monostate, persistence::FileError, io::ReadError> cause;
};
template <class T> using JournalResult = core::Result<T, JournalError>;
using JournalStatus = JournalResult<std::monostate>;

/// Fatal propagation with conservative persistence evidence; never an operational Result.
/// The original exception remains available for lifecycle fatal reporting.
struct JournalFatal : std::exception {
  Evidence evidence;
  std::exception_ptr cause;
  JournalFatal(Evidence value, std::exception_ptr failure) noexcept;
  const char* what() const noexcept override;
};

struct TicketHistory {
  std::vector<JournalEvent> events;
  bool closed = false;
};
/// Discovery only: identity/name observed, no claim of valid or complete Ticket History.
struct TicketObservation {
  std::string identity;
};

class Journal;
/// Move-only runtime access. Shared internal ownership keeps the root lease alive
/// after Journal destruction. Destruction performs no durable action. Methods are
/// serialized with other handles and maintenance; moved-from handles are unusable.
class Ticket {
public:
  Ticket(Ticket&&) noexcept = default;
  Ticket& operator=(Ticket&&) noexcept = default;
  Ticket(const Ticket&) = delete;
  Ticket& operator=(const Ticket&) = delete;
  [[nodiscard]] const std::string& identity() const noexcept;
  /// Complete validated history, bounded to 4096 Events and 16 MiB encoded bytes.
  /// Validates one Ticket file; confirms durability and reconciles recognizable
  /// incomplete tails. Ambiguous/corrupt information remains protected.
  [[nodiscard]] JournalResult<TicketHistory> history() const;
  /// Confirmed durable append; rejects Closed, incomplete or unvalidated history.
  /// Failure may retain publication: inspect evidence/history before repeating intent.
  [[nodiscard]] JournalStatus append(std::string_view information);
  /// Explicit durable closure; repeated closure reports Closed, never reopens.
  /// Caller alone determines business eligibility.
  [[nodiscard]] JournalStatus close();

private:
  friend class Journal;
  Ticket(std::shared_ptr<internal::JournalState> state, std::string identity);
  std::shared_ptr<internal::JournalState> state_;
  std::string identity_;
};

/// Standalone Backend infrastructure, independent of Command IR and business Storage.
/// One exclusive cooperating owner per dedicated root; no concurrent external
/// content/namespace modification. Reconciliation assumes synchronized prefix
/// bytes remain intact; recognizable short final Frames may be truncated.
/// POSIX directory fsync required; Windows is unsupported.
class Journal {
public:
  Journal(Journal&&) noexcept = default;
  Journal& operator=(Journal&&) noexcept = default;
  Journal(const Journal&) = delete;
  Journal& operator=(const Journal&) = delete;
  /// Canonical absolute root without symlink components; establishes ancestor links.
  [[nodiscard]] static JournalResult<Journal> acquire(const std::filesystem::path& root);
  /// Allocates independent UUID identity; returns usable access only after durability.
  /// Dispatch key: 1..256 opaque non-NUL bytes; information: at most 1 MiB.
  [[nodiscard]] JournalResult<Ticket> open(std::string_view dispatch_key,
                                           std::string_view information);
  /// Access validates full history and confirms its file/namespace durability.
  [[nodiscard]] JournalResult<Ticket> access(std::string_view identity);
  /// Explicit establishment reconciliation under the exclusive root lease.
  /// Promotes complete valid unpublished Open stages without overwriting; confirms
  /// publication and cleans verified aliases. Recognizable incomplete prepublication
  /// Open stages have no logical Event and may be durably discarded. Corrupt,
  /// unsupported, conflicting or unrecognized information remains preserved.
  /// Bounded to 8192 root objects; no Entry/business payload interpretation.
  [[nodiscard]] JournalStatus reconcile_open();
  /// Bounded complete namespace observation or error; never silently skips anomalies.
  /// No payload reads and no automatic discovery/dispatch.
  [[nodiscard]] JournalResult<std::vector<TicketObservation>> enumerate(std::size_t limit = 4096);
  struct NamespaceObservation {
    std::vector<TicketObservation> tickets;
    std::optional<JournalError> uncertainty;
  };
  /// Bounded partial namespace observation for Recovery/diagnostics. Anomalies remain explicit;
  /// independently named Tickets still require access/history validation. Never authorizes absence,
  /// association, closure or reclamation from an incomplete namespace.
  [[nodiscard]] NamespaceObservation observe_namespace();
  /// Explicit bounded maintenance: at most ticket_limit Tickets and removal_budget
  /// whole-Ticket file removals.
  /// Only durably Closed Tickets are unlinked and namespace-synchronized.
  /// Returns number durably removed. Open Tickets are untouched.
  [[nodiscard]] JournalResult<std::size_t> maintain(std::size_t ticket_limit = 16,
                                                    std::size_t removal_budget = 4096);

private:
  friend class RecoverySystem;
  /// Lifecycle check only, after all execution has drained.
  [[nodiscard]] bool has_handles() const noexcept { return state_.use_count() != 1; }
  explicit Journal(std::shared_ptr<internal::JournalState> state);
  std::shared_ptr<internal::JournalState> state_;
};
} // namespace folio::recovery
