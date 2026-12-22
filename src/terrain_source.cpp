#include "terrain_source.h"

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
    // The tree's inline executor stands in for a goal actor's turn until
    // the Dispenser (versions.md, Stand-ins in v0.2).
    const EntryScope turn;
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
    const EntryScope turn;
    for (int attempt = 0; attempt < 2; ++attempt) {
        auto out = cart_.estimateSurface(x, y, kHeightWavelength);
        if (const double* h = std::get_if<double>(&out)) return *h;
        for (const KeyId& k : std::get<NeedsKeys>(out).keys) cart_.giveKey(k, deriver_.derive(k));
    }
    fatal("the Cartographer still needs keys after they were given");
}

