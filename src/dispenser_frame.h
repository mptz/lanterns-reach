#pragma once
// The frame thread's side of the Dispenser (versions.md v0.2.23 c, e): a
// turn handed to the worker (lockstep: the baton over and back; without a
// worker, here), and System's turn once a frame. For the build's driver and
// the app's frame loop (tools/check_dispenser_headers.py).

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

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
// The frame thread's quiescent point, at the end of every frame (v0.2.24);
// with free-running workers, an attempt there too (v0.2.31). Offline across
// every wait that may block (the pacing wait in drawing a frame, a minimised
// window), online again before anything shared is read.
void frameQuiescent();
void frameOffline();
void frameOnline();
// The calling thread's offline and online (v0.2.32 b: the frame thread's,
// or a worker's inside its turn, as the build's wait for its workers runs
// in the Surveyor's turn on the urgent worker).
void offline();
void online();
// Whether turns on the urgent lane run on the urgent worker (lockstep and
// free-running), or are run by their caller (inline).
bool urgentWorker();
// Lockstep: the urgent worker's next turn handed over, and waited for (it
// pulls only when handed one, so its turns fall where the caller puts them);
// returns once it has run the turn or found nothing to pull. Otherwise
// nothing (it pulls whenever woken).
void handUrgent();
// Reclamation's counts (telemetry): retired, freed, pending, the most
// pending at once; G; the oldest pending cleanup's age in grace periods (G's
// steps since it was retired) and in microseconds, 0 with none (v0.2.25 c).
struct Reclaimed {
    std::uint64_t retired = 0, freed = 0;
    std::size_t pending = 0, mostPending = 0;
    std::uint64_t grace = 0, oldestGraces = 0, oldestUs = 0;
};
Reclaimed reclaimed();
// Each worker's time in turns so far, in seconds (v0.2.35: duty cycles,
// from the difference of two samples over the time between them, `at`):
// the pool's by index (lockstep's one worker; none inline), then the
// urgent worker's. A turn still running counts the part done.
struct Busy {
    std::vector<double> poolSeconds;
    double urgentSeconds = 0;
    double at = 0;  // when taken (steady clock, seconds)
};
Busy busy();
// Counts (tests, telemetry): batches run, pulls that found nothing.
std::uint64_t batchesRun();
std::uint64_t emptyPulls();

}  // namespace dispenser
