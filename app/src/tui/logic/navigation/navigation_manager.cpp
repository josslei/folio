#include "tui/logic/navigation/navigation_manager.hpp"
#include <algorithm>
#include <stdexcept>

namespace folio::tui::navigation {
Manager::Manager(INavigable& shell, Location history_start,
                 std::function<void(const Location&)> changed, ConstructionServices* services)
    : shell_(shell), services_(services), history_start_(std::move(history_start)),
      history_{history_start_}, changed_(std::move(changed)) {
  // TODO(Navigation): Revisit the permanent Browser/Logs/Root history anchor when
  // the future Main Page is designed. Evaluate whether Main Page should become
  // the permanent initial history location.
  transition(history_start_);
}
Result Manager::transition(Location target, HistoryPolicy history,
                           std::optional<std::size_t> restore_cursor, EntryBehavior entry) {
  if (target.empty()) throw std::logic_error("Empty navigation destination");

  // Resolution is read-only. Reuse live ancestry, then look up any existing suffix.
  std::size_t prefix = 0;
  std::vector<std::shared_ptr<INavigable>> retained;
  retained.reserve(target.size());
  while (prefix < target.size() && prefix < current_.size() && prefix < resolved_.size() &&
         target[prefix] == current_[prefix]) {
    auto object = resolved_[prefix].object.lock();
    if (!object) break;
    retained.push_back(std::move(object));
    ++prefix;
  }
  const auto* registered = target.back().registration();
  if (entry == EntryBehavior::Exact && registered && !registered->visitable)
    throw std::logic_error("Navigation destination is not visitable");
  std::vector<ResolvedLevel> resolved(resolved_.begin(), resolved_.begin() + prefix);
  std::vector<bool> ancestors(navigable_ancestors_.begin(), navigable_ancestors_.begin() + prefix);
  resolved.reserve(target.size());
  ancestors.reserve(target.size());
  auto resolve_suffix = [&]() {
    auto* owner = retained.empty() ? &shell_ : retained.back().get();
    for (auto depth = resolved.size(); depth < target.size(); ++depth) {
      auto child = owner->resolve_child(target[depth], {target, depth});
      if (!child) return;
      resolved.push_back({child});
      ancestors.push_back(child->visitable({target, depth + 1}));
      owner = child.get();
      retained.push_back(std::move(child));
    }
  };
  resolve_suffix();

  // Factory access travels with the destination; no registration search or
  // construction of owning ancestors is required.
  const auto missing = resolved.size();
  auto* host = missing ? retained.back().get() : &shell_;
  std::shared_ptr<INavigable> prepared;
  if (missing < target.size()) {
    prepared = target.back().construct(services_);
    if (!prepared) throw std::logic_error("Navigation factory returned an empty destination");
    if (!prepared->represents(target.back(), {target, target.size()}) ||
        (entry == EntryBehavior::Exact && !prepared->visitable({target, target.size()})))
      throw std::logic_error("Navigation factory returned a different destination");
  } else if (entry == EntryBehavior::Exact && !ancestors.back())
    throw std::logic_error("Navigation destination is not visitable");

  // Resume consults the destination only, after factory restoration. It supplies
  // a complete descendant path; Manager does not recursively apply a policy.
  const auto requested = target;
  auto endpoint = prepared ? prepared : retained.back();
  std::shared_ptr<INavigable> continuation;
  INavigable* continuation_host = nullptr;
  std::size_t continuation_depth = target.size();
  if (entry == EntryBehavior::Resume) {
    if (auto resumed = endpoint->resume({target, target.size()})) {
      if (resumed->size() < target.size() ||
          !std::equal(target.begin(), target.end(), resumed->begin()))
        throw std::logic_error("Resume must remain beneath its declared destination");
      auto* owner = endpoint.get();
      for (auto depth = target.size(); depth < resumed->size(); ++depth) {
        auto child = owner->resolve_child((*resumed)[depth], {*resumed, depth});
        if (!child) {
          continuation_depth = depth;
          continuation_host = owner;
          continuation = resumed->back().construct(services_);
          if (!continuation ||
              !continuation->represents(resumed->back(), {*resumed, resumed->size()}) ||
              !continuation->visitable({*resumed, resumed->size()}))
            throw std::logic_error("Invalid Resume destination factory");
          break;
        }
        if (depth + 1 == resumed->size() && !child->visitable({*resumed, depth + 1}))
          throw std::logic_error("Resume destination is not visitable");
        owner = child.get();
        retained.push_back(std::move(child));
      }
      target = std::move(*resumed);
    }
  }

  if (target == requested && !endpoint->visitable({target, target.size()}))
    throw std::logic_error("Navigation destination is not visitable");

  const bool changed = target != current_;
  auto cursor = restore_cursor.value_or(cursor_);
  // Prepare only the affected Location. Never copy the History deque. For Push,
  // append provisionally before hosting; failures remove that uncommitted tail.
  Location replacement;
  const bool push = changed && !restore_cursor && history.edit == HistoryEdit::Push;
  if (changed && !restore_cursor && !push) replacement = target;
  resolved.reserve(target.size());
  ancestors.reserve(target.size());
  retained.reserve(retained.size() + target.size());
  if (push) history_.push_back(target);
  try {
    if (continuation) continuation_host->host(continuation, {target, continuation_depth});
    if (prepared) host->host(prepared, {requested, missing});
    if (prepared || target != requested) {
      resolved.clear();
      ancestors.clear();
      retained.clear();
      resolved.reserve(target.size());
      ancestors.reserve(target.size());
      retained.reserve(target.size());
      resolve_suffix();
      if (resolved.size() != target.size() || !ancestors.back())
        throw std::logic_error("Navigation host did not retain the destination path");
      if (resolved[requested.size() - 1].object.lock() != endpoint ||
          (continuation && retained.back() != continuation))
        throw std::logic_error("Navigation host replaced the prepared destination");
    }
  } catch (...) {
    if (push) history_.pop_back();
    throw;
  }
  if (!restore_cursor) {
    if (push) {
      if (history.forward == ForwardPolicy::Preserve) {
        // Move the prepared entry before Forward without copying any Location.
        for (auto i = history_.size() - 1; i > cursor_ + 1; --i)
          history_[i].swap(history_[i - 1]);
      } else {
        history_[cursor_ + 1].swap(history_.back());
        history_.resize(cursor_ + 2);
      }
      cursor = cursor_ + 1;
    } else {
      if (changed) history_[cursor].swap(replacement);
      if (history.forward == ForwardPolicy::Discard) history_.resize(cursor + 1);
    }
  }
  resolved_.swap(resolved);
  navigable_ancestors_.swap(ancestors);
  current_.swap(target);
  cursor_ = cursor;
  // An explicit arrival still applies when its Location equals Current Location:
  // local interaction may have moved a cursor since the previous arrival. This
  // also activates distinct History entries containing equal Location values.
  if (changed_) changed_(current_);
  return changed ? Result::Changed : Result::Unchanged;
}
Result Manager::down(const Target& target) {
  if (target.operation() != Operation::Down || target.source() != current_)
    throw std::logic_error("Structural target used outside its declared source context");
  return transition(target.destination(), target.history_policy(), {}, target.entry());
}
Result Manager::up(EntryBehavior entry, HistoryPolicy history) {
  for (auto depth = current_.size(); depth > 1;) {
    --depth;
    if (!navigable_ancestors_[depth - 1]) continue;
    auto target = current_;
    target.erase(target.begin() + static_cast<std::ptrdiff_t>(depth), target.end());
    return transition(std::move(target), history, {}, entry);
  }
  return Result::Unchanged;
}
Result Manager::cross(const Target& target) {
  if (target.operation() != Operation::Cross || target.source() != current_)
    throw std::logic_error(
        "Cross target used outside its declared source context or is structural");
  return transition(target.destination(), target.history_policy(), {}, target.entry());
}
Result Manager::history_back() {
  // TODO(Navigation): Once destinations expose explicit validity, skip confirmed
  // invalid historical locations and use History Start as the final fallback.
  // If restoration fails transiently, preserve the entry and navigation state;
  // an activation exception alone does not establish permanent invalidity.
  return cursor_ ? transition(history_[cursor_ - 1], {}, cursor_ - 1) : Result::Unchanged;
}
Result Manager::history_forward() {
  return cursor_ + 1 < history_.size() ? transition(history_[cursor_ + 1], {}, cursor_ + 1)
                                       : Result::Unchanged;
}
Result Manager::contextual_back() {
  // TODO(Navigation): Extend this unified Escape decision in priority order as
  // the corresponding interaction contexts are implemented:
  // if a Dialog/overlay is active, let it consume Escape without navigating;
  // else if editing, request safe Editor exit to Viewer, confirming unsaved
  // Drafts; cancellation must leave Location and History unchanged;
  // else if viewing a Record, restore its Cross Push source through History;
  // else in Browser content, perform Structural Up; Section Roots are presented
  // by their corresponding TopBar sections;
  // else at Top Bar, consume Escape as a no-op.
  // Shell handles Record alerts, Drawer and exact History return before this
  // structural fallback. BrowserPage reflects committed roots as TopBar focus.
  // Do not extend this into a universal Up-first policy for future contexts.
  return up();
}
} // namespace folio::tui::navigation
