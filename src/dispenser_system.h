#pragma once
// System, the Dispenser's root actor (design/dispenser.md, "The root actor,
// halts and shutdown"; versions.md v0.2.23 e; model/Halts.tla): from
// outside, the only way in is an intention, handled in System's next turn
// (dispenser_frame.h's service); the only way to learn the result is its
// published state, polled. For the app's input and shutdown, and tests
// (tools/check_dispenser_headers.py).

#include <cstdint>

class Dispenser;

namespace dispenser {

enum class SystemState : std::uint8_t { Running, Paused, ShutDown };
enum class Intention : std::uint8_t { Pause, Resume, Shutdown };
void intend(Intention i);
SystemState state();

}  // namespace dispenser

// The passkey of a parent's turn (design/dispenser.md, "One call halts"):
// only the Dispenser constructs one, for System's turn today, so halting and
// resuming a child, and what the continuation does, can be called from
// nowhere else (v0.2.23 f: types only).
class ParentTurn {
    ParentTurn() = default;
    friend class ::Dispenser;

public:
    ParentTurn(const ParentTurn&) = delete;
    ParentTurn& operator=(const ParentTurn&) = delete;
};
