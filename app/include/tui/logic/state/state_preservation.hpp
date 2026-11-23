#pragma once
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <vector>
#include <utility>
namespace folio::tui {
/// Shell-owned session storage. Opaque identities reference stable declarations,
/// never UI instances. The facility does not interpret those declarations.
class StatePreservation {
  class EntryBase {
  public:
    virtual ~EntryBase() = default;
  };
  template <class State>
  class Entry final : public EntryBase {
  public:
    static_assert(std::is_nothrow_move_constructible_v<State>);
    std::optional<State> payload;
  };

public:
  /// Allocate empty storage during construction, before destructor-time transfers.
  template <class State> void prepare(const void* identity) {
    for (const auto& entry : entries_)
      if (entry.identity == identity) {
        if (!dynamic_cast<Entry<State>*>(entry.payload.get()))
          throw std::logic_error("State preservation payload type mismatch");
        return;
      }
    entries_.push_back({identity, std::make_unique<Entry<State>>()});
  }

  /// Requires prepare<State>(identity). Transfers never allocate or copy payloads.
  template <class State> void preserve(const void* identity, State&& state) noexcept {
    entry<State>(identity).payload.emplace(std::move(state));
  }
  template <class State> std::optional<State> restore(const void* identity) noexcept {
    auto& payload = entry<State>(identity).payload;
    auto result = std::move(payload);
    payload.reset();
    return result;
  }
  template <class State> bool empty(const void* identity) const noexcept {
    return !entry<State>(identity).payload;
  }

private:
  template <class State> Entry<State>& entry(const void* identity) const noexcept {
    for (const auto& entry : entries_)
      if (entry.identity == identity) {
        if (auto* typed = dynamic_cast<Entry<State>*>(entry.payload.get())) return *typed;
        break;
      }
    std::terminate(); // Missing preparation or inconsistent payload type.
  }
  struct StoredEntry {
    const void* identity;
    std::unique_ptr<EntryBase> payload;
  };
  std::vector<StoredEntry> entries_;
};
} // namespace folio::tui
