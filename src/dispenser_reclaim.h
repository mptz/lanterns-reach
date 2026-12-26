#pragma once
// Retiring through the Dispenser's reclamation (design/dispenser.md,
// "Reclamation"; qsbr.h; versions.md v0.2.24): after its owner has unlinked
// it, an object's use ends now and its life later, once every participating
// thread has passed a quiescent point. For the owners that retire (the
// GoalSource's cleanups today; tools/check_dispenser_headers.py).

#include <functional>

namespace dispenser {

// `cleanup` frees what the caller unlinked; it runs after a grace period (on
// the worker, at its next attempt; or at the Dispenser's end).
void retire(std::function<void()> cleanup);

}  // namespace dispenser
