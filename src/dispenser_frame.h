#pragma once
// The frame thread's side of the Dispenser (versions.md v0.2.23 c, e): a
// turn handed to the worker (lockstep: the baton over and back; without a
// worker, here), and System's turn once a frame. For the build's driver and
// the app's frame loop (tools/check_dispenser_headers.py).

#include <cstdint>
#include <optional>

#include "dispenser_source.h"

namespace dispenser {

// What ran: the source and the goal actor of the batch.
struct Ran {
    DispenserSource* source = nullptr;
    GoalActor* goal = nullptr;
};
// The best advertised source not halted, pulled within the budget and its
// batch's turn run; none if nothing ran.
std::optional<Ran> runOne(const Budget& budget);
// System's turn (dispenser_system.h): its intentions and continuations.
void service();
// Counts (tests, telemetry): batches run, pulls that found nothing.
std::uint64_t batchesRun();
std::uint64_t emptyPulls();

}  // namespace dispenser
