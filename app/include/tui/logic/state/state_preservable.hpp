#pragma once
namespace folio::tui {
/// Capability of logical page units; independent of navigation and payload type.
class IStatePreservable {
public:
  virtual ~IStatePreservable() = default;
  virtual void preserve() noexcept = 0;
  virtual void restore() noexcept = 0;
};
} // namespace folio::tui
