#pragma once
// The toy noise (versions.md v0.2.11 step c; Stand-ins in v0.2: the toy
// pyramid generator, until v0.3's FastNoise2): an octave of wavelength λ is
// the mean of three sinusoids of that wavelength along three directions
// (120° apart about z for 2D fields; three orthogonal axes for 3D fields),
// turned by the key region's rotation and a per-octave rotation, with phases
// from the region's field seed and the octave's index. So |value| ≤ 1 and it
// changes by at most 2π·δ/λ over a distance δ. Evaluated directly at the
// points asked for, never cached.
//
// Across key regions the value is the blend of each region's octave
// (seed_keys.h: blendAt), which keeps both bounds.

#include <cstdint>
#include <vector>

#include <glm/vec3.hpp>

#include "cartographer/seed_keys.h"

namespace cartographer {

// One octave in one key region, prepared once: its three directions (as wave
// vectors), phases, and whether it ignores height.
struct ToyOctave {
    glm::dvec3 wave[3];
    double phase[3];
    bool twoD;
};
// From the region's field parameters, the octave's index (its seed offset, as
// FastNoise2's fractal node would seed it) and wavelength.
ToyOctave prepareToyOctave(const FieldParams& region, std::uint32_t octave, double wavelength, KeyGrid grid);
double evaluate(const ToyOctave& o, const glm::dvec3& p);
inline double toyOctave(const FieldParams& region, std::uint32_t octave, double wavelength, KeyGrid grid,
                        const glm::dvec3& p) {
    return evaluate(prepareToyOctave(region, octave, wavelength, grid), p);
}

// Evaluates one field's octaves for one request: blends over key regions,
// looking keys up through the request's KeyView (so generation is held to
// its declared keys) and caching each region's field parameters.
class FieldSampler {
public:
    FieldSampler(const KeyView& keys, std::uint32_t field, KeyGrid grid) : keys_(keys), field_(field), grid_(grid) {}

    // Octave `octave` of the field, of wavelength λ and in tier `tier`, at p
    // (z ignored for 2D fields).
    double octave(Tier tier, std::uint32_t octave, double wavelength, const glm::dvec3& p);

private:
    const ToyOctave& prepared(const KeyId& region, std::uint32_t octave, double wavelength);

    const KeyView& keys_;
    std::uint32_t field_;
    KeyGrid grid_;
    struct Cached {
        KeyId region;
        std::uint32_t octave;
        ToyOctave prepared;
    };
    std::vector<Cached> cache_;  // a request touches a few dozen regions at most
    std::size_t last_ = 0;       // the entry the previous lookup found (most samples repeat it)
};

}  // namespace cartographer
