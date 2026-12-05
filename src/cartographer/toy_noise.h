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

}  // namespace cartographer
