#pragma once
// The terrain's source (proposals/surveyor-overhaul.md stage 4a): the
// Cartographer and the server's key provider for one world seed, owned by
// the Surveyor. A request is generated, and a height estimated, with the
// keys it lacks derived and given at once (a missing key is a fact, not a
// wait). The inline executor stands in for a goal actor's turn until the
// Dispenser (versions.md, Stand-ins in v0.2): each call opens the
// Cartographer's entry guard on the calling thread.

#include <string>

#include "cartographer/cartographer.h"

class TerrainSource {
public:
    // `seed` is the world seed's string (ASCII).
    explicit TerrainSource(const std::string& seed);
    TerrainSource(const TerrainSource&) = delete;
    TerrainSource& operator=(const TerrainSource&) = delete;
    cartographer::Result generate(const cartographer::Request& q);
    // An estimate of the ground's height at (x, y) for planning: the
    // surface's octaves down to the finest the 2D draws (kHeightWavelength),
    // summed at the point (Cartographer::estimateSurface). Synchronous, not
    // memoized (owner, 2026-12-04: a placeholder; it runs inside the plan).
    double heightAt(double x, double y);
    static constexpr double kHeightWavelength = 16.0;  // 8-unit 2D blocks sample it twice
    // The Cartographer (the F1 terrain tab: its key cache).
    const cartographer::Cartographer& cartographer() const { return cart_; }

private:
    cartographer::Cartographer cart_;
    cartographer::KeyDeriver deriver_;
};
