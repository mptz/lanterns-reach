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
//   - Turn: the Dispenser, around a turn on its worker (and the tests'
//     inline executor, TerrainBuilder with no Dispenser);
//   - HeightEstimate: TerrainSource::heightAt alone, the one synchronous
//     call the frame thread makes (the plan's height probes, the player's
//     ground, the jump's aim; arc 3 keeps them synchronous). It admits the
//     Cartographer's estimateSurface, never its generate;
//   - TestTurn: tests and tools (the terrain dump), which call the
//     Cartographer directly.

class Dispenser;
class TerrainBuilder;
class TerrainSource;

namespace worker {

// In a turn: a worker's (or a test's) goal or function actor's turn.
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
