#pragma once
// Terra's generator (versions.md v0.2.11 step c, as the toy generator;
// v0.2.15 step f: noise sampled at the tree's grid points; the real one,
// evolving, since the owner's call on 2026-12-31, terra_toy before): the
// generator specification the Cartographer samples.
// It holds:
//   - the fields and their octaves (wavelength, amplitude, tier), each tier's
//     octaves one fractal (FBm) field per key region (worldgen/seed-keys);
//   - which octaves a grid samples: those at least 4 samples a wavelength;
//   - `surface`, the height: `landmass` itself, in units, symmetric about
//     sea level (`uplift`, `erosion`, `detail`,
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

#include "noise/lattice.h"
#include "cartographer/seed_keys.h"
#include "cartographer/worldgen_material.h"

namespace cartographer::terra {

// A field's id seeds its noise: ids are fixed (those of fields set aside
// since stay unused).
enum class Field : std::uint8_t {
    Landmass = 0,
    Trigger = 1,
    Erosion = 2,
    LandStyle = 3,
    Terraces = 4,
    Caves = 5,
    // 6: `ranges`, the belts' and coasts' (gone, step j)
    Mountains = 7,
    RidgeStyle = 8,
    StoneLine = 9,  // the stone line's noise (v0.2.42 c), 2D, low frequency
    // Geology (v0.2.43; design/geology.md, geology/rock-selection): slow
    // fields, the 3D ones sampled on a coarse lattice of their own.
    GeoSetting = 10,      // 3D: the setting's own part (with the mountain belts)
    GeoComposition = 11,  // 3D: carbonate against clastic in the cover, felsic against mafic below
    CoverBase = 12,       // 2D: the cover's base, an elevation of its own
    Volcanic = 13,        // 2D (v0.2.44 a): the volcanic provinces (arcs where low, rifts and hotspots where high)
    Variety = 14          // 3D (v0.2.44 c): the specific rocks' choices geology doesn't make, 1,024 and 512
};
inline constexpr Field kFields[] = {Field::Landmass,  Field::Trigger,    Field::Erosion,        Field::LandStyle, Field::Terraces,
                                    Field::Caves,     Field::Mountains,  Field::RidgeStyle,     Field::StoneLine, Field::GeoSetting,
                                    Field::GeoComposition, Field::CoverBase, Field::Volcanic, Field::Variety};
inline constexpr int kFieldIdCount = 15;  // ids are below this
const char* fieldName(Field f);
constexpr std::uint32_t fieldId(Field f) { return static_cast<std::uint32_t>(f); }
constexpr bool is3D(Field f) { return f == Field::Caves || f == Field::GeoSetting || f == Field::GeoComposition || f == Field::Variety; }
// Fields sampled on a world-aligned lattice of their own spacing
// (latticeSpacing) and interpolated per cell, not on a node's grid
// (v0.2.43: the slow 3D geology fields). Column nodes need them too (the
// rock at their surface points).
constexpr bool onLattice(Field f) { return f == Field::GeoSetting || f == Field::GeoComposition || f == Field::Variety; }
// The lattice fields only the specific rocks read (v0.2.44 c): sampled for
// cube nodes of 1- and 2-unit cells alone.
inline constexpr std::int64_t kMemberSpacing = 2;
constexpr bool forMembersOnly(Field f) { return f == Field::Variety; }
// 2D fields the geology also reads at the lattice's columns (the mountain
// belts' trigger, the cover's base, the volcanic provinces), so their keys
// reach as far.
constexpr bool readOnLattice2D(Field f) { return f == Field::Trigger || f == Field::CoverBase || f == Field::Volcanic; }
// The lattice's spacing for a node of grid spacing s: four times it, from 64
// units (a few samples a chunk; every drawn 3D rung, cells to 16 units, on
// the one lattice, so the 3D agrees exactly across its levels) to 2,048 (four
// samples a wavelength at the shortest, 8,192). Coarser levels interpolate
// coarser lattices whose points are the finer ones', so a contact may shift
// a little at a distance (visual continuity, design/crust.md,
// worldgen/crust-levels-of-detail).
inline constexpr std::int64_t kGeologyLattice = 64, kGeologyLatticeMax = 2048;
constexpr std::int64_t latticeSpacing(std::int64_t nodeSpacing) {
    const std::int64_t l = 4 * nodeSpacing;
    return l < kGeologyLattice ? kGeologyLattice : l > kGeologyLatticeMax ? kGeologyLatticeMax : l;
}
constexpr KeyGrid grid(Field f) { return is3D(f) ? KeyGrid::Cell : KeyGrid::Column; }
// Each field's kind of noise (v0.2.16 step d):
// SuperSimplex 2D where its look matters, `landmass` and the ridged
// `mountains`; Simplex 2D, faster, for the fields that only steer them
// (erosion, the terrace control, the trigger, the land and ridge styles);
// Simplex 3D for the caves.
constexpr noise::Kind noiseKind(Field f) {
    if (is3D(f)) return noise::Kind::Simplex3;
    return f == Field::Landmass || f == Field::Mountains ? noise::Kind::SuperSimplex2 : noise::Kind::Simplex2;
}

// A grid samples the octaves of wavelength at least this many times its
// spacing (2, at the Nyquist limit, aliases Simplex,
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
// The sum of all the field's amplitudes (|field| ≤ it; the ridged sum's
// normalisation).
double totalAmplitude(Field f);

// --- erosion (v0.2.15 step h; being tuned) ----------------------------------
// `erosion` (E) weathers `landmass` octave by octave (a
// full-scale field read per octave, like the terrace control, in place of
// two one-octave fields and their percentiles and triangle waves): its own
// octaves at landmass's wavelengths from 262,144 down to 1,024, read as a
// decaying sum Eᵢ = decay × Eᵢ₋₁ + nᵢ (so each of those octaves' factor
// varies mostly at its own scale, the current octave 1 − decay² of the
// spread), σᵢ its sd; the finer landmass octaves read E as it stands at
// 1,024.
// Each octave of landmass, after its terracing, is scaled by
// eᵢ = (1 − dᵢ) + 2dᵢ × smoothstep((Eᵢ/σᵢ − at) / spread + 1/2),
// so it varies cliff heights too. dᵢ, the octave's contrast, is a table by
// octave (in place of three curve points, far, mid and
// near, whose floor and max were interpolated): the factor runs from 1 − d
// to 1 + d, and with `at` 0 its mean is 1, so each octave keeps its listed
// relief on average and erosion only moves it around (flat where E is low,
// rough where high). The octave's mean height is untouched either way (its
// noise averages zero, E a separate field). The defaults: the continental
// octaves left alone, 65,536 ramping into the hills, which peak from 32,768
// to 4,096 (one octave below the ridged mountains' top), and the finer
// octaves rough in patches too (rougher in some places
// than others): 0.9 from 512 down, the near tier's gain 0.65 so the rough
// patches show, E stopping at 1,024 so the patches are regions.
inline constexpr int kLandmassOctaves = 17;  // 262,144 down to 4
struct ErosionTuning {
    double decay;   // E's decay [0, 1)
    double at;      // E/σ at the factor's middle
    double spread;  // the E/σ it rises over (0, 8]
    std::array<double, kLandmassOctaves> contrast;  // dᵢ [0, 1), coarsest first
};
inline constexpr ErosionTuning kDefaultErosion{
    0.6, 0.0, 2.5,
    //  262K 131K 64K  32K   16K   8K    4K    2K    1K   512  256  128  64   32   16   8    4
    {0.0, 0.0, 0.5, 0.86, 0.86, 0.86, 0.86, 0.75, 0.7, 0.9, 0.9, 0.9, 0.9, 0.9, 0.9, 0.9, 0.9}};
// The narrow-band fields sampled in full at every spacing.
constexpr bool sampledInFull(Field f) { return f == Field::Trigger; }
// `mountains` is ridged (cartographer::NoiseField::ridged): each octave's
// value 1 − 2|noise|, twice the noise's slope.
constexpr bool ridgedField(Field f) { return f == Field::Mountains; }

// --- mountains (v0.2.15 steps h and j) -----------------------------------------
// A ridged surface M, `mountains` (65,536 down to 4), sharp-crested and
// uneroded (sharp, cresty terrain first; a max of the
// terrain and the mountains, not an uplift), standing where the triggers
// let it rise above the base.
//   - The height, land and sea alike (the coasts from
//     the mountains themselves, no fade, no coast rule): h = base +
//     f(M − P − base), f the smooth ramp (0 below −talus, (x + talus)² /
//     (4 talus) within, x above): the max of base and M − P, a concave
//     apron `talus` wide at the foot. Where no trigger lets M rise, the
//     base makes the coast (plains, gentle shores); where a range meets the
//     sea its ridges stand out of the water as headlands and islands, and
//     its valleys below sea level stay under it (fjords, sounds); far out
//     at sea, L deep, only a range's strongest crests break the surface.
//     (In place of two coasts mixed by a `ranges` field, with a shelf's
//     smoothstep damping and cuts; belts, likewise, gone.)
//   - M = height × R / A + L, A the ridged octaves' summed amplitude, R
//     centred, L landmass's first `lift` octaves (2, so
//     inland ranges stand higher than coastal ones; they still shape the
//     base too). Linear (no exponent; u² concentrated the relief at
//     the peaks and flattened the ground below, and 4 made spires), so the
//     engine accumulates M itself, coarsest first: L once landmass's
//     `lift`th octave is in, plus each ridged octave at height / A of its
//     own (its terracing in those units).
//   - Where they stand (no filter that fades them in;
//     mountains where M, offset, stands above the base, so their edges are
//     a contour of a many-octave sum, ragged at every scale like a
//     coastline): P = −the larger of the triggers on.
//       - The ranges': βD + γ min(L, 0), D = (1 − 2|T|) − triggerLevel, T
//         the `trigger` field (262,144 and 131,072, in full), highest along
//         T's winding zero lines (β triggerHeight); buried where L is below
//         sea level at the continental rate (with the
//         sea floor taking the max too, unburied ranges stood over it as
//         often as over land: land 64.7% of the map, from 48.9%; γ 4 at
//         sea level, 54.0%, islands 22 per 1,000 square miles of sea, from
//         26).
//       - The continental: γ min(L − continentLevel, 0), so mountains
//         stand on the high ground, buried below it; never raised, as an
//         unbounded raise lifted the high ground's peaks to the ceiling (γ
//         2: 0.17% of the map clamped).
//     Each is off at 0 (triggerHeight, continentGain); none on, P is 0
//     (both together not too mountainous).
//   - The ridged octaves are weighted (`strength`, FastNoise2's weighted
//     strength, NoiseField::weighted): each octave's change adds strength
//     × its amplitude × the change of every octave above it in its band.
struct MountainTuning {
    double height;          // the ridged part's highest (units; 0: none: 5,500 with the lift; the rare peak past the ceiling clamped)
    double talus;           // the apron's width at the foot (units)
    double strength;        // the ridged octaves' weighting [0, 1] (0.25, less needle-like than 0.5)
    double triggerHeight;   // β: D's offset to M per unit (units; 0: off)
    double triggerLevel;    // D's level: D = (1 − 2|T|) − it, positive within (1 − it) / 2 of T's zero lines
    double continentGain;   // γ: the continental offset per unit of L below continentLevel (0: off)
    double continentLevel;  // L's level for the continental mountains (units: 2,000, from 1,025, once the shelf fade was gone)
    int lift;               // landmass's first octaves in M too [0, 9] (2, inland ranges standing higher)
};
inline constexpr MountainTuning kDefaultMountains{5500.0, 300.0, 0.25, 6000.0, 0.9, 4.0, 2000.0, 2};
// (M purely ridged: its terracing is the engine's, per octave; the cliff
// bands on M gone.)
// The weighted strength of a ridged field's octaves (0 for others).
float ridgedWeighting(Field f);
// A column's height with the mountains: from its base (landmass with
// erosion), M as the engine made it, its `trigger` value and L
// (ShapeGrid::l).
double withMountains(double base, double mountain, double trigger, double lifted);
bool mountainsOn();
// --- the per-octave engine (v0.2.15 step h; design/worldgen.md,
// worldgen/terrain-shaping; being tuned) ------------------------------------
// `landmass` (F), `mountains` (R), the terrace control `terraces` (C) and
// `erosion` (E) evaluated octave by octave, coarsest first (C, E, F, then R
// at a wavelength), each octave blended over key regions before it is
// shaped:
//   - F += eᵢ aᵢ nᵢ: eᵢ erosion's factor from E (see erosion above).
//   - R: rᵢ = 1 − 2|nᵢ|, wᵢ = wᵢ₋₁ lerp(1, 1 − |nᵢ₋₁|, strength), R += bᵢ wᵢ
//     rᵢ: FastNoise2's ridged weighting run across all the octaves.
//   - Cᵢ = decay × Cᵢ₋₁ + nᵢ (a decaying sum, as E's):
//     never in the height; σᵢ its sd (kNoiseSd × √(Σ decay²ʲ)). Each
//     octave's terracing mix from C/σ: for F mᶠ =
//     smoothstep((C/σ − atF) / spreadF + 1/2); for R, apart from F's,
//     from a triangle wave of C/σ (kTriangle cycles
//     a σ: up and down each two thirds of a σ), mᴿ = smoothstep((tri −
//     atR) / spreadR + 1/2).
//   - Each far, mid and near octave's own contribution quantised before
//     it is added (not the running sum, so no strata
//     and no octave re-quantising another's cliffs): F += eᵢ Q(aᵢ nᵢ; k aᵢ),
//     R += Q(bᵢ wᵢ rᵢ; k bᵢ), Q(x) = x + m (stair(x / step) step − x), the
//     stair flat for 1 − riser of a step and up by a smoothstep over the
//     rest, the tread at the step's foot so it only takes away (in place of
//     the centred overlay, whose lips stood as walls along the step
//     contours). A cliff is m × step tall along its octave's contour, so it
//     tapers where C's mix fades along it.
//   - Winding (the cliffs' size from their octave, their
//     line from finer ones, so they don't run long and straight): an
//     octave's stair is taken of its contribution plus the next `winding`
//     finer octaves' of its field (F: aⱼnⱼ, unweathered, F += eᵢ mᵢ
//     (stair(Σ) − Σ); R: bⱼwⱼrⱼ, R += mᵢ (stair(Σ) − Σ)), so the cliff
//     follows that sum's contour and the treads are flat in it; its step
//     still k aᵢ (or k bᵢ). In the one pass, each terraced octave
//     waits for those octaves (ShapeGrid's pending ring), and `finish`
//     settles what waits for octaves not sampled at the spacing. Winding 0
//     is the octave's own contour, as before. Terracing from `top` down
//     (65,536), so the lift (L, landmass's first two) takes no stair.
//   - Styles (cliffs and winding not everywhere, one
//     style mostly in view, varying at continental scale): two independent
//     fields, `landStyle` and `ridgeStyle`, 262,144 and 131,072 (gain ½),
//     read as S/σ. Landmass: winding windingF[0], [1], [2] by thirds (S/σ
//     below −0.484, between, above 0.484, measured). Ridged: untraced below
//     S's median, windingR[0] up to its 75th percentile (0.756), windingR[1]
//     above. At
//     each border, within ±blend of it, the two stairs are mixed linearly
//     (the cliffs of both, each the weaker toward the other side), so no
//     seam. Each point settles an octave's stair at its own windings; the
//     octave's slot frees once every point has (`longest`).
inline constexpr double kNoiseSd = 0.42;
inline constexpr double kTriangle = 0.75;  // one SuperSimplex octave's sd (measured, a million points)
struct TerraceTuning {
    double k;        // a step in its octave's amplitudes (0: no terraces)
    double riser;    // a riser's share of a step (0, 1]
    double atF;      // F's mix at half: C/σ there
    double spreadF;  // the C/σ it rises over (0, 8]
    double atR;      // R's: the triangle wave there
    double spreadR;  // (0, 2]
    double decay;    // C's decay [0, 1): Cᵢ = decay × Cᵢ₋₁ + nᵢ (decay, as E)
    double top;      // the coarsest wavelength terraced (65,536)
    // The windings by style (the finer octaves in a cliff line's contour,
    // [0, 3]; 0: its own octave's): landmass's by thirds of LandStyle; the
    // ridged octaves' in RidgeStyle's upper quarters (its lower half
    // untraced). blend: the borders' half-width in the style's σ.
    std::array<int, 3> windingF;
    std::array<int, 2> windingR;
    double blend;
};
// (the ridged octaves' stairs of their own octave left
// shark fins along the crests, a V's top in a riser's band; with winding,
// to be judged.)
inline constexpr TerraceTuning kDefaultTerraces{0.5, 0.1, 0.7, 0.5, 0.75, 0.2, 0.6, 65536.0, {0, 2, 3}, {0, 1}, 0.1};
bool terracesOn();
// One octave of the schedule.
struct Step {
    Field field;      // Landmass (F), Mountains (R), Terraces (C) or Erosion (E)
    Band band;        // its band (FieldSampler::addOctave)
    int octave;       // within the band
    double wavelength;
    double amplitude;  // the band's top × gain^octave (C's and E's: 1, their sums decay; R's in M's units)
    double floor = 1.0, max = 1.0;  // F: erosion's factor's range
    bool terraced = false;          // F and R: quantised
    bool firstR = false;            // R's first octave (no weight from above)
    bool lifts = false;             // F's `lift`th octave: F goes into M after it
    double sigma = 0.0;             // C's sd at this wavelength
    double sigmaE = 0.0;            // E's
};
// Every octave of the four, in order (C, E, F, R at a wavelength; the
// mountains' only with the mountains, C's only with the terraces).
std::span<const Step> schedule();
// Whether a grid down to `finest` samples it (octavesSampled's rule).
inline bool sampled(const Step& s, double finest) { return s.wavelength >= finest; }
// Points' states through the schedule, one array per quantity (so the
// loops vectorise): F, M (`r`, the mountains in height units), C, E, R's
// weight and its last octave's |n|.
struct ShapeGrid {
    explicit ShapeGrid(std::size_t n);
    std::size_t size;
    std::vector<double> f, r, c, e, w, prev;
    std::vector<double> l;  // L, landmass's first `lift` octaves (the continental trigger's)
    // The style fields' sums (LandStyle, RidgeStyle): each point's windings.
    std::vector<double> styleF, styleR;
    // The terraced octaves whose stairs wait for finer octaves of their
    // field, oldest first, in a ring: F's and R's apart. Each point settles
    // an octave's stair at its own windings, two blended (a style's border):
    // after `a` finer octaves by `ca`, after `b` by `cb` (kNever: none).
    static constexpr int kMaxWinding = 3, kSlots = kMaxWinding + 1;
    static constexpr std::uint8_t kNever = 0xff;
    struct Ring {
        struct Pending {
            double step, perStep;  // its stair's step
            int count;             // finer octaves added to its sum
        };
        std::array<Pending, kSlots> pending{};
        std::array<std::vector<double>, kSlots> sum, weight;  // a point's sum; its stair's weight (F: erosion's factor × C's mix; R: C's mix)
        int head = 0, count = 0;
        int slot(int i) const { return (head + i) % kSlots; }
        bool chosen = false;  // the windings below set (from the style, once it is in)
        int longest = 0;      // the most finer octaves any point waits for
        std::vector<std::uint8_t> a, b;
        std::vector<double> ca, cb;
    };
    Ring ringF, ringR;
    std::vector<double> v;  // scratch: an octave's contributions
};
// The step's octave (blended, unweighted, one value a point) into the
// states; a lone point as a grid of one, by the same arithmetic.
void shape(const Step& s, std::span<const double> noise, ShapeGrid& g);
// After the last octave sampled: the terraced octaves still pending (their
// finer octaves not sampled at this spacing) take their stairs from what
// is in. F is final only after it.
void finish(ShapeGrid& g);

// --- surface ---------------------------------------------------------------
inline constexpr double kSeaLevel = 0.0;  // z of the sea's surface (units)
// The generator's declared surface range (world/octave-pyramid's decision:
// no bounds derived from the formulas): `surface` is clamped to it, so
// whatever needs "below everything" or "above everything" reads these,
// whatever the tuning.
inline constexpr double kSurfaceFloor = -8192.0, kSurfaceCeiling = 8192.0;
// And its contract: nothing solid above the surface (a height field whose
// caves only carve), so a box above the surface over its footprint is air.
inline constexpr bool kNothingSolidAboveSurface = true;
// `surface` from the sampled `landmass` (units), within the declared range.
inline double surface(double landmass) { return std::clamp(landmass, kSurfaceFloor, kSurfaceCeiling); }

// --- the bias and the caves' rule -------------------------------------------
struct BiasProfile {
    double crust;        // the bias in the crust, from `surface` down (positive: solid)
    double crustDepth;   // where the crust starts to weaken, below `surface` (units)
    double fallDepth;    // where it reaches the deep floor (units)
    double deepFloor;    // the bias below that: caves cut where the field is under −deepFloor
};
// Terra's one profile by default. The crust (1.5, above the caves' bound of
// 1) keeps caves buried for now (v0.2.15 g: "briefly"; openings are a
// question for v0.2.42, design/crust.md), to about 20 units
// down (safeDepth), where the caves are not sampled; the floor 0.15
// (bigger, more common caves than 0.25's; about 21% of the deep volume
// carved).
inline constexpr BiasProfile kDefaultBias{1.5, 8.0, 40.0, 0.15};

// --- tuning ------------------------------------------------------------------
// Values to judge by eye, set from a scenario (many
// combinations to try): once, before anything is generated, and read only
// after (the tables are built from them once, so no cost per sample).
// --- soil (v0.2.42 c, g1; design/crust.md, worldgen/soil-layers) ---------------
// A column's layers, top down: soil, subsoil, gravel (regolith), each
// perpendicular to the surface, `thickness` on flat ground, thinning to
// nothing as the slope goes from its slopeStart to its slopeEnd degrees
// (each layer its own band, top down: the soil strips first, gravel lasts
// to about the angle of repose), and all as the surface rises through the
// stone line (stoneLine ± stoneLineNoise by the `stoneLine` field,
// blended over stoneLineBlend units): bare stone above. Placeholders,
// until the layers' noise (g4) and climate.
inline constexpr int kSoilLayers = 3;  // soil, subsoil, gravel
struct LayerTuning {
    double thickness;             // units, perpendicular, on flat ground below the line
    double slopeStart, slopeEnd;  // degrees
};
// `taper` (v0.2.42 g2) is g, the weight of horizontal distance against
// depth in the distance to the nearest surface point (above 1: a cell's
// nearest surface is its own top within its top cell); `scree` the gravel
// laid at the foot of steep ground rising beside a column (units, thinning
// with distance to nothing past the reach).
struct SoilTuning {
    std::array<LayerTuning, kSoilLayers> layers;
    double stoneLine, stoneLineNoise, stoneLineBlend;  // units
    double taper, scree;
};
inline constexpr SoilTuning kDefaultSoil{{{{1.5, 25.0, 35.0}, {2.5, 30.0, 40.0}, {4.5, 37.0, 47.0}}}, 3000.0, 300.0, 400.0, 3.0, 2.0};

// --- the crust (v0.2.42 g3; design/crust.md, worldgen/crust-strength) --------
// The crust's strength at a cell is the profile (BiasProfile: its strength
// curve, solid where strength + caves > 0) read at e ÷ f: e the cell's
// distance to the nearest surface point (isotropic, faces within
// kCrustReach units counted), f its depth factor in (0, 1]. f falls from 1
// with the steepness of the surface near the cell (the blended normal's,
// over steepStart to steepEnd degrees) times the openness there (`erosion`'s
// E/σ over openStart to openEnd), by up to k, so on steep, rugged ground the
// whole profile shrinks toward the surface and the caves open through it
// (O2); none below sea level plus seaMargin (sea floors sealed), fading in
// over the next 8 units. Placeholders, to judge by eye.
struct CrustTuning {
    double k;                     // [0, 1)
    double steepStart, steepEnd;  // degrees
    double openStart, openEnd;    // E/σ
    double seaMargin;             // units above sea level
};
inline constexpr CrustTuning kDefaultCrust{0.9, 40.0, 60.0, 0.5, 1.5, 8.0};
inline constexpr double kCrustReach = 3.0;     // units: faces within this count toward a cell's distance
inline constexpr double kCaveWaterDepth = 8.0;  // open air below sea level this far under its column's top is water
const CrustTuning& crustTuning();
// How much the crust may thin at a column, from its openness E/σ and its
// surface (none at sea): f = 1 − crustSteepness(degrees) · opening, so the
// least f there, at the steepest, is 1 − opening (what bounds where the
// caves can cut in a column: the safe band per column).
double crustOpening(double openness, double surface, const CrustTuning& t = crustTuning());
// The steepness weight for the nearby surface's slope, in degrees.
double crustSteepness(double degrees, const CrustTuning& t = crustTuning());

struct Tuning {
    std::array<float, kTierCount> landmassGain;  // each tier's band's gain, in Tier's order
    double caveAbundance;                        // the profile's deep floor (caves cut under −it): how much is carved
    CrustTuning crust;                           // the crust's thinning (O2)
    ErosionTuning erosion;                       // `landmass`'s weathering by `erosion`
    MountainTuning mountains;                    // the ranges
    TerraceTuning terraces;                      // the per-octave terracing
    SoilTuning soil;                             // the soil's depth, the slopes and the stone line
};
Tuning defaultTuning();
// Fatal once the tables are in use (anything generated).
void tune(const Tuning& t);
// The bias profile in use (kDefaultBias, or tuned).
const BiasProfile& biasProfile();
// The soil tuning in use.
const SoilTuning& soilTuning();
// The bias at depth d > 0 below `surface` (d, since v0.2.42 c, measured
// along the normal: (surface − z) · cos θ, C2).
double bias(double d, const BiasProfile& p = biasProfile());
// The caves field's bound: |caves| ≤ 1 (its octaves' amplitudes are
// normalised to sum to 1, each octave within ±1).
inline constexpr double kCavesBound = 1.0;
// The safe band (v0.2.42 a; design/crust.md, worldgen/crust-strength): the
// depth above which the caves can't cut, whatever they are (bias(d) >
// kCavesBound for every d under it, so bias + caves > 0: solid). The
// crust's bias holds to crustDepth and then falls to the floor, so it is
// where the fall reaches the bound; 0 if the crust is under the bound
// (the caves could cut anywhere), the fall's end if the floor is over it.
double safeDepth(const BiasProfile& p = biasProfile());

// Solid where bias + caves > 0 (world: the density threshold), below
// `surface` only: caves only carve.
inline constexpr double kDensityThreshold = 0.0;
// At depth d below `surface` (negative above), with the caves field's value
// n there (not read above `surface`, where it isn't sampled).
inline bool solidAt(double d, double n, const BiasProfile& p = biasProfile()) { return d > 0.0 && bias(d, p) + n > kDensityThreshold; }

// --- materials -------------------------------------------------------------
inline constexpr WorldgenMaterial kGrass{1}, kDirt{2}, kStone{3}, kGravel{4}, kWater{5};
// Coarse water by its depth straight down (v0.2.14 step f):
// coarse Bricks and the 2D draw water opaque, so it shows its depth by
// band, shallowest first (water under 2 units deep, under 6, 14, 30, then
// deeper). Full-detail chunks hold kWater (static water). A band is local:
// sea level less the column's own surface.
inline constexpr WorldgenMaterial kWaterBands[] = {{6}, {7}, {8}, {9}, {10}};
inline constexpr double kWaterBandDepths[] = {2.0, 6.0, 14.0, 30.0};  // each band's lower limit, the last open
constexpr bool isWater(WorldgenMaterial m) { return m == kWater || (m.value >= kWaterBands[0].value && m.value <= kWaterBands[4].value); }
// The band for water `depth` units deep (sea level less the floor).
WorldgenMaterial waterBand(double depth);
inline constexpr double kSoilDepth = 4.0;  // gravel under water this deep below the top (along the normal)
inline constexpr WorldgenMaterial kSubsoil{11};  // v0.2.42 c: subsoil_clay, under the topsoil

// --- rock (v0.2.43; design/geology.md, geology/rock-selection) ---------------
// The eight appearance superclasses, stand-ins for the specific rocks to
// come; each a stone and a gravel. Grey is kStone and kGravel, the generic
// markers the soil's rule returns, mapped to the rock at the cell.
enum class Rock : std::uint8_t { Grey, White, Cream, Tan, Red, Charcoal, Olive, Rose };
inline constexpr int kRockCount = 8;
inline constexpr WorldgenMaterial kStones[kRockCount] = {kStone, {12}, {13}, {14}, {15}, {16}, {17}, {18}};
inline constexpr WorldgenMaterial kGravels[kRockCount] = {kGravel, {19}, {20}, {21}, {22}, {23}, {24}, {25}};
inline constexpr WorldgenMaterial kGravelMixed{26};  // the sea floor's: transported gravel, a mix of rocks
constexpr bool isStone(WorldgenMaterial m) { return m == kStone || (m.value >= 12 && m.value <= 18) || (m.value >= 27 && m.value < 27 + 35); }  // the specific rocks too (v0.2.44 c)
constexpr bool isGravel(WorldgenMaterial m) { return m == kGravel || (m.value >= 19 && m.value <= 26); }
// A generic stone or gravel (kStone, kGravel) as the rock's; others as they are.
constexpr WorldgenMaterial withRock(WorldgenMaterial m, Rock r) {
    return m == kStone ? kStones[static_cast<int>(r)] : m == kGravel ? kGravels[static_cast<int>(r)] : m;
}
// The inputs at a point: `belt` how much a mountain belt it is (0 to 1, from
// the trigger), `setting` and `composition` the geology fields' values,
// `above` its height above the cover's base (units; positive: in the
// cover), `volcanic` its height above the volcanic tier's base (positive:
// in it; v0.2.44 a), `rift` how much of the province there is rift or
// hotspot rather than arc (0 to 1).
struct RockInputs {
    double belt, setting, composition, above, volcanic = -1.0, rift = 0.0;
};
// The tiers, top down: the volcanic tier lies on what it erupted through,
// the cover on the basement (design/geology.md, geology/rock-selection).
enum class RockTier : std::uint8_t { Basement, Cover, Volcanic };
constexpr RockTier tierOf(const RockInputs& in) {
    return in.volcanic > 0.0 ? RockTier::Volcanic : in.above > 0.0 ? RockTier::Cover : RockTier::Basement;
}
// A point's tier and superclass: each superclass's score within the tier
// is linear in the inputs, the highest wins; the tier is by the signs of
// `volcanic` and `above`, each linear too. So where the eight corners of a
// lattice cell (the inputs interpolated trilinearly) agree on tier and
// rock, the whole cell does.
struct TieredRock {
    RockTier tier;
    Rock rock;
    constexpr bool operator==(const TieredRock&) const = default;
};
TieredRock tieredRockOf(const RockInputs& in);
inline Rock rockOf(const RockInputs& in) { return tieredRockOf(in).rock; }
// The mountain belts' weight from the trigger T: the ranges lie where D =
// (1 − 2|T|) − triggerLevel is positive (withMountains); a smoothstep over
// D from −0.15 to 0.1, so the belts and their margins.
double beltWeight(double trigger);
// The cover's base (units): an elevation of its own, from its noise and
// higher in the belts (placeholders).
double coverBaseAt(double coverNoise, double belt);
// The volcanic provinces (v0.2.44 a) from their field's value and the belts'
// weight: arcs along the belts' flanks where the field is low, rifts and
// hotspots where it is high; the tier's base (units) an elevation of its
// own, far above any terrain outside the provinces and below the surface
// inside them, and how much of the province is rift.
struct VolcanicProvince {
    double base, rift;
};
VolcanicProvince volcanicAt(double volcanicNoise, double belt);

// --- specific rocks (v0.2.44 c; proposals/chunk-variety.md, "Rocks") --------
// The rocks the superclasses resolve into at 1× and 2× (cells of 1 and 2
// units), grouped by tier and superclass, each group's base member first
// (the fallback where neighbouring chunks share nothing). Kimberlite,
// carbonatite and chert are blocks but not placed (features, with the
// minerals work).
enum class Member : std::uint8_t {
    // cover
    Shale, Chalk, Limestone, Dolostone, Sandstone, Arkose, Conglomerate, Siltstone, RedSandstone, RedMudstone,
    // volcanic
    Andesite, Pumice, Tuff, Rhyolite, Basalt, Obsidian, Trachyte,
    // basement
    Granite, Granodiorite, Diorite, Slate, Phyllite, Schist, Gneiss, Marble, Quartzite, Gabbro, Amphibolite, Serpentinite, Peridotite,
    Greenstone, Soapstone, PinkGranite, OrangeGranite, Syenite
};
inline constexpr int kMemberCount = 35;
using MemberSet = std::uint64_t;  // bit m: Member m
constexpr MemberSet bit(Member m) { return MemberSet{1} << static_cast<int>(m); }
inline constexpr MemberSet kAllMembers = (MemberSet{1} << kMemberCount) - 1;
// Each rock's stone (materials 27 to 61, in Member's order).
constexpr WorldgenMaterial memberStone(Member m) { return {static_cast<std::uint16_t>(27 + static_cast<int>(m))}; }
const char* memberName(Member m);
// A tier's and superclass's candidates, base first (empty if the tier
// never chooses the superclass).
std::span<const Member> candidates(RockTier tier, Rock rock);
// A member's superclass, and any stone as its superclass's (a specific
// rock's as its group's; others as they are).
Rock superclassOf(Member m);
WorldgenMaterial superclassStone(WorldgenMaterial m);
// The inputs a rock's preference reads: the superclasses' (the belt,
// setting, composition, how much rift), the metamorphic grade (0 to 1: in
// the basement, depth below the cover's base over 4,000 units, clamped at
// the lattice's points), and the variety field.
struct MemberInputs {
    double belt, setting, composition, rift, grade, variety;
};
// A rock's preference: linear in the inputs, scaled within its group so
// that no two of a group's preferences differ by more than
// kPreferenceSpread over the inputs' ranges.
double preference(Member m, const MemberInputs& in);
inline constexpr double kPreferenceSpread = 2.0;
// A member's presence p (0 to 1, trilinear from the chunk's corners) lowers
// its preference by kPresencePenalty × (1 − p); a group's base member has
// at least kBaseFloor of presence everywhere. kPresencePenalty × kBaseFloor
// exceeds the spread, so a member with no presence at a point never wins
// there: on a chunk face, where presence comes from the face's corners
// alone, both chunks choose alike.
inline constexpr double kBaseFloor = 0.25, kPresencePenalty = 10.0;
static_assert(kPresencePenalty * kBaseFloor > kPreferenceSpread);
// A chunk's set: each group's top kSetSize members by preference at the
// chunk's centre, among `within` (a 1× chunk's parent's set).
inline constexpr int kSetSize = 2;
MemberSet chunkSet(const MemberInputs& centre, MemberSet within = kAllMembers);
// The member a point takes: its tier's and superclass's candidate with the
// highest preference less the presence penalty; `presence(m)` its presence
// there. The base member when the group has no candidate with presence.
template <class P>
Member memberOf(RockTier tier, Rock rock, const MemberInputs& in, P&& presence) {
    const std::span<const Member> c = candidates(tier, rock);
    Member best = c.front();
    double top = -1e300;
    for (std::size_t k = 0; k < c.size(); ++k) {
        double p = presence(c[k]);
        if (k == 0) p = kBaseFloor + (1.0 - kBaseFloor) * p;
        const double v = preference(c[k], in) - kPresencePenalty * (1.0 - p);
        if (v > top) top = v, best = c[k];
    }
    return best;
}

// A column's soil (v0.2.42 c, g1), from its surface, its slope (∂h/∂x,
// ∂h/∂y) and the stone line's field there: cos θ (so a depth along the
// normal is the vertical one times it), each layer's thickness
// perpendicular (0 where it is under half a unit: absent), their sum
// `depth` (0: bare stone), and whether the column is steep (bare by
// slope: past every layer's band; a face, for the columns beside it).
struct ColumnSoil {
    double cos = 1.0;
    std::array<double, kSoilLayers> layers{};
    double depth = 0.0;
    bool steep = false;
};
ColumnSoil columnSoil(double surface, double slopeX, double slopeY, double stoneLine);
// A solid cell's material at depth d along the normal below its column's
// surface (d ≥ 0, units), with `face` the nearest steep face's distance
// (∞ if none within reach): stone where the column is bare, below its
// layers, or where the face is nearer than the top; else soil (loam),
// subsoil, gravel by d, and grass for soil in the column's top cell
// (`top`: the solid cell the surface is in); gravel to kSoilDepth under
// the sea. `scale` is the cell size the layers' thicknesses are counted
// in (1 at full detail; a coarse level's cell size: the same rule in
// cells, design/crust.md, worldgen/crust-levels-of-detail); `face` and d
// stay in units.
WorldgenMaterial soilLayer(double d, const ColumnSoil& c, bool land, double face, double scale, bool top);
// (v0.2.42 g2: d is the distance to the nearest surface point and c that
// point's soil, design/crust.md, worldgen/nearest-surface; `face` ∞.)
// (Before v0.2.42 c, and still for open air.) A cell's material at height z (its topmost point), from what is known at
// the cell (generation stays local, no probing of the
// column): `solid` from the density, `top` the column's `surface` there
// (the 2D's top: a node's own surface). Grass within a unit of `top` (or
// above it, on a shelf) above sea level, dirt to kSoilDepth, stone below;
// gravel instead of grass and dirt under the sea. Open air below sea level
// is water down to `crustDepth` below `top` (the column's bias profile's
// crust depth: caves deeper stay dry, one reaching
// within the crust takes water at its top); air elsewhere.
WorldgenMaterial material(double z, bool solid, double top, double crustDepth);
// Terra's worldgen palette (water is static water until fluids; coarse
// water, by band, is opaque water).
const WorldgenPalette& palette();

}  // namespace cartographer::terra
