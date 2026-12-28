#pragma once
// The worker marker (invariant/dispenser/worker-marker; versions.md v0.2.23
// d): a thread-local mark the Dispenser sets around each turn it runs, which
// the Cartographer's entry checks read (invariant/cartographer/worker-turns-only).
// A header of its own, allowed across the Cartographer's include boundary
// (tools/check_includes.py), so the Cartographer reads the mark without
// knowing the Dispenser.
//
// Who may set what, by construction (each scope's constructor private to
// the one that opens it):
//   - Turn: the Dispenser, around a pool worker's turn, which generates
//     (not the urgent worker's: the Surveyor's turn doesn't), and the tests'
//     inline executor (TerrainBuilder with no Dispenser);
//   - HeightEstimate: TerrainSource::heightAt alone, a synchronous
//     estimate from any thread (the plan's height probes in the Surveyor's
//     turn; the player's ground and the jump's aim on the frame thread). It
//     admits the
//     Cartographer's estimateSurface, never its generate;
//   - TestTurn: tests and tools (the terrain dump), which call the
//     Cartographer directly.

class Dispenser;
class TerrainBuilder;
class TerrainSource;

namespace worker {

// In a generation turn: a pool worker's goal actor's (or a test's) turn;
// not the urgent worker's.
bool inTurn();
// In a turn, or in TerrainSource's height estimate.
bool mayEstimateHeight();

class Turn {
    friend class ::Dispenser;
    friend class ::TerrainBuilder;  // the tests' inline executor (no Dispenser)
    Turn();

public:
    ~Turn();
    Turn(const Turn&) = delete;
    Turn& operator=(const Turn&) = delete;
};

class HeightEstimate {
    friend class ::TerrainSource;
    HeightEstimate();

public:
    ~HeightEstimate();
    HeightEstimate(const HeightEstimate&) = delete;
    HeightEstimate& operator=(const HeightEstimate&) = delete;
};

// Tests and tools only: stands in for a worker's turn.
class TestTurn {
public:
    TestTurn();
    ~TestTurn();
    TestTurn(const TestTurn&) = delete;
    TestTurn& operator=(const TestTurn&) = delete;
};

}  // namespace worker
