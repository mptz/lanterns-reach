#pragma once
// Terra's toy generator (versions.md v0.2.11 step c; Stand-ins in v0.2: the
// toy pyramid generator, until v0.3): the generator specification the
// Cartographer composes in steps d and e. It holds:
//   - the fields and their octaves (wavelength, amplitude, tier), binned to
//     tree levels (world/octave-pyramid);
//   - `surface` from the composed 2D fields (worldgen/noise-fields' shape:
//     a coast profile on `landmass`, ridged uplift damped by `erosion`, then
//     the detail octaves);
//   - the bias, a piecewise-linear profile in depth below `surface`
//     (worldgen/dimension-profiles: a cap with a ramp above, a crust just
//     below, falling towards a small floor deeper), its ramp wider and its
//     crust weaker where the 2D field `overhang` is high (owner, 2026-11-29:
//     surface shape, decoupled from the gameplay field `weirdness`);
//   - the materials, and Terra's worldgen palette.
// Every number is Terra's, hard-coded, and a placeholder unless it says
// otherwise (world/surveyor: constants for now, not per dimension).

#include <cstdint>
#include <span>
#include <string_view>

#include "cartographer/noise.h"
#include "cartographer/seed_keys.h"
#include "cartographer/worldgen_material.h"

namespace cartographer::terra {

// (Appended in order of addition: a field's id seeds its noise.)
enum class Field : std::uint8_t { Landmass, Uplift, Erosion, Detail, Weirdness, Caves, Overhang };
inline constexpr int kFieldCount = 7;
const char* fieldName(Field f);
constexpr std::uint32_t fieldId(Field f) { return static_cast<std::uint32_t>(f); }
constexpr bool is3D(Field f) { return f == Field::Weirdness || f == Field::Caves; }
constexpr KeyGrid grid(Field f) { return is3D(f) ? KeyGrid::Cell : KeyGrid::Column; }
// SuperSimplex for the coarse, large-scale fields, Simplex for the finer
// ones, `detail` and `caves` (owner, 2026-12-05; v0.2.15 step e2).
constexpr NoiseKind noiseKind(Field f) { return f == Field::Detail || f == Field::Caves ? NoiseKind::Simplex : NoiseKind::SuperSimplex; }

// The roots fold every octave whose bin would be 2¹⁶ or coarser (wavelengths
// of about 2,048 units and up, drawn across the whole view): with two samples
// per wavelength their finest needs a 128² grid over a root for 2D fields
// (world/octave-pyramid, "the ends of the tree").
inline constexpr int kRootFoldLog2 = 16;

struct Octave {
    std::uint32_t index;  // within its field (its seed offset)
    double wavelength;    // units
    double amplitude;     // the octave's contribution is amplitude × noise (|noise| ≤ 1)
    int binLog2;          // the node size whose level adds it (kRootLog2 for the roots)
    Tier tier;            // whose keys it uses
};

// The bin of an octave of wavelength λ: the coarsest node whose grid (N = 64
// per axis) samples it at least twice per wavelength, so its spacing is at
// most λ/2: the largest power of two at most 32λ, or the roots for
// 2¹⁶ and up. The design's other condition (the level is refined by the time
// the octave is drawn, about 125 λ) is approximated: a level at 32λ is
// refined within about 4 × 32λ = 128λ of the viewer by the level rule.
int binLog2For(double wavelength);
// The tier of a bin: near up to 2¹⁰, mid up to 2¹³, far above (matching
// seed_keys.h's tops, so requiredKeys covers every octave's keys).
Tier tierFor(int binLog2);

// A field's octaves, coarsest first.
std::span<const Octave> octaves(Field f);
// The amplitude still to come below a node of size 2^log2: the sum of the
// field's octaves binned finer (bounds, world/octave-pyramid).
double remainingAmplitude(Field f, int log2Size);
// The sum of all the field's amplitudes (the composed field's bound).
double totalAmplitude(Field f);

// --- surface ---------------------------------------------------------------
inline constexpr double kSeaLevel = 0.0;  // z of the sea's surface (units)
// The shaped base from the composed coarse fields (each within about ±1):
// the coast profile of `landmass` plus ridged mountains where `uplift` is
// near zero, damped where `erosion` is high and absent at sea.
double surfaceBase(double landmass, double uplift, double erosion);
// `surface` = the base + the composed detail field (in units).
inline double surface(double landmass, double uplift, double erosion, double detail) {
    return surfaceBase(landmass, uplift, erosion) + detail;
}
// The lowest `surface` can be anywhere (units): the coast profile's floor
// (flat beyond its ends; mountains only add) less the detail field's whole
// amplitude.
double lowestSurface();
// At most how far the base moves per unit change of each input, for bounds
// (terra_toy.cpp: the coast's steepest segment, about 693, plus 1,600 over
// the 0.3 of landmass where mountains fade in; 1,600 over the 0.45 of the
// ridge; 1,600 × 0.7 over erosion's span of 2), rounded up.
inline constexpr double kBaseSlopeLandmass = 6100.0, kBaseSlopeUplift = 3600.0, kBaseSlopeErosion = 600.0;

// --- the bias --------------------------------------------------------------
// How strongly the surface overhangs at a point, 0 to 1, from the composed
// 2D field `overhang` (its octaves fold into the roots, so below them it is
// exact by interpolation): the ramp's width and the crust's weakness.
double overhangShare(double overhang);

struct BiasProfile {
    double ramp;         // the width above `surface` over which the cap is reached (units)
    double cap;          // the bias above the ramp (negative: air)
    double crust;        // the bias in the crust (positive: solid)
    double crustDepth;   // where the crust starts to weaken, below `surface` (units)
    double fallDepth;    // where it reaches the deep floor (units)
    double deepFloor;    // the bias below that (caves decide)
};
BiasProfile biasProfile(double overhangShare);
// The bias at depth d below `surface` (d = surface − z; negative above).
// Zero at the surface, a kink there: a ramp down to the cap above it, a
// rise to the crust within one unit below it.
double bias(double d, const BiasProfile& p);

// Solid where bias + caves > 0 (world: the density threshold).
inline constexpr double kDensityThreshold = 0.0;

// --- materials -------------------------------------------------------------
inline constexpr WorldgenMaterial kGrass{1}, kDirt{2}, kStone{3}, kGravel{4}, kWater{5};
// Coarse water by its depth straight down (v0.2.14 step f; owner, 2026-12-05):
// coarse Bricks and the 2D draw water opaque, so it shows its depth by
// band, shallowest first (water under 2 units deep, under 6, 14, 30, then
// deeper). Full-detail chunks hold kWater (static water). A band is local:
// sea level less the column's own surface.
inline constexpr WorldgenMaterial kWaterBands[] = {{6}, {7}, {8}, {9}, {10}};
inline constexpr double kWaterBandDepths[] = {2.0, 6.0, 14.0, 30.0};  // each band's lower limit, the last open
constexpr bool isWater(WorldgenMaterial m) { return m == kWater || (m.value >= kWaterBands[0].value && m.value <= kWaterBands[4].value); }
// The band for water `depth` units deep (sea level less the floor).
WorldgenMaterial waterBand(double depth);
inline constexpr double kSoilDepth = 4.0;  // dirt (or gravel under water) this deep below the top

// A cell's material at height z (its topmost point), from what is known at
// the cell (owner, 2026-12-04: generation stays local, no probing of the
// column): `solid` from the density, `top` the column's `surface` there
// (the 2D's top: a node's own surface). Grass within a unit of `top` (or
// above it, on a shelf) above sea level, dirt to kSoilDepth, stone below;
// gravel instead of grass and dirt under the sea. Open air below sea level
// is water down to `crustDepth` below `top` (the column's bias profile's
// crust depth; owner, 2026-12-05: caves deeper stay dry, one reaching
// within the crust takes water at its top); air elsewhere.
WorldgenMaterial material(double z, bool solid, double top, double crustDepth);
// Terra's worldgen palette (water is static water until fluids; coarse
// water, by band, is opaque water).
const WorldgenPalette& palette();

}  // namespace cartographer::terra
