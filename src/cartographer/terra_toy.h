#pragma once
// Terra's toy generator (versions.md v0.2.11 step c; Stand-ins in v0.2: the
// toy pyramid generator, until v0.3; v0.2.15 step f: noise sampled at the
// tree's grid points): the generator specification the Cartographer samples.
// It holds:
//   - the fields and their octaves (wavelength, amplitude, tier), each tier's
//     octaves one fractal (FBm) field per key region (worldgen/seed-keys);
//   - which octaves a grid samples: those at least 4 samples a wavelength
//     (owner, 2026-12-05);
//   - `surface`, the height: `landmass` itself, in units, symmetric about
//     sea level (owner, 2026-12-05: `uplift`, `erosion`, `detail`,
//     `weirdness` and `overhang` off for now, back as needed);
//   - the caves' rule (v0.2.15 step g): they only carve, so nothing is
//     solid above `surface`; below it a piecewise-linear bias in depth
//     (worldgen/dimension-profiles: a crust just below, falling towards a
//     small floor deeper) plus the caves field decides;
//   - the materials, and Terra's worldgen palette.
// Every number is Terra's, hard-coded, and a placeholder unless it says
// otherwise (world/surveyor: constants for now, not per dimension).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <string_view>

#include "cartographer/noise.h"
#include "cartographer/seed_keys.h"
#include "cartographer/worldgen_material.h"

namespace cartographer::terra {

// A field's id seeds its noise: ids are fixed (those of fields set aside
// since stay unused).
enum class Field : std::uint8_t {
    Landmass = 0, Massifs = 1, Erosion = 2, ErosionDetail = 3, Terraces = 4, Caves = 5, Ranges = 6, Mountains = 7, Strata = 8
};
inline constexpr Field kFields[] = {Field::Landmass, Field::Massifs, Field::Erosion, Field::ErosionDetail, Field::Terraces,
                                    Field::Caves,    Field::Ranges,  Field::Mountains, Field::Strata};
inline constexpr int kFieldIdCount = 9;  // ids are below this
const char* fieldName(Field f);
constexpr std::uint32_t fieldId(Field f) { return static_cast<std::uint32_t>(f); }
constexpr bool is3D(Field f) { return f == Field::Caves; }
constexpr KeyGrid grid(Field f) { return is3D(f) ? KeyGrid::Cell : KeyGrid::Column; }
// SuperSimplex for the coarse, large-scale fields, Simplex for the finer
// ones (owner, 2026-12-05; v0.2.15 step e2).
constexpr NoiseKind noiseKind(Field f) { return f == Field::Caves ? NoiseKind::Simplex : NoiseKind::SuperSimplex; }

// A grid samples the octaves of wavelength at least this many times its
// spacing (owner, 2026-12-05: 2, at the Nyquist limit, aliases Simplex,
// which isn't band-limited).
inline constexpr double kSamplesPerWavelength = 4.0;
constexpr double finestSampled(std::int64_t spacing) { return kSamplesPerWavelength * static_cast<double>(spacing); }

// A field's octaves in one tier: one FBm field per key region, lacunarity 2,
// from `top` down; octave i (from 0) has wavelength top / 2^i and amplitude
// amplitude × gain^i.
struct Band {
    Tier tier;
    std::uint32_t first;  // the band's first octave's index in its field
    int count;
    double top;           // its coarsest octave's wavelength (units)
    double amplitude;     // its coarsest octave's (units, or of the density)
    float gain;
};
std::span<const Band> bands(Field f);
// The band's octaves a grid that samples down to `finest` takes, from its top.
int octavesSampled(const Band& b, double finest);
// The sum of the amplitudes of the band's first n octaves.
double bandAmplitude(const Band& b, int n);

struct Octave {
    std::uint32_t index;  // within its field
    double wavelength;    // units
    double amplitude;     // the octave's contribution is amplitude × noise (|noise| ≤ 1)
    Tier tier;            // whose keys it uses
};
// A field's octaves, coarsest first (its bands' in turn).
std::span<const Octave> octaves(Field f);
// The amplitude of the field's octaves a grid at `spacing` doesn't sample
// (bounds: how far full detail may still move).
double omittedAmplitude(Field f, std::int64_t spacing);
// How far the sampled octaves may move from a sample to any point within
// `reach` of it: each at most kNoiseSlope × its amplitude per wavelength,
// and never more than its range (twice its amplitude).
double betweenSamples(Field f, std::int64_t spacing, double reach);
// The sum of all the field's amplitudes (the field's bound).
double totalAmplitude(Field f);

// --- erosion (v0.2.15 step h; being tuned, untested) ---------------------------
// Two one-octave 2D fields weather `landmass` nonlinearly, scaling its far,
// mid and near bands per column (owner, 2026-12-05): `erosion` (n₀, at
// 16,384) and `erosionDetail` (n₁, at 8,192), independent noises, so two
// values for the noise of one two-octave field. They mix orthogonally into
// two uncorrelated values, s = n₀ + n₁ / 2 (the two-octave sum, as before)
// for the far band and r = n₁ − n₀ / 2 for the mid and near bands, so
// their patterns don't follow the far band's contours. Each value's
// percentile of its magnitude, u = 2Φ(|v| / σ) − 1 in [0, 1) (σ =
// kErosionSigma, the same for both: the octaves alike, the mixes the same
// variance), so u ≤ knee covers `knee` of the area. Each band's curve: its
// `max` up to the knee (shared), then down by a smoothstep to its `floor`
// at 1. The far band's input is u_s; the mid and near bands' are
// tri(rounds · u_r), tri(t) = 1 − |2 frac(t) − 1| (owner: no harmonic
// functions), each its own rounds, so they cycle as u_r rises (tri's
// corners fall below the knee, where the curve is flat, and at 1, where
// the smoothstep is). Both fields are sampled in full at every spacing, so
// the factors are the same at every level of detail. Bounds: a band's
// octaves count `max` times their amplitude; betweenSamples adds each
// factor's change times its band's unscaled amplitude. (The far band's
// max stays 1: far tiles' 16-bit span.)
inline constexpr double kErosionSigma = 0.44;  // the mixes' sd (the two-octave sum measured over 64 km square)
struct ErosionBand {
    double floor, max;  // 0 < floor ≤ max
    double rounds;      // the triangle wave's cycles over u (far: unused)
};
struct ErosionTuning {
    double knee;  // [0, 1)
    ErosionBand far, mid, near;
};
inline constexpr ErosionTuning kDefaultErosion{0.1, {0.1, 1.0, 0.0}, {0.2, 2.0, 3.0}, {0.3, 3.0, 5.0}};
// A column's erosion from the two fields' values n₀ and n₁: the two
// mixes' percentiles, u_s (the far band's) and u_r (the mid and near
// bands'), computed once a sample. erf by Abramowitz and Stegun 7.1.27,
// 1 − 1 / (1 + a₁x + a₂x² + a₃x³ + a₄x⁴)⁴ for x ≥ 0: within 4.7 × 10⁻⁴ of
// erf, its steepest 1.1226 (at x = 0.064), under erf's 1.1284, so the
// bound's 2φ(0) / σ still holds (owner, 2026-12-05: profiled, erf was 19%
// of a column request).
struct ErosionAt {
    double s = 0.0, r = 0.0;
};
ErosionAt erosionAt(double n0, double n1);
// A band's curve, read once a band (its tuning and the knee), and its
// factor at a column's percentiles: its max up to the knee, then down by a
// smoothstep to its floor; the far band's input u_s, the others' the
// triangle wave of rounds · u_r.
struct ErosionCurve {
    double floor = 1.0, max = 1.0, rounds = 0.0, knee = 0.0;
    bool far = false;
};
ErosionCurve erosionCurve(Tier tier);
inline double erosionGain(const ErosionCurve& c, const ErosionAt& at) {
    if (c.floor == c.max) return c.max;
    double in = at.s;
    if (!c.far) {
        const double t = c.rounds * at.r;  // ≥ 0: truncation is floor
        in = 1.0 - std::abs(2.0 * (t - static_cast<double>(static_cast<std::int64_t>(t))) - 1.0);
    }
    if (in <= c.knee) return c.max;
    const double s = std::min((in - c.knee) / (1.0 - c.knee), 1.0);
    return c.max - (c.max - c.floor) * s * s * (3.0 - 2.0 * s);
}
// The same for one column (its max for continental, which is 1), and the
// band's largest (the factor its octaves' amplitudes count at).
inline double erosionGain(Tier tier, const ErosionAt& at) { return erosionGain(erosionCurve(tier), at); }
double erosionMax(Tier tier);
// The erosion fields are sampled in full at every spacing.
constexpr bool sampledInFull(Field f) { return f == Field::Erosion || f == Field::ErosionDetail || f == Field::Ranges || f == Field::Massifs ||
                                          f == Field::Strata; }
// `mountains` is ridged (cartographer::NoiseField::ridged): each octave's
// value 1 − 2|noise|, twice the noise's slope.
constexpr bool ridgedField(Field f) { return f == Field::Mountains; }

// --- mountain ranges (v0.2.15 step h; being tuned, untested) ------------------
// Ranges stand in belts along the zero lines of `ranges` (one octave at
// 65,536, sampled in full: belts about 6 miles apart), and rise as their
// own ridged surface, `mountains` (32,768 down to 64), so their crests are
// sharp and uneroded (owner, 2026-12-05: sharp, cresty terrain first; a
// max of the terrain and the mountains, not an uplift; adventurous).
//   - The belt b(q): 1 within `width` of the zero line (|q| ≤ width), 0
//     past width + edge, a smoothstep between: a narrow edge makes an
//     escarpment, the range's whole height over the edge's width.
//   - The mountain surface M: the ridged sum r over its total amplitude A,
//     R = height × ((r / A + 1) / 2)², crests sharp and flanks concave;
//     then terraced, stepped every `step` with risers `riser` of a step
//     and treads flat, mixed into R by `terrace`: cliff bands on its faces.
//   - The height: h = base + b × min(f(M − base), cliffCap), f the smooth
//     ramp (0 below −talus, (x + talus)² / (4 talus) within, x above): the
//     max of base and M where b is 1, a concave apron `talus` wide at the
//     foot (talus or scree), the escarpment no higher than cliffCap.
//   - Bounds: h's sensitivities to base and M are each in [0, 1] and sum to
//     at most 1, so h moves at most max(base's, M's) plus cliffCap times
//     b's change; base's omitted and between-sample bounds stand away from
//     the edges. M's: height / A × the terrace's steepest, (1 − terrace) +
//     1.5 terrace / riser, times the ridged sum's. Peaks: max(base's, height
//     + terrace × step).
// Without belts (owner, 2026-12-05: for now the ridged surface everywhere;
// belts and cliffCap kept for later, unused), two coasts mixed by w, a
// smoothstep of the `ranges` value q over [−coast, coast]:
//   - [a] The base makes the coast (shelves and coastal plains): on land h
//     = base + g(base) × f(M − base), the max of base and M; under the sea
//     h = base − g(−base) × f(base + trench × M), the min of base and M's
//     mirror (its crests trench lines). g = smoothstep(x / shelf): nothing
//     at the shore, full `shelf` above or below it.
//   - [b] M makes the coast (fjords, cliffs into the water): M' = M − w ×
//     depth, the valleys' floors below the waterline; h = base + s(M' /
//     fade) × f(M' − base) where M' ≥ 0, else base − s(−M' / fade) ×
//     f(base − M'), s the smoothstep on [0, 1]: the max above sea level,
//     the min below, each faded in from M' = 0 over `fade`.
//   - h = [a] + w × ([b] − [a]); depth moving with w tilts [b]'s waterline
//     across the mix (owner, 2026-12-05).
//   - R = height × u^exponent (u = (r / A + 1) / 2); 2 keeps the slopes
//     (owner, 2026-12-05: a higher exponent made spires).
//   - Massifs (where they stand): the offset P = drop × smoothstep((at −
//     n) / spread + 1/2), n the `massifs` field (one octave at 65,536, in
//     full; high where the mountains stand), takes P off M: less of the world is
//     mountains, and those left keep their slopes (an offset changes none;
//     P's own tilt is gentle) and, where P is 0, their height (owner,
//     2026-12-05). [a] raises by (M − P)⁺; [b] raises by M' − P and still
//     cuts by M', so P never makes trenches (between the two, the base).
//   - Bounds: [a] moves at most (1 + 1.5 (max(1, trench) × top + talus /
//     4) / shelf) × base's + max(1, trench) × M's; [b] base's + L × M's +
//     L × depth × w's (L = 1 + 1.5 (fade + the base's amplitude + talus /
//     4) / fade); the mix the larger plus h's range × w's, never past
//     h's range. Highest: max(base's, height + terrace × step) + talus /
//     4; lowest: −max(base's, trench × that, depth + terrace × step) −
//     talus / 4.
//   - The ridged octaves are weighted (`strength`, FastNoise2's weighted
//     strength, NoiseField::weighted): each octave's change adds strength
//     × its amplitude × the change of every octave above it in its band.
struct MountainTuning {
    double height;    // the mountains' highest (units; 0: none)
    double width;     // the belt's half-width in the ranges field's value
    double edge;      // the belt's edge in that value (escarpments)
    double talus;     // the apron's width at the foot (units)
    double cliffCap;  // the most a range stands above the base (units)
    double step;      // the cliff bands' height (units)
    double riser;     // a riser's share of a step (0, 1]
    double terrace;   // the bands' mix into the surface [0, 1]
    double strength;  // the ridged octaves' weighting [0, 1]
    double depth;     // M's zero level: M less this is above or below sea level (units)
    double fade;      // the max's and the min's fade from M' = 0 (units)
    double coast;     // q's half-width for w: [a] below −coast, [b] above (0, 1]
    double exponent;  // R's power of u [1, 16]
    double shelf;     // [a]'s damping to the shore, in the base's height or depth (units)
    double trench;    // [a]'s mirror of M under the sea, its scale [0, 2]
    double drop;      // the offset off the mountains where `massifs` is low, at most (units)
    double at;        // the `massifs` value at half the drop
    double spread;    // the values the drop rises over (0, 4]
    bool belts;       // the belts (and cliffCap) instead of everywhere
};
inline constexpr MountainTuning kDefaultMountains{8000.0, 0.12, 0.01, 300.0, 6000.0, 250.0, 0.1, 0.0, 0.5, 2000.0, 2000.0, 0.3, 2.0, 1000.0, 0.5, 6000.0, 0.0, 0.4, false};
// (terrace 0: M purely ridged, the terraces their own field; owner, 2026-12-05.)
// The weighted strength of a ridged field's octaves (0 for others).
float ridgedWeighting(Field f);
// A column's height with the mountains: from its base (landmass with
// erosion), its `ranges` value, its `mountains` ridged sum and its
// `massifs` value.
double withMountains(double base, double ranges, double ridged, double massifs);
bool mountainsOn();
// --- terraces (v0.2.15 step h; being tuned, untested) ------------------------
// The third kind of terrain (owner, 2026-12-05: fBm, ridged and terraces,
// each full scale, cross-faded by narrow-band fields): their own fBm field
// `terraces` (far 65,536 down to 512, mid 256 down to 64, near 32 down to 4,
// amplitudes λ/32 as landmass's), each band quantised on its own:
//   - A band's sum x to steps of its `step` (far, mid; the near band left
//     as it is): flat for 1 − riser of a step, up by a smoothstep over the
//     rest; mixed into x by m, Q = x + m (stair(x) − x), so a riser is m ×
//     step tall and a tread keeps 1 − m of the slope. m runs from mixLo to
//     mixHi with an erosion percentile (the far band's u_r, the mid's u_s):
//     from gentle benches to flat mesas with cliffs a step tall, a
//     hodgepodge over the world.
//   - T = the bands' sum, less P_T = drop × smoothstep((at − n) / spread +
//     1/2) (n the `strata` field: one octave at 32,768, in full; high where
//     terraces stand), enters by the smooth max (the talus), over land and
//     sea alike (rocks out of the water), after the mountains.
//   - Bounds: a band moves at most min(((1 − m) + 1.5 m / riser) dx, dx + m
//     step) (m at mixHi), plus step × m's change; T's plus P_T's (1.5 drop
//     / spread × n's); the max at most the larger of it and the rest's.
//     Highest: T's amplitude + the steps + talus / 4.
struct TerraceTuning {
    double farStep;  // the far band's step (units; 0: no terraces)
    double midStep;  // the mid band's step (units)
    double riser;    // a riser's share of a step (0, 1]
    double mixLo;    // m at the erosion percentile 0 [0, 1]
    double mixHi;    // m at 1 [0, 1]
    double drop;     // P_T where `strata` is low, at most (units)
    double at;       // `strata` at half the drop
    double spread;   // the values the drop falls over (0, 4]
};
inline constexpr TerraceTuning kDefaultTerraces{1000.0, 8.0, 0.05, 0.05, 1.0, 4000.0, 0.0, 0.4};
bool terracesOn();
// A band's sum, quantised (the near band and the continental unchanged).
double terraceBand(Tier tier, double x, const ErosionAt& e);
// The height with the terraces: h (base and mountains), T (the quantised
// bands' sum) and `strata`.
double withTerraces(double h, double t, double strata);

// How far the height at full detail may be from a node's samples anywhere
// within `reach` of one (omitted and between, as omittedAmplitude +
// betweenSamples for `landmass`), given the node's `ranges` values lie in
// [qLo, qHi]: away from belt edges no escarpment term, and outside belts
// the base's alone (the global bounds assume a belt edge anywhere).
double localSurfaceMargin(std::int64_t spacing, double reach, double qLo, double qHi);

// --- surface ---------------------------------------------------------------
inline constexpr double kSeaLevel = 0.0;  // z of the sea's surface (units)
// `surface` from the sampled `landmass` (units).
inline double surface(double landmass) { return landmass; }
// The lowest `surface` can be anywhere (units).
double lowestSurface();
// The highest it can be anywhere (units): classify and surfaceBounds clamp
// to it.
double highestSurface();

// --- the bias and the caves' rule -------------------------------------------
struct BiasProfile {
    double crust;        // the bias in the crust, from `surface` down (positive: solid)
    double crustDepth;   // where the crust starts to weaken, below `surface` (units)
    double fallDepth;    // where it reaches the deep floor (units)
    double deepFloor;    // the bias below that: caves cut where the field is under −deepFloor
};
// Terra's one profile by default. The crust (1.5, above the caves' bound of
// 1) keeps caves buried for now, briefly (owner, 2026-12-05: nothing is
// built on that); the floor 0.15 (owner, 2026-12-05: bigger, more common
// caves than 0.25's; about 21% of the deep volume carved).
inline constexpr BiasProfile kDefaultBias{1.5, 8.0, 40.0, 0.15};

// --- tuning ------------------------------------------------------------------
// Values to judge by eye, set from a scenario (owner, 2026-12-05: many
// combinations to try): once, before anything is generated, and read only
// after (the tables are built from them once, so no cost per sample).
struct Tuning {
    std::array<float, kTierCount> landmassGain;  // each tier's band's gain, in Tier's order
    double caveFloor;                            // the bias's deep floor (caves cut under −floor)
    ErosionTuning erosion;                       // `landmass`'s weathering by `erosion`
    MountainTuning mountains;                    // the ranges
    TerraceTuning terraces;                      // the terraces
};
Tuning defaultTuning();
// Fatal once the tables are in use (anything generated or bounded).
void tune(const Tuning& t);
// The bias profile in use (kDefaultBias, or tuned).
const BiasProfile& biasProfile();
// The bias at depth d > 0 below `surface` (d = surface − z).
double bias(double d, const BiasProfile& p = biasProfile());

// Solid where bias + caves > 0 (world: the density threshold), below
// `surface` only: caves only carve (owner, 2026-12-05).
inline constexpr double kDensityThreshold = 0.0;
// At depth d below `surface` (negative above), with the caves field's value
// n there (not read above `surface`, where it isn't sampled).
inline bool solidAt(double d, double n, const BiasProfile& p = biasProfile()) { return d > 0.0 && bias(d, p) + n > kDensityThreshold; }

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
