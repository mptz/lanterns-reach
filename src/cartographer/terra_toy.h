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
    Landmass = 0,
    Trigger = 1,
    Erosion = 2,
    LandStyle = 3,
    Terraces = 4,
    Caves = 5,
    Ranges = 6,
    Mountains = 7,
    RidgeStyle = 8
};
inline constexpr Field kFields[] = {Field::Landmass, Field::Trigger, Field::Erosion, Field::LandStyle, Field::Terraces,
                                    Field::Caves,    Field::Ranges,  Field::Mountains, Field::RidgeStyle};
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
// The sum of all the field's amplitudes (|field| ≤ it; the ridged sum's
// normalisation).
double totalAmplitude(Field f);

// --- erosion (v0.2.15 step h; being tuned) ----------------------------------
// `erosion` (E) weathers `landmass` octave by octave (owner, 2026-12-05: a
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
// octave (owner, 2026-12-05: in place of three curve points, far, mid and
// near, whose floor and max were interpolated): the factor runs from 1 − d
// to 1 + d, and with `at` 0 its mean is 1, so each octave keeps its listed
// relief on average and erosion only moves it around (flat where E is low,
// rough where high). The octave's mean height is untouched either way (its
// noise averages zero, E a separate field). The defaults: the continental
// octaves left alone, 65,536 ramping into the hills, which peak from 32,768
// to 4,096 (one octave below the ridged mountains' top), and the finer
// octaves rough in patches too (owner, 2026-12-05: rougher in some places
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
constexpr bool sampledInFull(Field f) { return f == Field::Ranges || f == Field::Trigger; }
// `mountains` is ridged (cartographer::NoiseField::ridged): each octave's
// value 1 − 2|noise|, twice the noise's slope.
constexpr bool ridgedField(Field f) { return f == Field::Mountains; }

// --- mountain ranges (v0.2.15 step h; being tuned, untested) ------------------
// Ranges stand in belts along the zero lines of `ranges` (one octave at
// 65,536, sampled in full: belts about 6 miles apart), and rise as their
// own ridged surface, `mountains` (32,768 down to 4), so their crests are
// sharp and uneroded (owner, 2026-12-05: sharp, cresty terrain first; a
// max of the terrain and the mountains, not an uplift; adventurous).
//   - The belt b(q): 1 within `width` of the zero line (|q| ≤ width), 0
//     past width + edge, a smoothstep between: a narrow edge makes an
//     escarpment, the range's whole height over the edge's width.
//   - The mountain surface M from the ridged sum (below).
//   - The height: h = base + b × min(f(M − base), cliffCap), f the smooth
//     ramp (0 below −talus, (x + talus)² / (4 talus) within, x above): the
//     max of base and M where b is 1, a concave apron `talus` wide at the
//     foot (talus or scree), the escarpment no higher than cliffCap.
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
//   - M = height × (R / A + 1) / 2 + L, A the ridged octaves' summed
//     amplitude, L landmass's first `lift` octaves (owner, 2026-12-05: 2,
//     so inland ranges stand higher than coastal ones; they still shape the
//     base too). Linear (owner: no exponent; u² concentrated the relief at
//     the peaks and flattened the ground below, and 4 made spires), so the
//     engine accumulates M itself, coarsest first: L once landmass's
//     `lift`th octave is in, plus each ridged octave at height / A of its
//     own (its terracing in those units), the ridged sum centred (no +1/2).
//   - Where they stand (owner, 2026-12-05: no filter that fades them in;
//     mountains where M, offset, stands above the base, so their edges are
//     a contour of a many-octave sum, ragged at every scale like a
//     coastline): the ranges' trigger D = (1 − 2|T|) − triggerLevel, T the
//     `trigger` field (131,072 and 65,536, in full), highest along T's
//     winding zero lines, adds triggerHeight × D to M where it raises: [a]
//     raises by (M + βD)⁺; [b] raises by M' + βD and still cuts by M', so
//     the offset never makes trenches (between the two, the base).
//   - The continental trigger (owner, 2026-12-05: heights of land, bigger
//     than the ranges): γ min(L − continentLevel, 0), L landmass's first
//     `lift` octaves, so mountains stand on the high ground, buried below
//     it; never raised, as an unbounded raise lifted the high ground's
//     peaks to the ceiling (γ 2: 0.17% of the map clamped). Each trigger is off
//     at 0 (triggerHeight, continentGain); the offset is the larger of
//     those on (either kind of mountain stands), none when both are off
//     (owner, 2026-12-05: both together not too mountainous).
//   - The ridged octaves are weighted (`strength`, FastNoise2's weighted
//     strength, NoiseField::weighted): each octave's change adds strength
//     × its amplitude × the change of every octave above it in its band.
struct MountainTuning {
    double height;    // the ridged part's highest (units; 0: none; owner, 2026-12-05: 5,500 with the lift; the rare peak past the ceiling clamped)
    double width;     // the belt's half-width in the ranges field's value
    double edge;      // the belt's edge in that value (escarpments)
    double talus;     // the apron's width at the foot (units)
    double cliffCap;  // the most a range stands above the base (units)
    double strength;  // the ridged octaves' weighting [0, 1] (owner, 2026-12-05: 0.25, less needle-like than 0.5)
    double depth;     // M's zero level: M less this is above or below sea level (units)
    double fade;      // the max's and the min's fade from M' = 0 (units)
    double coast;     // q's half-width for w: [a] below −coast, [b] above (0, 1]
    double shelf;     // [a]'s damping to the shore, in the base's height or depth (units)
    double trench;    // [a]'s mirror of M under the sea, its scale [0, 2]
    double triggerHeight;  // β: D's offset to M per unit (units)
    double triggerLevel;   // D's level: D = (1 − 2|T|) − it, positive within (1 − it) / 2 of T's zero lines
    double continentGain;   // γ: the continental offset per unit of L below continentLevel (0: off)
    double continentLevel;  // L's level for the continental mountains (units)
    bool belts;       // the belts (and cliffCap) instead of everywhere
    int lift;         // landmass's first octaves in M too [0, 9] (owner, 2026-12-05: 2, inland ranges standing higher)
};
inline constexpr MountainTuning kDefaultMountains{5500.0, 0.12, 0.01, 300.0, 6000.0, 0.25, 2000.0, 2000.0, 0.3, 1000.0, 0.5, 3000.0, 0.8, 4.0, 1025.0, false, 2};
// (M purely ridged: its terracing is the engine's, per octave; the cliff
// bands on M gone, owner 2026-12-05.)
// The weighted strength of a ridged field's octaves (0 for others).
float ridgedWeighting(Field f);
// A column's height with the mountains: from its base (landmass with
// erosion), its `ranges` value, M as the engine made it and its `trigger`
// value, and L (ShapeGrid::l).
double withMountains(double base, double ranges, double mountain, double trigger, double lifted);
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
//   - Cᵢ = decay × Cᵢ₋₁ + nᵢ (owner, 2026-12-05: a decaying sum, as E's):
//     never in the height; σᵢ its sd (kNoiseSd × √(Σ decay²ʲ)). Each
//     octave's terracing mix from C/σ: for F mᶠ =
//     smoothstep((C/σ − atF) / spreadF + 1/2); for R, apart from F's
//     (owner, 2026-12-05), from a triangle wave of C/σ (kTriangle cycles
//     a σ: up and down each two thirds of a σ), mᴿ = smoothstep((tri −
//     atR) / spreadR + 1/2).
//   - Each far, mid and near octave's own contribution quantised before
//     it is added (owner, 2026-12-05: not the running sum, so no strata
//     and no octave re-quantising another's cliffs): F += eᵢ Q(aᵢ nᵢ; k aᵢ),
//     R += Q(bᵢ wᵢ rᵢ; k bᵢ), Q(x) = x + m (stair(x / step) step − x), the
//     stair flat for 1 − riser of a step and up by a smoothstep over the
//     rest, the tread at the step's foot so it only takes away (owner,
//     2026-12-05: in place of the centred overlay, whose lips stood as
//     walls along the step contours). A cliff is m × step tall
//     along its octave's contour, so it tapers where C's mix fades along it.
//   - Winding (owner, 2026-12-05: the cliffs' size from their octave, their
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
//   - Styles (owner, 2026-12-05: cliffs and winding not everywhere, one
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
    double decay;    // C's decay [0, 1): Cᵢ = decay × Cᵢ₋₁ + nᵢ (owner, 2026-12-05: decay, as E)
    double top;      // the coarsest wavelength terraced (owner, 2026-12-05: 65,536)
    // The windings by style (the finer octaves in a cliff line's contour,
    // [0, 3]; 0: its own octave's): landmass's by thirds of LandStyle; the
    // ridged octaves' in RidgeStyle's upper quarters (its lower half
    // untraced). blend: the borders' half-width in the style's σ.
    std::array<int, 3> windingF;
    std::array<int, 2> windingR;
    double blend;
};
// (owner, 2026-12-05: the ridged octaves' stairs of their own octave left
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
// The generator's declared surface range (owner, 2026-12-05;
// world/octave-pyramid's decision: no bounds derived from the formulas):
// `surface` is clamped to it, so whatever needs "below everything" or
// "above everything" reads these, whatever the tuning.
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
    TerraceTuning terraces;                      // the per-octave terracing
};
Tuning defaultTuning();
// Fatal once the tables are in use (anything generated).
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
