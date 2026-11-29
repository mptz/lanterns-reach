#pragma once
// The mesh pool soak (versions.md v0.2.6 step d; the scenario's
// `render.soak`): many render items besides the world's, copies of the
// world's mesh at origins on a grid around its chunk, each altered so sizes
// spread over two or three decades (a seeded fraction of its quads, repeated
// a seeded power of two times: repeats draw the same faces again, hidden by
// the depth test, so they cost vertices and bytes, not a different image),
// replaced or retired and revived at a churn rate, so pool ranges free and
// reallocate in mixed sizes while frames run. With `compact`, it moves
// ranges while the health metric is below its floor, to show whether moving
// helps. Its statistics are registry metrics (soak.*, and the engine's and
// renderer's); at the end it prints what the claim is judged by, read from
// the registry's run window (after the 120-frame warm-up).

#include <cstdint>
#include <random>
#include <vector>

#include "scenario.h"
#include "telemetry.h"
#include "world_query.h"

class Renderer;

class Soak {
public:
    explicit Soak(const SoakParams& params);
    // Once a frame, after the world's mesh exists: submits new and pending
    // items, churns, samples, requests compaction moves.
    void frame(Renderer& renderer, const WorldMesh& world, long frame);
    // The report (the log), from the registry; returns false if a
    // criterion failed.
    bool report(const Renderer& renderer) const;

private:
    struct Item {
        std::uint64_t version = 0;
        bool live = false;
        bool pending = false;  // built but not yet staged (staging was short)
        WorldMesh mesh;
    };
    void build(Item& item, std::uint32_t index, const WorldMesh& world);

    SoakParams params_;
    std::mt19937_64 rng_;
    std::vector<Item> items_;  // render items 1..copies
    double churnCarry_ = 0.0;
    std::uint64_t nextVersion_ = 1;
    struct Metrics {
        telemetry::CounterId staged, retries, moves, stagedBytes;
        telemetry::HistogramId stageNs;                    // producer time staging one mesh
        telemetry::HistogramId contiguity, occupancy;      // per mille, sampled every 30 frames
        telemetry::HistogramId buffers;                    // pool buffers, sampled with them
    } m_;
    std::size_t compactCursor_ = 0;
    bool started_ = false;
};
