#include "terrain_source.h"

#include "worker_marker.h"

#include <variant>

#include "fatal.h"

using namespace cartographer;

namespace {
WorldSeed seedOf(const std::string& seed) {
    const auto s = WorldSeed::fromString(seed);
    FATAL_UNLESS(s.has_value(), "a world seed that isn't ASCII (normalisation is undecided)");
    return *s;
}
}  // namespace

TerrainSource::TerrainSource(const std::string& seed) : deriver_(seedOf(seed), Dimension::Terra) {
    cart_.setRegenerationInterval(0);  // the tree's own checks are its tests; timings stay clean
}

Result TerrainSource::generate(const Request& q) {
    // In a goal actor's turn: the worker marker is set by whoever runs it
    // (the Dispenser's worker; the tests' inline executor).
    for (int attempt = 0; attempt < 2; ++attempt) {
        auto out = cart_.generate(q);
        if (auto* r = std::get_if<Result>(&out)) return std::move(*r);
        // A missing key is a fact, not a wait: derive it, as the server does,
        // and reissue the request unchanged.
        for (const KeyId& k : std::get<NeedsKeys>(out).keys) cart_.giveKey(k, deriver_.derive(k));
    }
    fatal("the Cartographer still needs keys after they were given");
}

double TerrainSource::heightAt(double x, double y) {
    // The one synchronous call the frame thread makes (v0.2.23 d: the plan's
    // height probes, the player's ground, the jump's aim, kept synchronous in
    // arc 3): admitted to estimateSurface, never to generate.
    const worker::HeightEstimate estimate;
    for (int attempt = 0; attempt < 2; ++attempt) {
        auto out = cart_.estimateSurface(x, y, kHeightWavelength);
        if (const double* h = std::get_if<double>(&out)) return *h;
        for (const KeyId& k : std::get<NeedsKeys>(out).keys) cart_.giveKey(k, deriver_.derive(k));
    }
    fatal("the Cartographer still needs keys after they were given");
}

