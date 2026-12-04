#pragma once
#include "execution/command.hpp"
#include "recovery/system.hpp"
namespace folio::application::internal {
/// Per-instruction protection of a cohesive native Entry write. Destruction
/// releases runtime claims only. Durable closure requires explicit success.
class EntryWriteResponsibility {
public:
  explicit EntryWriteResponsibility(JournalEffect& evidence) : evidence_(evidence) {
    evidence_.evidence.ticket_id.reserve(36);
  }
  [[nodiscard]] core::storage::StorageResult<core::Id>
  establish(core::storage::NormalRepository::WriteInformation information, std::string_view bytes);
  /// Explicitly retire redundant payload and durably close. The owner must first
  /// confirm intended authoritative durability and matching Catalog completion.
  [[nodiscard]] recovery::JournalStatus close();

private:
  JournalEffect& evidence_;
  std::optional<recovery::Ticket> ticket_;
  std::shared_ptr<void> claim_;
  std::optional<std::filesystem::path> payload_;
};
/// Explicit bounded Record/Directory-Create envelope discovery. Registers durable contexts left
/// before Journal association and reconciles complete owned publication aliases.
/// Unknown/corrupt information remains blocking; no general Entry resolution.
[[nodiscard]] recovery::JournalStatus reconcile_entry_write_payloads();
/// Retire redundant intent bytes only after the owner has confirmed the intended
/// authoritative state. Must complete before closing/reclaiming the association.
[[nodiscard]] core::storage::StorageResult<std::monostate>
retire_entry_write_payload(const core::storage::NormalRepository::WriteInformation& information);
/// Reads and reconfirms the independently protected exact payload. No publication.
[[nodiscard]] core::storage::StorageResult<std::string>
read_entry_write_payload(const core::storage::NormalRepository::WriteInformation& information);
} // namespace folio::application::internal
