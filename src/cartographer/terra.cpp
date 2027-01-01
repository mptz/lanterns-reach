// Terra's generator (terra.h).

#include "cartographer/terra.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <vector>

#include "fatal.h"

namespace cartographer::terra {

namespace {

// Placeholders, all, judged by eye (v0.2.15 steps f to h).
//   landmass, the height in units: one series at gain ½ from 262,144 down
//   to 4 (the top octave 262,144, continents about 25
//   miles across; height to come from the ridged mountains, so landmass's
//   own relief gentle), its top amplitude kLandmassTop (2,800, from 3,000, to
//   keep the mountains clear of the ceiling once erosion's contrast left the
//   continental octaves at full amplitude): every octave's steepest slope the
//   same. Peaks (1024² samples at 4,096 spacing, seed "lantern"): 4,736,
//   lowest −4,831 (0.86 of the summed amplitude, about 5,600). caves, the 3D
//   field that carves: 512 down to 4 (512 added for bigger chambers), gain
//   0.6, normalised so the amplitudes sum to 1.
// Tiers by wavelength (seed_keys.h): near up to 512, far from 1,024.
constexpr double kLandmassTop = 2800.0;
constexpr double kCavesSum = 2.4580096;  // Σ 0.6^i, i = 0..7
constexpr Band kLandmass[] = {
    {Tier::Far, 0, 9, 262144.0, kLandmassTop, 0.5f},
    {Tier::Near, 9, 8, 512.0, kLandmassTop / 512.0, 0.65f},
};
static_assert(9 + 8 == kLandmassOctaves, "erosion's contrast, one a landmass octave");
// erosion (E): landmass's wavelengths down to 1,024, each octave weighing 1
// (its sum decays: terra.h). None finer: the finer
// landmass octaves read E as it stands at 1,024, so their roughness varies
// by patches of ground hundreds of feet to miles across, not at their own
// scale (with E's own octaves there, about 64% of each one's spread was
// its own octave's: a texture, no rough or smooth places).
constexpr Band kErosion[] = {
    {Tier::Far, 0, 9, 262144.0, 1.0, 1.0f},
};
// trigger (T): 262,144 and 131,072, the ranges along its zero lines (up from
// 131,072 and 65,536 with triggerLevel 0.9 and β 6,000, about half as many
// ranges, each about as wide and tall); mountains: ridged, 65,536 down to 4
// (features at the trigger's scale, knife-edges to a few feet), gain 0.5
// throughout (amplitudes relative: the height scales).
constexpr Band kTrigger[] = {
    {Tier::Far, 0, 2, 262144.0, 1.0, 0.5f},
};
// terraces (C, the terrace control): as erosion's, each octave weighing 1
// (its sum decays).
// landStyle, ridgeStyle: the styles' fields (terra.h), continental.
constexpr Band kStyle[] = {
    {Tier::Far, 0, 2, 262144.0, 1.0, 0.5f},
};
constexpr Band kTerraces[] = {
    {Tier::Far, 0, 9, 262144.0, 1.0, 1.0f},
    {Tier::Near, 9, 8, 512.0, 1.0, 1.0f},
};
constexpr Band kMountains[] = {
    {Tier::Far, 0, 7, 65536.0, 1.0, 0.5f},
    {Tier::Near, 7, 8, 512.0, 1.0 / 128.0, 0.5f},
};
// stoneLine: the stone line's wobble (v0.2.42 c), 8,192 and 4,096 (miles).
constexpr Band kStoneLine[] = {
    {Tier::Far, 0, 2, 8192.0, 1.0 / 1.5, 0.5f},
};
// Geology (v0.2.43): long wavelengths only, so whole ridges are one rock;
// the 3D fields 32,768 and 16,384 (v0.2.44 b'; 16,384 and 8,192 before), the cover's base 32,768 and 16,384
// (amplitude 1: shaped where read). Placeholders.
constexpr Band kGeology[] = {
    {Tier::Far, 0, 2, 32768.0, 1.0, 0.5f},
};
constexpr Band kCoverBase[] = {
    {Tier::Far, 0, 2, 32768.0, 1.0, 0.5f},
};
// The volcanic provinces (v0.2.44 a): 16,384 and 8,192, so a province is a
// few miles across. Placeholder.
constexpr Band kVolcanic[] = {
    {Tier::Far, 0, 2, 16384.0, 1.0, 0.5f},
};
// The specific rocks' variety (v0.2.44 c): 1,024 and 512 (owner: 1,000 to
// start), so a rock's patch is a few hundred units along the surface.
constexpr Band kVariety[] = {
    {Tier::Far, 0, 1, 1024.0, 1.0, 0.5f},
    {Tier::Near, 1, 1, 512.0, 0.5, 0.5f},
};
constexpr Band kCaves[] = {
    {Tier::Near, 0, 8, 512.0, 1.0 / kCavesSum, 0.6f},
};

// The tuning the tables are built from (tune), and whether they are.
Tuning gTuning = defaultTuning();
std::atomic<bool> gBuilt{false};

struct Table {
    std::array<Band, std::size(kLandmass)> landmass;      // kLandmass with the tuned gains
    BiasProfile bias;
    SoilTuning soil;
    CrustTuning crust;
    ErosionTuning erosionTuning;  // its far, mid and near curve points by wavelength, not tiers
    MountainTuning mountains;
    TerraceTuning terraces;
    std::vector<Step> schedule;  // the per-octave engine's (terra.h)
    std::array<std::vector<Octave>, kFieldIdCount> octaves;
    std::array<double, kFieldIdCount> total{};
};

std::span<const Band> bandsOf(const Table& t, Field f) {
    switch (f) {
        case Field::Landmass: return t.landmass;
        case Field::Erosion: return kErosion;
        case Field::Trigger: return kTrigger;
        case Field::Terraces: return kTerraces;
        case Field::LandStyle:
        case Field::RidgeStyle: return kStyle;
        case Field::Mountains: return kMountains;
        case Field::Caves: return kCaves;
        case Field::StoneLine: return kStoneLine;
        case Field::GeoSetting:
        case Field::GeoComposition: return kGeology;
        case Field::CoverBase: return kCoverBase;
        case Field::Volcanic: return kVolcanic;
        case Field::Variety: return kVariety;
    }
    return {};
}

Table build() {
    Table t;
    for (std::size_t i = 0; i < t.landmass.size(); ++i) {
        t.landmass[i] = kLandmass[i];
        t.landmass[i].gain = gTuning.landmassGain[static_cast<std::size_t>(kLandmass[i].tier)];
    }
    t.bias = kDefaultBias;
    t.bias.deepFloor = gTuning.caveAbundance;
    t.crust = gTuning.crust;
    FATAL_UNLESS(t.crust.k >= 0.0 && t.crust.k < 1.0 && t.crust.steepStart < t.crust.steepEnd && t.crust.openStart < t.crust.openEnd &&
                     t.crust.seaMargin >= 0.0,
                 "the crust's tuning out of range");
    t.soil = gTuning.soil;
    for (const LayerTuning& l : t.soil.layers)
        FATAL_UNLESS(l.thickness >= 0.0 && l.slopeStart >= 0.0 && l.slopeStart < l.slopeEnd && l.slopeEnd <= 90.0,
                     "a soil layer's tuning out of range");
    FATAL_UNLESS(t.soil.stoneLineNoise >= 0.0 && t.soil.stoneLineBlend > 0.0, "the stone line's tuning out of range");
    FATAL_UNLESS(t.soil.taper > 1.0 && t.soil.scree >= 0.0, "the soil's taper (above 1) or scree (0 or more) out of range");
    const ErosionTuning& e = gTuning.erosion;
    t.erosionTuning = e;
    FATAL_UNLESS(e.decay >= 0.0 && e.decay < 1.0 && e.spread > 0.0, "erosion's decay out of [0, 1), or its spread not positive");
    for (const double d : e.contrast) FATAL_UNLESS(d >= 0.0 && d < 1.0, "an erosion contrast out of [0, 1)");
    t.mountains = gTuning.mountains;
    t.terraces = gTuning.terraces;
    {
        const TerraceTuning& tr = t.terraces;
        FATAL_UNLESS(tr.k >= 0.0 && tr.riser > 0.0 && tr.riser <= 1.0 && tr.spreadF > 0.0 && tr.spreadR > 0.0 && tr.decay >= 0.0 &&
                         tr.decay < 1.0 && tr.top > 0.0 && tr.blend > 0.0,
                     "a terrace tuning out of range");
        for (const int w : t.terraces.windingF) FATAL_UNLESS(w >= 0 && w <= ShapeGrid::kMaxWinding, "a landmass winding out of [0, 3]");
        for (const int w : t.terraces.windingR) FATAL_UNLESS(w >= 0 && w <= ShapeGrid::kMaxWinding, "a ridged winding out of [0, 3]");
    }
    {
        const MountainTuning& m = t.mountains;
        FATAL_UNLESS(m.height >= 0.0 && m.talus >= 0.0 && m.strength >= 0.0 && m.strength <= 1.0 && m.triggerHeight >= 0.0 &&
                         m.triggerLevel <= 1.0 && m.continentGain >= 0.0 && m.lift >= 0 && m.lift <= 9,
                     "a mountain tuning out of range");
    }
    for (Field f : kFields) {
        auto& out = t.octaves[fieldId(f)];
        for (const Band& b : bandsOf(t, f)) {
            FATAL_UNLESS(b.first == out.size(), "a field's bands out of order");
            double a = b.amplitude;
            for (int i = 0; i < b.count; ++i, a *= static_cast<double>(b.gain)) {
                out.push_back({b.first + static_cast<std::uint32_t>(i), b.top / static_cast<double>(1 << i), a, b.tier});
            }
        }
        for (const Octave& o : out) t.total[fieldId(f)] += o.amplitude;
    }
    // The schedule: every octave of C, F and R, coarsest first, C then F
    // then R at a wavelength; σ, C's sd down to each wavelength.
    {
        const auto add = [&](Field f) {
            for (const Band& b : bandsOf(t, f)) {
                double a = b.amplitude;
                for (int i = 0; i < b.count; ++i, a *= static_cast<double>(b.gain)) {
                    Step s{f, b, i, b.top / static_cast<double>(1 << i), a};
                    // R's octaves in M's units: M = height × R / A + the lift
                    // (+ the trigger's offset), so each adds height / A × its own.
                    if (f == Field::Mountains) s.amplitude *= t.mountains.height / t.total[fieldId(Field::Mountains)];
                    s.lifts = f == Field::Landmass && t.mountains.height > 0.0 && b.first + static_cast<std::uint32_t>(i) + 1 == static_cast<std::uint32_t>(t.mountains.lift);
                    if (f == Field::Landmass) {
                        const double d = t.erosionTuning.contrast[b.first + static_cast<std::uint32_t>(i)];
                        s.floor = 1.0 - d;
                        s.max = 1.0 + d;
                    }
                    s.terraced = t.terraces.k > 0.0 && (f == Field::Landmass || f == Field::Mountains) && s.wavelength <= t.terraces.top;
                    t.schedule.push_back(s);
                }
            }
        };
        if (t.terraces.k > 0.0) {
            add(Field::Terraces);
            add(Field::LandStyle);
            if (t.mountains.height > 0.0) add(Field::RidgeStyle);
        }
        add(Field::Erosion);
        add(Field::Landmass);
        if (t.mountains.height > 0.0) add(Field::Mountains);
        const auto order = [](Field f) {
            return f == Field::Terraces     ? 0
               : f == Field::LandStyle  ? 1
               : f == Field::RidgeStyle ? 2
               : f == Field::Erosion    ? 3
               : f == Field::Landmass   ? 4
                                        : 5;
        };
        std::stable_sort(t.schedule.begin(), t.schedule.end(), [&](const Step& l, const Step& r) {
            return l.wavelength != r.wavelength ? l.wavelength > r.wavelength : order(l.field) < order(r.field);
        });
        // σ of the decaying sums: var ← decay² var + 1 an octave.
        bool firstR = true;
        double varC = 0.0, varE = 0.0;
        for (Step& s : t.schedule) {
            if (s.field == Field::Mountains) {
                s.firstR = firstR;
                firstR = false;
            }
            if (s.field == Field::Terraces) varC = t.terraces.decay * t.terraces.decay * varC + 1.0;
            if (s.field == Field::Erosion) varE = e.decay * e.decay * varE + 1.0;
            s.sigma = kNoiseSd * std::sqrt(varC);
            s.sigmaE = kNoiseSd * std::sqrt(varE);
        }
    }
    gBuilt = true;
    return t;
}

const Table& table() {
    static const Table t = build();
    return t;
}

double lerp(double a, double b, double s) { return a + (b - a) * s; }

}  // namespace

const char* fieldName(Field f) {
    switch (f) {
        case Field::Landmass: return "landmass";
        case Field::Erosion: return "erosion";
        case Field::Trigger: return "trigger";
        case Field::Terraces: return "terraces";
        case Field::LandStyle: return "landStyle";
        case Field::RidgeStyle: return "ridgeStyle";
        case Field::Mountains: return "mountains";
        case Field::Caves: return "caves";
        case Field::StoneLine: return "stoneLine";
        case Field::GeoSetting: return "geoSetting";
        case Field::GeoComposition: return "geoComposition";
        case Field::CoverBase: return "coverBase";
        case Field::Volcanic: return "volcanic";
        case Field::Variety: return "variety";
    }
    return "?";
}

Tuning defaultTuning() {
    Tuning t{};
    for (const Band& b : kLandmass) t.landmassGain[static_cast<std::size_t>(b.tier)] = b.gain;
    t.caveAbundance = kDefaultBias.deepFloor;
    t.crust = kDefaultCrust;
    t.erosion = kDefaultErosion;
    t.mountains = kDefaultMountains;
    t.terraces = kDefaultTerraces;
    t.soil = kDefaultSoil;
    return t;
}

void tune(const Tuning& t) {
    FATAL_UNLESS(!gBuilt, "the terrain tuned after its tables were in use");
    gTuning = t;
}

const BiasProfile& biasProfile() { return table().bias; }

const SoilTuning& soilTuning() { return table().soil; }
const CrustTuning& crustTuning() { return table().crust; }

namespace {
double smooth01(double a, double b, double x) {
    const double u = std::clamp((x - a) / (b - a), 0.0, 1.0);
    return u * u * (3.0 - 2.0 * u);
}
}  // namespace

double crustOpening(double openness, double surface, const CrustTuning& t) {
    const double land = smooth01(kSeaLevel + t.seaMargin, kSeaLevel + t.seaMargin + 8.0, surface);
    return t.k * smooth01(t.openStart, t.openEnd, openness) * land;
}

double crustSteepness(double degrees, const CrustTuning& t) { return smooth01(t.steepStart, t.steepEnd, degrees); }

namespace {
// The scores (v0.2.43, geology/rock-selection; placeholders to tune by the
// shares measured): in the cover, cream and white (limestone, chalk) where
// the composition is carbonate (positive), tan and red (sandstone, red beds)
// where it is clastic, red where the setting field is low, grey (shale;
// v0.2.44 b) where it is high; in the basement,
// grey and rose (granite, gneiss) where felsic (positive), rose where the
// setting field is high, charcoal and olive (basalt and gabbro;
// serpentinite, greenstone) where mafic, olive in the belts, and white
// (marble) where felsic in the belts; in the belts' cores olive where the
// setting field is low and white where it is high, so grey and charcoal
// keep the rest (their metamorphic rocks; v0.2.44 d: both had taken all
// of the belts' basement). In the volcanic tier (v0.2.44 a),
// by composition from basalt (charcoal, mafic, more in rifts) through
// andesite (grey, in arcs) to rhyolite (red, felsic); tuff (cream) where
// the setting field is high (explosive; ash sheets, most in arcs, any
// composition), pumice (white) where it is high and felsic; trachyte
// (rose) in rifts where it is low. Tuff and pumice lifted with the owner
// (v0.2.44 b'; tuff 1.7% of the tier, pumice 0.2%, before).
struct Score {
    Rock rock;
    double belt, setting, composition, rift, offset;
};
constexpr Score kCoverScores[] = {
    {Rock::Cream, 0.0, 0.0, 1.0, 0.0, 0.0},
    {Rock::White, 0.0, 0.0, 2.0, 0.0, -0.45},
    {Rock::Tan, 0.0, 0.0, -1.0, 0.0, 0.0},
    {Rock::Red, 0.0, -1.0, -1.0, 0.0, -0.3},
    {Rock::Grey, 0.0, 1.0, -1.0, 0.0, -0.35},  // v0.2.44 b: shale, where the setting field is high
};
constexpr Score kBasementScores[] = {
    {Rock::Grey, 0.0, 0.0, 1.0, 0.0, 0.2},
    {Rock::Rose, 0.0, 1.0, 1.0, 0.0, -0.1},
    {Rock::Charcoal, 0.0, 0.0, -1.0, 0.0, -0.2},
    {Rock::Olive, 1.0, -1.0, -1.0, 0.0, -0.7},
    {Rock::White, 1.5, 1.0, 1.0, 0.0, -1.5},
};
constexpr Score kVolcanicScores[] = {
    {Rock::Charcoal, 0.0, 0.0, -1.0, 1.0, 0.0},
    {Rock::Grey, 0.0, 0.0, 0.0, -1.0, 0.3},
    {Rock::Red, 0.0, 0.0, 1.0, 0.0, -0.25},
    {Rock::Cream, 0.0, 1.0, 0.0, -0.5, 0.3},
    {Rock::White, 0.0, 1.5, 1.0, 0.0, -0.95},
    {Rock::Rose, 0.0, -1.0, 0.5, 1.5, -1.5},
};
// The cover's base: its mean, its noise's amplitude and its rise in the
// belts (units; placeholders: on the plains the base lies below the
// surface, so the cover shows; in the belts it rises into the mountains,
// so their cores are basement and their peaks may wear a cap of cover).
constexpr double kCoverBaseMean = 150.0, kCoverBaseAmplitude = 2500.0, kCoverBaseUplift = 4000.0;
// The volcanic provinces (v0.2.44 a; placeholders): rifts and hotspots
// where the field rises from 0.75 to 1.05, arcs where it falls from 0.1
// to −0.15 and only on the belts' flanks (4b(1 − b), highest halfway up
// the belts' weight); the province's strength p the larger. The tier's
// base lies `low` below sea level where p is 1 and rises as `lift` ×
// (1 − p)/p, capped above any terrain, so it meets the surface inside the
// province's margin and a valley deep enough cuts through it.
constexpr double kRiftFrom = 0.75, kRiftTo = 1.05, kArcFrom = -0.1, kArcTo = 0.15;
constexpr double kVolcanicLow = -400.0, kVolcanicLift = 1200.0, kVolcanicCap = kSurfaceCeiling + 1024.0;
}  // namespace

TieredRock tieredRockOf(const RockInputs& in) {
    const RockTier tier = tierOf(in);
    const std::span<const Score> scores = tier == RockTier::Volcanic ? std::span<const Score>(kVolcanicScores)
                                          : tier == RockTier::Cover  ? std::span<const Score>(kCoverScores)
                                                                     : std::span<const Score>(kBasementScores);
    Rock best = scores.front().rock;
    double top = -std::numeric_limits<double>::infinity();
    for (const Score& s : scores) {
        const double v = s.belt * in.belt + s.setting * in.setting + s.composition * in.composition + s.rift * in.rift + s.offset;
        if (v > top) top = v, best = s.rock;
    }
    return {tier, best};
}

double beltWeight(double trigger) {
    const double d = (1.0 - 2.0 * std::abs(trigger)) - table().mountains.triggerLevel;
    return smooth01(-0.15, 0.1, d);
}

double coverBaseAt(double coverNoise, double belt) { return kCoverBaseMean + kCoverBaseAmplitude * coverNoise + kCoverBaseUplift * belt; }

namespace {
// The specific rocks (v0.2.44 c): each group's members in Member's order,
// base first, and each member's preference (placeholders). Within a group:
// the variety field splits the pairs geology doesn't decide; grey's
// basement runs slate, phyllite, schist, gneiss as the grade rises in the
// belts, gneiss deep anywhere (old shields), the granitoids elsewhere;
// amphibolite and peridotite deep, greenstone shallow in the belts; conglomerate near the belts, siltstone toward
// shale's setting; obsidian where the lava is felsic; syenite where the
// rose basement is least felsic.
struct Group {
    RockTier tier;
    Rock rock;
    Member first;
    int count;
};
constexpr Group kGroups[] = {
    {RockTier::Cover, Rock::Grey, Member::Shale, 1},
    {RockTier::Cover, Rock::White, Member::Chalk, 1},
    {RockTier::Cover, Rock::Cream, Member::Limestone, 2},
    {RockTier::Cover, Rock::Tan, Member::Sandstone, 4},
    {RockTier::Cover, Rock::Red, Member::RedSandstone, 2},
    {RockTier::Volcanic, Rock::Grey, Member::Andesite, 1},
    {RockTier::Volcanic, Rock::White, Member::Pumice, 1},
    {RockTier::Volcanic, Rock::Cream, Member::Tuff, 1},
    {RockTier::Volcanic, Rock::Red, Member::Rhyolite, 1},
    {RockTier::Volcanic, Rock::Charcoal, Member::Basalt, 2},
    {RockTier::Volcanic, Rock::Rose, Member::Trachyte, 1},
    {RockTier::Basement, Rock::Grey, Member::Granite, 7},
    {RockTier::Basement, Rock::White, Member::Marble, 2},
    {RockTier::Basement, Rock::Charcoal, Member::Gabbro, 2},
    {RockTier::Basement, Rock::Olive, Member::Serpentinite, 4},
    {RockTier::Basement, Rock::Rose, Member::PinkGranite, 3},
};
struct Preference {
    double belt, setting, composition, rift, grade, variety, offset;
};
constexpr Preference kPreferences[kMemberCount] = {
    // cover
    {0, 0, 0, 0, 0, 0, 0},           // shale
    {0, 0, 0, 0, 0, 0, 0},           // chalk
    {0, 0, 0, 0, 0, 0.5, 0},         // limestone
    {0, 0, 0, 0, 0, -0.5, 0},        // dolostone
    {0, 0, 0, 0, 0, 0, 0},           // sandstone
    {0, 0, 0, 0, 0, 1.0, -0.3},      // arkose
    {1.5, 0, 0, 0, 0, 0, -0.6},      // conglomerate
    {0, 0.8, 0, 0, 0, -0.5, -0.2},   // siltstone
    {0, 0, 0, 0, 0, 0.5, 0},         // red sandstone
    {0, 0, 0, 0, 0, -0.5, 0},        // red mudstone
    // volcanic
    {0, 0, 0, 0, 0, 0, 0},           // andesite
    {0, 0, 0, 0, 0, 0, 0},           // pumice
    {0, 0, 0, 0, 0, 0, 0},           // tuff
    {0, 0, 0, 0, 0, 0, 0},           // rhyolite
    {0, 0, 0, 0, 0, 0, 0},           // basalt
    {0, 0, 1.0, 0, 0, 1.0, -1.1},    // obsidian
    {0, 0, 0, 0, 0, 0, 0},           // trachyte
    // basement
    {0, 0, 0, 0, 0, 1.0, 0},         // granite
    {0, 0, 0, 0, 0, 0, 0.1},         // granodiorite
    {0, 0, -1.0, 0, 0, -1.0, -0.2},  // diorite
    {2.0, 0, 0, 0, -1.5, 0, -0.5},   // slate
    {2.0, 0, 0, 0, -0.5, 0, -0.6},   // phyllite
    {1.5, 0, 0, 0, 0.5, 0, -0.7},    // schist
    {0.5, 0, 0, 0, 2.0, 0, -1.1},    // gneiss
    {0, 0, 0, 0, 0, 0, 0},           // marble
    {0, 0, 0, 0, 0, 1.0, -0.4},      // quartzite
    {0, 0, 0, 0, 0, 0, 0},           // gabbro
    {1.5, 0, 0, 0, 1.0, 0, -0.65},   // amphibolite
    {0, 0, 0, 0, 0, 0, 0},           // serpentinite
    {0, 0, 0, 0, 1.5, 0, -1.45},     // peridotite
    {1.0, 0, 0, 0, -1.0, 0.5, -0.3}, // greenstone
    {0, 0, 0, 0, 0, -0.8, -0.5},     // soapstone
    {0, 0, 0, 0, 0, 0.5, 0},         // pink granite
    {0, 0, 0, 0, 0, -0.5, 0},        // orange granite
    {0, 0.3, -1.0, 0, 0, 0, -0.2},   // syenite
};
constexpr const char* kMemberNames[kMemberCount] = {
    "shale",     "chalk",     "limestone",    "dolostone",      "sandstone", "arkose",  "conglomerate", "siltstone",   "red sandstone",
    "red mudstone", "andesite", "pumice",     "tuff",           "rhyolite",  "basalt",  "obsidian",     "trachyte",    "granite",
    "granodiorite", "diorite", "slate",       "phyllite",       "schist",    "gneiss",  "marble",       "quartzite",   "gabbro",
    "amphibolite", "serpentinite", "peridotite", "greenstone",  "soapstone", "pink granite", "orange granite", "syenite"};
// The inputs' ranges: the 3D fields' sums within ±1.5 (amplitudes 1 and
// 0.5), the belt, rift and grade within [0, 1].
constexpr double kInputLow[] = {0.0, -1.5, -1.5, 0.0, 0.0, -1.5}, kInputHigh[] = {1.0, 1.5, 1.5, 1.0, 1.0, 1.5};
std::array<double, 6> coefficients(const Preference& p) { return {p.belt, p.setting, p.composition, p.rift, p.grade, p.variety}; }
// Each member's group and its group's scale (kPreferenceSpread over the
// widest difference two of its preferences reach, if wider).
struct MemberTable {
    std::array<int, kMemberCount> group{};
    std::array<double, kMemberCount> scale{};
};
const MemberTable& memberTable() {
    static const MemberTable t = [] {
        MemberTable m;
        m.group.fill(-1);
        for (int g = 0; g < static_cast<int>(std::size(kGroups)); ++g) {
            const Group& G = kGroups[g];
            double widest = 0.0;
            for (int a = 0; a < G.count; ++a)
                for (int b = 0; b < G.count; ++b) {
                    // max over the inputs' box of pref_a − pref_b: each input at the end its coefficient favours.
                    const auto ca = coefficients(kPreferences[static_cast<int>(G.first) + a]),
                               cb = coefficients(kPreferences[static_cast<int>(G.first) + b]);
                    double d = kPreferences[static_cast<int>(G.first) + a].offset - kPreferences[static_cast<int>(G.first) + b].offset;
                    for (std::size_t i = 0; i < 6; ++i) {
                        const double c = ca[i] - cb[i];
                        d += c > 0.0 ? c * kInputHigh[i] : c * kInputLow[i];
                    }
                    widest = std::max(widest, d);
                }
            for (int a = 0; a < G.count; ++a) {
                m.group[static_cast<std::size_t>(static_cast<int>(G.first) + a)] = g;
                m.scale[static_cast<std::size_t>(static_cast<int>(G.first) + a)] = widest > kPreferenceSpread ? kPreferenceSpread / widest : 1.0;
            }
        }
        for (int k = 0; k < kMemberCount; ++k) FATAL_UNLESS(m.group[static_cast<std::size_t>(k)] >= 0, "a rock in no group");
        return m;
    }();
    return t;
}
}  // namespace

const char* memberName(Member m) { return kMemberNames[static_cast<int>(m)]; }

Rock superclassOf(Member m) { return kGroups[static_cast<std::size_t>(memberTable().group[static_cast<std::size_t>(m)])].rock; }

WorldgenMaterial superclassStone(WorldgenMaterial m) {
    const int k = static_cast<int>(m.value) - static_cast<int>(memberStone(Member::Shale).value);
    return k >= 0 && k < kMemberCount ? kStones[static_cast<int>(superclassOf(static_cast<Member>(k)))] : m;
}

std::span<const Member> candidates(RockTier tier, Rock rock) {
    static const std::array<std::array<std::vector<Member>, kRockCount>, 3> table = [] {
        std::array<std::array<std::vector<Member>, kRockCount>, 3> t{};
        for (const Group& g : kGroups)
            for (int k = 0; k < g.count; ++k)
                t[static_cast<std::size_t>(g.tier)][static_cast<std::size_t>(g.rock)].push_back(static_cast<Member>(static_cast<int>(g.first) + k));
        return t;
    }();
    return table[static_cast<std::size_t>(tier)][static_cast<std::size_t>(rock)];
}

double preference(Member m, const MemberInputs& in) {
    const Preference& p = kPreferences[static_cast<int>(m)];
    return memberTable().scale[static_cast<std::size_t>(m)] *
           (p.belt * in.belt + p.setting * in.setting + p.composition * in.composition + p.rift * in.rift + p.grade * in.grade +
            p.variety * in.variety + p.offset);
}

MemberSet chunkSet(const MemberInputs& centre, MemberSet within) {
    MemberSet out = 0;
    for (const Group& g : kGroups) {
        std::array<std::pair<double, int>, 8> ranked{};
        int n = 0;
        for (int k = 0; k < g.count; ++k) {
            const Member m = static_cast<Member>(static_cast<int>(g.first) + k);
            if (within & bit(m)) ranked[static_cast<std::size_t>(n++)] = {-preference(m, centre), static_cast<int>(m)};
        }
        std::sort(ranked.begin(), ranked.begin() + n);
        for (int k = 0; k < std::min(n, kSetSize); ++k) out |= MemberSet{1} << ranked[static_cast<std::size_t>(k)].second;
    }
    return out;
}

VolcanicProvince volcanicAt(double volcanicNoise, double belt) {
    const double rift = smooth01(kRiftFrom, kRiftTo, volcanicNoise);
    const double arc = 4.0 * belt * (1.0 - belt) * smooth01(kArcFrom, kArcTo, -volcanicNoise);
    const double p = std::max(rift, arc);
    const double base = p <= 0.0 ? kVolcanicCap : std::min(kVolcanicCap, kVolcanicLow + kVolcanicLift * (1.0 - p) / p);
    return {base, rift + arc > 0.0 ? rift / (rift + arc) : 0.0};
}

std::span<const Band> bands(Field f) { return bandsOf(table(), f); }

int octavesSampled(const Band& b, double finest) {
    int n = 0;
    while (n < b.count && b.top / static_cast<double>(1 << n) >= finest) ++n;
    return n;
}

double bandAmplitude(const Band& b, int n) {
    double sum = 0.0, a = b.amplitude;
    for (int i = 0; i < n; ++i, a *= static_cast<double>(b.gain)) sum += a;
    return sum;
}

std::span<const Octave> octaves(Field f) { return table().octaves[fieldId(f)]; }

bool mountainsOn() { return table().mountains.height > 0.0; }


double withMountains(double base, double mountain, double trigger, double lifted) {
    const Table& t = table();
    const MountainTuning& m = t.mountains;
    if (m.height <= 0.0) return base;
    // The smooth ramp (the talus at the foot).
    const auto ramp = [k = m.talus](double x) { return x >= k ? x : x <= -k ? 0.0 : (x + k) * (x + k) / (4.0 * k); };
    // The triggers' offset (P = −the larger of βD + γ min(L, 0) and γ
    // min(L − level, 0), those on; none with both off). The continental one
    // only buries (below the level), so M on the high ground stands as it
    // is; the ranges are buried too where L is below sea level, at the same
    // rate, so they drown off the coasts rather than rise from the sea
    // floor everywhere.
    const bool ranges = m.triggerHeight > 0.0, continental = m.continentGain > 0.0;
    const double dr = m.triggerHeight * ((1.0 - 2.0 * std::abs(trigger)) - m.triggerLevel) + m.continentGain * std::min(lifted, 0.0);
    const double dc = m.continentGain * std::min(lifted - m.continentLevel, 0.0);
    const double p = ranges && continental ? -std::max(dr, dc) : ranges ? -dr : continental ? -dc : 0.0;
    // The max of the base and M − P, land and sea alike (terra.h).
    return base + ramp(mountain - p - base);
}

bool terracesOn() { return table().terraces.k > 0.0; }

std::span<const Step> schedule() { return table().schedule; }

ShapeGrid::ShapeGrid(std::size_t n)
    : size(n), f(n, 0.0), r(n, 0.0), c(n, 0.0), e(n, 0.0), w(n, 1.0), prev(n, 0.0), l(n, 0.0), styleF(n, 0.0), styleR(n, 0.0), v(n, 0.0) {
    for (Ring* ring : {&ringF, &ringR}) {
        for (auto& x : ring->sum) x.assign(n, 0.0);
        for (auto& x : ring->weight) x.assign(n, 0.0);
        ring->a.assign(n, kNever);
        ring->b.assign(n, kNever);
        ring->ca.assign(n, 0.0);
        ring->cb.assign(n, 0.0);
    }
}

namespace {


// floor, branch-free and without the library call (SSE2 has no rounding
// instruction), so the loops vectorise: round to nearest by the 2⁵² + 2⁵¹
// trick (exact for |x| < 2⁵¹, which every value here is), then down a
// step where that rounded up.
inline double fastFloor(double x) {
    constexpr double kMagic = 6755399441055744.0;
    const double i = (x + kMagic) - kMagic;
    return i > x ? i - 1.0 : i;
}
inline double clamp01(double x) { return x < 0.0 ? 0.0 : x > 1.0 ? 1.0 : x; }
inline double smoothClamped(double x) {
    const double t = clamp01(x);
    return t * t * (3.0 - 2.0 * t);
}

// Q (terra.h): z to steps of `step` (its reciprocal given), mixed in by
// m (m 0: z exactly, z + 0 × y). The tread at its step's foot, so the stair
// only takes away (the centred stair, an overlay half a
// step above z past each riser, raised walls along every step contour,
// the ridged octaves' crests worst): up to (1 − riser) of a step, riser /
// 2 − 1/2 of one on average, and above z only in a sliver at the riser's
// top (the smoothstep's flat end).
inline double quantise(double z, double step, double perStep, double riser, double perRiser, double m) {
    const double steps = z * perStep;
    const double i = fastFloor(steps), fr = steps - i;
    const double up = smoothClamped((fr - (1.0 - riser)) * perRiser);
    return z + m * (step * (i + up) - z);
}

}  // namespace

namespace {

// The style's σ (its two octaves, amplitudes 1 and ½).
constexpr double kStyleSd = kNoiseSd * 1.118033988749895;  // √1.25
// The style's measured tercile and upper quartile in S/σ, its borders (a
// million points over 400 far regions: sd 1.016, flatter than a normal,
// whose 0.43 and 0.67 gave thirds of 35, 30 and 35% and quarters of 23 and
// 27%).
constexpr double kTercile = 0.484, kQuartile = 0.756;

// Each point's windings from its style (once, before its field's first
// stair): two of them, mixed over ±blend of the border nearer.
void chooseWindings(ShapeGrid::Ring& ring, const std::vector<double>& style, bool ridged, const TerraceTuning& tr) {
    const double toS = 1.0 / kStyleSd, perBand = 1.0 / (2.0 * tr.blend);
    const auto u8 = [](int w) { return static_cast<std::uint8_t>(w); };
    ring.longest = 0;
    for (std::size_t k = 0; k < ring.a.size(); ++k) {
        const double x = style[k] * toS;
        std::uint8_t a = 0, b = 0;
        double border = 0.0;
        if (!ridged) {
            // thirds: windingF[0] | [1] | [2]
            if (x < 0.0) a = u8(tr.windingF[0]), b = u8(tr.windingF[1]), border = -kTercile;
            else a = u8(tr.windingF[1]), b = u8(tr.windingF[2]), border = kTercile;
        } else {
            // halves, the upper in quarters: none | windingR[0] | [1]
            if (x < 0.5 * kQuartile) a = ShapeGrid::kNever, b = u8(tr.windingR[0]), border = 0.0;
            else a = u8(tr.windingR[0]), b = u8(tr.windingR[1]), border = kQuartile;
        }
        const double phi = clamp01((x - border) * perBand + 0.5);
        ring.a[k] = phi < 1.0 ? a : ShapeGrid::kNever;
        ring.b[k] = phi > 0.0 ? b : ShapeGrid::kNever;
        ring.ca[k] = 1.0 - phi;
        ring.cb[k] = phi;
        if (ring.a[k] != ShapeGrid::kNever) ring.longest = std::max(ring.longest, static_cast<int>(ring.a[k]));
        if (ring.b[k] != ShapeGrid::kNever) ring.longest = std::max(ring.longest, static_cast<int>(ring.b[k]));
    }
    ring.chosen = true;
}
// A pending octave's stairs for the points whose windings it has reached
// (`exact`: those at its count; else, at the pass's end, any not yet
// settled), added to `out` (F or R): weight × c × (stair(Σ) − Σ).
void settle(ShapeGrid::Ring& ring, std::size_t slot, bool exact, double* __restrict out, std::size_t n, const TerraceTuning& tr) {
    const ShapeGrid::Ring::Pending p = ring.pending[slot];
    const double riser = tr.riser, perRiser = 1.0 / riser;
    const double* __restrict sum = ring.sum[slot].data();
    const double* __restrict weight = ring.weight[slot].data();
    const std::uint8_t* __restrict a = ring.a.data();
    const std::uint8_t* __restrict b = ring.b.data();
    const int count = p.count;
    for (std::size_t k = 0; k < n; ++k) {
        if (weight[k] == 0.0) continue;
        const bool atA = a[k] != ShapeGrid::kNever && (exact ? a[k] == count : a[k] > count);
        const bool atB = b[k] != ShapeGrid::kNever && (exact ? b[k] == count : b[k] > count);
        if (!atA && !atB) continue;
        const double c = (atA ? ring.ca[k] : 0.0) + (atB ? ring.cb[k] : 0.0);
        out[k] += weight[k] * c * (quantise(sum[k], p.step, p.perStep, riser, perRiser, 1.0) - sum[k]);
    }
}
// An octave's contributions into the sums of its field's pending octaves,
// each settling the points whose windings it reaches.
void addToPending(ShapeGrid::Ring& ring, const double* __restrict v, double* out, std::size_t n, const TerraceTuning& tr) {
    for (int p = 0; p < ring.count; ++p) {
        const std::size_t slot = static_cast<std::size_t>(ring.slot(p));
        double* __restrict sum = ring.sum[slot].data();
        for (std::size_t k = 0; k < n; ++k) sum[k] += v[k];
        ++ring.pending[slot].count;
        settle(ring, slot, true, out, n, tr);
    }
    // The oldest freed once every point has settled it.
    while (ring.count > 0 && ring.pending[static_cast<std::size_t>(ring.head)].count >= ring.longest) {
        ring.head = (ring.head + 1) % ShapeGrid::kSlots;
        --ring.count;
    }
}
// A new pending octave at the ring's tail (its sum and weights to fill).
std::size_t pushPending(ShapeGrid::Ring& ring, double step) {
    const std::size_t slot = static_cast<std::size_t>(ring.slot(ring.count++));
    ring.pending[slot] = {step, 1.0 / step, 0};
    return slot;
}
// After a new octave's sum and weights are in: the points that wind by 0.
void settleNew(ShapeGrid::Ring& ring, std::size_t slot, double* out, std::size_t n, const TerraceTuning& tr) {
    settle(ring, slot, true, out, n, tr);
    if (ring.longest == 0) {
        ring.head = (ring.head + 1) % ShapeGrid::kSlots;
        --ring.count;
    }
}

}  // namespace

void finish(ShapeGrid& g) {
    const TerraceTuning& tr = table().terraces;
    for (auto [ring, out] : {std::pair{&g.ringF, g.f.data()}, std::pair{&g.ringR, g.r.data()}}) {
        for (int p = 0; p < ring->count; ++p) settle(*ring, static_cast<std::size_t>(ring->slot(p)), false, out, g.size, tr);
        ring->count = 0;
    }
}

void shape(const Step& s, std::span<const double> noise, ShapeGrid& g) {
    const Table& t = table();
    const TerraceTuning& tr = t.terraces;
    const std::size_t n = noise.size();
    FATAL_UNLESS(n == g.size, "an octave for a grid of another size");
    const double amp = s.amplitude;
    double* __restrict c = g.c.data();
    const double* __restrict nv = noise.data();
    switch (s.field) {
        case Field::Terraces: {
            const double decay = tr.decay;
            for (std::size_t k = 0; k < n; ++k) c[k] = decay * c[k] + nv[k];
            return;
        }
        case Field::LandStyle:
        case Field::RidgeStyle: {
            double* __restrict style = (s.field == Field::LandStyle ? g.styleF : g.styleR).data();
            for (std::size_t k = 0; k < n; ++k) style[k] += amp * nv[k];
            return;
        }
        case Field::Erosion: {
            double* __restrict e = g.e.data();
            const double decay = t.erosionTuning.decay;
            for (std::size_t k = 0; k < n; ++k) e[k] = decay * e[k] + nv[k];
            return;
        }
        case Field::Landmass: {
            double* __restrict f = g.f.data();
            const double* __restrict e = g.e.data();
            // Erosion's factor, floor + (max − floor) × smoothstep(E × scale + shift).
            const double floor = s.floor, range = s.max - s.floor;
            const double eScale = s.sigmaE > 0.0 ? 1.0 / (s.sigmaE * t.erosionTuning.spread) : 0.0;
            const double eShift = 0.5 - t.erosionTuning.at / t.erosionTuning.spread;
            const auto factor = [&](std::size_t k) { return floor + range * smoothClamped(e[k] * eScale + eShift); };
            // The octave in full, and into the sums of the terraced octaves
            // still pending (their cliff lines' contours).
            double* __restrict v = g.v.data();
            for (std::size_t k = 0; k < n; ++k) v[k] = amp * nv[k];
            addToPending(g.ringF, v, f, n, tr);
            if (!s.terraced || s.sigma <= 0.0) {
                for (std::size_t k = 0; k < n; ++k) f[k] += factor(k) * v[k];
            } else {
                if (!g.ringF.chosen) chooseWindings(g.ringF, g.styleF, false, tr);
                // This octave pending: its own contribution starts the sum,
                // its weight erosion's factor × C's mix.
                const std::size_t slot = pushPending(g.ringF, tr.k * amp);
                double* __restrict sum = g.ringF.sum[slot].data();
                double* __restrict weight = g.ringF.weight[slot].data();
                // smoothstep((C/σ − atF) / spreadF + 1/2) = smoothstep(C × scale + shift)
                const double scale = 1.0 / (s.sigma * tr.spreadF), shift = 0.5 - tr.atF / tr.spreadF;
                for (std::size_t k = 0; k < n; ++k) {
                    const double fac = factor(k);
                    f[k] += fac * v[k];
                    sum[k] = v[k];
                    weight[k] = fac * smoothClamped(c[k] * scale + shift);
                }
                settleNew(g.ringF, slot, f, n, tr);
            }
            break;
        }
        case Field::Mountains: {
            double* __restrict r = g.r.data();
            double* __restrict w = g.w.data();
            double* __restrict prev = g.prev.data();
            const double strength = t.mountains.strength;
            // lerp(1, 1 − |n| above, strength), none on the first octave
            if (!s.firstR)
                for (std::size_t k = 0; k < n; ++k) w[k] *= 1.0 - prev[k] * strength;
            // The octave's (weighted) contributions, in full, and into the
            // sums of R's pending terraced octaves (winding, as F's).
            double* __restrict v = g.v.data();
            for (std::size_t k = 0; k < n; ++k) {
                const double a = nv[k] < 0.0 ? -nv[k] : nv[k];
                v[k] = amp * w[k] * (1.0 - 2.0 * a);
                r[k] += v[k];
                prev[k] = a;
            }
            addToPending(g.ringR, v, r, n, tr);
            if (s.terraced && s.sigma > 0.0) {
                if (!g.ringR.chosen) chooseWindings(g.ringR, g.styleR, true, tr);
                // This octave pending, weighted by C's mix for R:
                // tri(kTriangle × C/σ), then smoothstep((tri − atR) / spreadR + 1/2).
                const std::size_t slot = pushPending(g.ringR, tr.k * amp);
                double* __restrict sum = g.ringR.sum[slot].data();
                double* __restrict weight = g.ringR.weight[slot].data();
                const double toX = kTriangle / s.sigma;
                const double perSpread = 1.0 / tr.spreadR, shift = 0.5 - tr.atR / tr.spreadR;
                for (std::size_t k = 0; k < n; ++k) {
                    const double x = c[k] * toX;
                    const double d = 2.0 * (x - fastFloor(x)) - 1.0;
                    const double tri = 1.0 - (d < 0.0 ? -d : d);
                    sum[k] = v[k];
                    weight[k] = smoothClamped(tri * perSpread + shift);
                }
                settleNew(g.ringR, slot, r, n, tr);
            }
            return;
        }
        default: return;
    }
    // Landmass's first `lift` octaves go into M too:
    // added to it once they are all in.
    if (s.lifts)
        for (std::size_t k = 0; k < n; ++k) {
            g.r[k] += g.f[k];
            g.l[k] = g.f[k];
        }
}

double totalAmplitude(Field f) { return table().total[fieldId(f)]; }

float ridgedWeighting(Field f) { return ridgedField(f) ? static_cast<float>(table().mountains.strength) : 0.0f; }

double bias(double d, const BiasProfile& p) {
    FATAL_UNLESS(d > 0.0, "the bias above the surface, where nothing is solid");
    if (d < p.crustDepth) return p.crust;
    if (d < p.fallDepth) return lerp(p.crust, p.deepFloor, (d - p.crustDepth) / (p.fallDepth - p.crustDepth));
    return p.deepFloor;
}

double safeDepth(const BiasProfile& p) {
    if (p.crust <= kCavesBound) return 0.0;
    if (p.deepFloor > kCavesBound) return p.fallDepth;
    return p.crustDepth + (p.crust - kCavesBound) / (p.crust - p.deepFloor) * (p.fallDepth - p.crustDepth);
}

ColumnSoil columnSoil(double surface, double slopeX, double slopeY, double stoneLine) {
    const SoilTuning& t = soilTuning();
    const double tan2 = slopeX * slopeX + slopeY * slopeY;
    const double degrees = std::atan(std::sqrt(tan2)) * (180.0 / std::numbers::pi);
    auto smooth = [](double a, double b, double x) {
        const double u = std::clamp((x - a) / (b - a), 0.0, 1.0);
        return u * u * (3.0 - 2.0 * u);
    };
    const double line = t.stoneLine + t.stoneLineNoise * stoneLine;
    const double elevation = 1.0 - smooth(line - 0.5 * t.stoneLineBlend, line + 0.5 * t.stoneLineBlend, surface);
    ColumnSoil c;
    c.cos = 1.0 / std::sqrt(1.0 + tan2);
    double bare = 0.0;  // the slope past which no layer is left: "steep" is bare by slope
    for (int l = 0; l < kSoilLayers; ++l) {
        const LayerTuning& lt = t.layers[static_cast<std::size_t>(l)];
        const double th = lt.thickness * (1.0 - smooth(lt.slopeStart, lt.slopeEnd, degrees)) * elevation;
        c.layers[static_cast<std::size_t>(l)] = th < 0.5 ? 0.0 : th;  // under half a unit: absent
        c.depth += c.layers[static_cast<std::size_t>(l)];
        if (lt.thickness > 0.0) bare = std::max(bare, lt.slopeEnd);
    }
    c.steep = degrees > bare;
    return c;
}

WorldgenMaterial soilLayer(double d, const ColumnSoil& c, bool land, double face, double scale, bool top) {
    if (!land) return d < kSoilDepth * scale ? kGravel : kStone;
    if (c.depth <= 0.0 || d >= c.depth * scale || face < d) return kStone;  // bare, below the layers, or nearer a face than the top
    const double soil = c.layers[0] * scale, subsoil = soil + c.layers[1] * scale;
    if (d < soil) return top ? kGrass : kDirt;  // grass on the soil's top cell
    return d < subsoil ? kSubsoil : kGravel;
}

WorldgenMaterial material(double z, bool solid, double top, double crustDepth) {
    if (!solid) return z < kSeaLevel && z >= top - crustDepth ? kWater : kWorldgenAir;
    const double depth = top - z;  // below the column's top face
    if (top > kSeaLevel) return depth < 1.0 ? kGrass : depth < kSoilDepth ? kDirt : kStone;
    return depth < kSoilDepth ? kGravel : kStone;
}

WorldgenMaterial waterBand(double depth) {
    int b = 0;
    while (b < 4 && depth >= kWaterBandDepths[b]) ++b;
    return kWaterBands[b];
}

const WorldgenPalette& palette() {
    static constexpr WorldgenPaletteEntry kEntries[] = {
        {kGrass, "grass", "01M8F3N34M3986D3R50903C7NN"},
        {kDirt, "dirt", "01M8F3N34KP3V5GR6YZN05KRG3"},
        {kStone, "stone", "01M8F3N34NT0J4AT96PQW8A0GH"},
        {kGravel, "gravel", "01MB1CAC9ZNBRC2BXJDPFEMADW"},  // gravel_grey (v0.2.42 g1; gravel_mixed before)
        {kWater, "water", "01M93FNT8TTJRN7HX5FPV4HERK"},  // static_water (v0.2.14 step f), until fluids
        // Coarse water by depth band (opaque_water_1 to _5), shallowest first.
        {kWaterBands[0], "water, under 2 deep", "01M93KW0Q3GEX4H4PTD87K40Y2"},
        {kWaterBands[1], "water, 2 to 6 deep", "01M93KW0Q3GEX4H4PTD87K40Y3"},
        {kWaterBands[2], "water, 6 to 14 deep", "01M93KW0Q4H5JA8VPFN70Y213M"},
        {kWaterBands[3], "water, 14 to 30 deep", "01M93KW0Q4H5JA8VPFN70Y213N"},
        {kWaterBands[4], "water, 30 or more deep", "01M93KW0Q4H5JA8VPFN70Y213P"},
        {kSubsoil, "subsoil", "01MB17P04CDNCHWQ02EMAM0ZP5"},  // subsoil_clay (v0.2.42 c)
        // v0.2.43: the rock superclasses' stones and gravels, and the sea's gravel.
        {kStones[1], "stone, white", "01MB1BGRM8FSVA59T5WDGEG4WM"},
        {kStones[2], "stone, cream", "01MB1BGRMX020M0P698MB4K5KZ"},
        {kStones[3], "stone, tan", "01MB1BGRNG5QE26T2VQP4KEZAD"},
        {kStones[4], "stone, red", "01MB1BGRP6NVJBTW1GBCZSV2GB"},
        {kStones[5], "stone, charcoal", "01MB1BGRPXAXPE5EJGW43MWVZH"},
        {kStones[6], "stone, olive", "01MB1BGRQJMS5SPB5XSVRY4YNR"},
        {kStones[7], "stone, rose", "01MB1BGRR4R0XM4TZKQFD4HNZG"},
        {kGravels[1], "gravel, white", "01MB1CAC7E409G4BQJYB985NCJ"},
        {kGravels[2], "gravel, cream", "01MB1CAC82V62ESR2AYXM50SMV"},
        {kGravels[3], "gravel, tan", "01MB1CAC8QSW9AHA5YR3FGWFXY"},
        {kGravels[4], "gravel, red", "01MB1CAC98GAAR7DN5Z6BSS6N4"},
        {kGravels[5], "gravel, charcoal", "01MB1CACAMZ05HYFD43ZPRJYTA"},
        {kGravels[6], "gravel, olive", "01MB1CACBA2MEXBFR8TSHQ4B2D"},
        {kGravels[7], "gravel, rose", "01MB1CCRT50AK8QJCYZ3WFVK67"},
        {kGravelMixed, "gravel, mixed", "01M8F3N34M3986D3R50903C7NP"},
        // v0.2.44 c: the specific rocks, in Member's order (memberStone).
        {memberStone(Member::Shale), "shale", "01MB7GDT446R01SEWNXGXFNSXG"},
        {memberStone(Member::Chalk), "chalk", "01MB7GDT446R01SEWNXGXFNSXN"},
        {memberStone(Member::Limestone), "limestone", "01MB7GDT446R01SEWNXGXFNSXS"},
        {memberStone(Member::Dolostone), "dolostone", "01MB7GDT446R01SEWNXGXFNSXT"},
        {memberStone(Member::Sandstone), "sandstone", "01MB7GDT455XE0WJRS71C5PKHQ"},
        {memberStone(Member::Arkose), "arkose", "01MB7GDT455XE0WJRS71C5PKHR"},
        {memberStone(Member::Conglomerate), "conglomerate", "01MB7GDT455XE0WJRS71C5PKHS"},
        {memberStone(Member::Siltstone), "siltstone", "01MB7GDT455XE0WJRS71C5PKHT"},
        {memberStone(Member::RedSandstone), "red sandstone", "01MB7GDT455XE0WJRS71C5PKHV"},
        {memberStone(Member::RedMudstone), "red mudstone", "01MB7GDT455XE0WJRS71C5PKHW"},
        {memberStone(Member::Andesite), "andesite", "01MB7GDT446R01SEWNXGXFNSXF"},
        {memberStone(Member::Pumice), "pumice", "01MB7GDT446R01SEWNXGXFNSXR"},
        {memberStone(Member::Tuff), "tuff", "01MB7GDT455XE0WJRS71C5PKHN"},
        {memberStone(Member::Rhyolite), "rhyolite", "01MB7GDT455XE0WJRS71C5PKHX"},
        {memberStone(Member::Basalt), "basalt", "01MB7GDT455XE0WJRS71C5PKJ0"},
        {memberStone(Member::Obsidian), "obsidian", "01MB7GDT455XE0WJRS71C5PKJ1"},
        {memberStone(Member::Trachyte), "trachyte", "01MB7GDT455XE0WJRS71C5PKJB"},
        {memberStone(Member::Granite), "granite", "01MB7GDT446R01SEWNXGXFNSXC"},
        {memberStone(Member::Granodiorite), "granodiorite", "01MB7GDT446R01SEWNXGXFNSXD"},
        {memberStone(Member::Diorite), "diorite", "01MB7GDT446R01SEWNXGXFNSXE"},
        {memberStone(Member::Slate), "slate", "01MB7GDT446R01SEWNXGXFNSXH"},
        {memberStone(Member::Phyllite), "phyllite", "01MB7GDT446R01SEWNXGXFNSXJ"},
        {memberStone(Member::Schist), "schist", "01MB7GDT446R01SEWNXGXFNSXK"},
        {memberStone(Member::Gneiss), "gneiss", "01MB7GDT446R01SEWNXGXFNSXM"},
        {memberStone(Member::Marble), "marble", "01MB7GDT446R01SEWNXGXFNSXP"},
        {memberStone(Member::Quartzite), "quartzite", "01MB7GDT446R01SEWNXGXFNSXQ"},
        {memberStone(Member::Gabbro), "gabbro", "01MB7GDT455XE0WJRS71C5PKHY"},
        {memberStone(Member::Amphibolite), "amphibolite", "01MB7GDT455XE0WJRS71C5PKHZ"},
        {memberStone(Member::Serpentinite), "serpentinite", "01MB7GDT455XE0WJRS71C5PKJ4"},
        {memberStone(Member::Peridotite), "peridotite", "01MB7GDT455XE0WJRS71C5PKJ5"},
        {memberStone(Member::Greenstone), "greenstone", "01MB7GDT455XE0WJRS71C5PKJ6"},
        {memberStone(Member::Soapstone), "soapstone", "01MB7GDT455XE0WJRS71C5PKJ7"},
        {memberStone(Member::PinkGranite), "pink granite", "01MB7GDT455XE0WJRS71C5PKJ8"},
        {memberStone(Member::OrangeGranite), "orange granite", "01MB7GDT455XE0WJRS71C5PKJ9"},
        {memberStone(Member::Syenite), "syenite", "01MB7GDT455XE0WJRS71C5PKJA"},
    };
    static constexpr WorldgenPalette kPalette{kEntries};
    return kPalette;
}

}  // namespace cartographer::terra
