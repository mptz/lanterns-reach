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
// helps. At the end it prints what the claim is judged by.

#include <cstdint>
#include <random>
#include <vector>

#include "scenario.h"
#include "world_query.h"

class Renderer;

class Soak {
public:
    explicit Soak(const SoakParams& params);
    // Once a frame, after the world's mesh exists: submits new and pending
    // items, churns, samples, requests compaction moves. `dtMs` is the last
    // frame's time.
    void frame(Renderer& renderer, const WorldMesh& world, long frame, double dtMs);
    // The report (stderr); returns false if a criterion failed.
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
    std::vector<double> frameMs_;
    std::uint64_t allocsAtWarmup_ = 0, allocsAtEnd_ = 0, growthsAtWarmup_ = 0, growthsAtEnd_ = 0;
    long warmupFrames_ = 120;
    double contiguityMin_ = 1.0, occupancyMax_ = 0.0;
    std::uint32_t buffersMax_ = 0;
    std::uint64_t submitted_ = 0, retries_ = 0, moves_ = 0;
    double stageMs_ = 0.0;            // producer time staging meshes
    std::uint64_t stagedBytes_ = 0;
    std::size_t compactCursor_ = 0;
    bool started_ = false;
};
