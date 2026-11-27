#pragma once

#include <array>
#include <variant>

namespace folio::core {

// Rule vocabulary, not implementations of Event/Habit Records.
enum class CompositionType { Log, Document, Todo, Event, Habit };
struct RootOwner {};
using OwnerType = std::variant<RootOwner, CompositionType>;
enum class CompositionPermission { Allowed, Forbidden, Unresolved };

constexpr CompositionPermission composition_permission(OwnerType owner, CompositionType child) {
  using P = CompositionPermission;
  if (static_cast<unsigned>(child) >= 5) return P::Forbidden;
  if (std::holds_alternative<RootOwner>(owner)) return P::Allowed;
  constexpr std::array<std::array<P, 5>, 5> rules{
      {{P::Forbidden, P::Allowed, P::Allowed, P::Allowed, P::Allowed},
       {P::Forbidden, P::Allowed, P::Allowed, P::Allowed, P::Allowed},
       {P::Forbidden, P::Forbidden, P::Forbidden, P::Forbidden, P::Forbidden},
       {P::Forbidden, P::Allowed, P::Allowed, P::Forbidden, P::Forbidden},
       {P::Forbidden, P::Unresolved, P::Unresolved, P::Unresolved, P::Unresolved}}};
  const auto row = static_cast<unsigned>(std::get<CompositionType>(owner));
  const auto col = static_cast<unsigned>(child);
  if (row >= rules.size() || col >= rules.front().size()) return P::Forbidden;
  return rules[row][col];
}

struct PermittedChildren {
  std::array<bool, 5> allowed{};
  std::array<bool, 5> unresolved{};
};
constexpr PermittedChildren permitted_children(OwnerType owner) {
  PermittedChildren result;
  for (unsigned index = 0; index != 5; ++index) {
    const auto permission = composition_permission(owner, static_cast<CompositionType>(index));
    result.allowed[index] = permission == CompositionPermission::Allowed;
    result.unresolved[index] = permission == CompositionPermission::Unresolved;
  }
  return result;
}
} // namespace folio::core
