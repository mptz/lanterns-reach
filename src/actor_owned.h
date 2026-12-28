#pragma once
// State only an actor's own turn may touch (design/concurrency.md, "The
// actor convention"; versions.md v0.2.23 f): `get` needs the turn's
// passkey, which only the Dispenser constructs, so code outside the turn
// can't reach it. Types only, no runtime check: it inlines to a plain
// member access. Its first uses come with the first actors that keep
// turn-only state (the World, the Vicinity); `ParentTurn`
// (dispenser_system.h), `GoalTurn` and `ClientTurn` (goal_source.h) are the
// passkeys built so far.

#include <utility>

template <class T, class Key>
class ActorOwned {
public:
    ActorOwned() = default;
    template <class... Args>
    explicit ActorOwned(std::in_place_t, Args&&... args) : value_(std::forward<Args>(args)...) {}
    T& get(Key&) { return value_; }
    const T& get(Key&) const { return value_; }

private:
    T value_{};
};
