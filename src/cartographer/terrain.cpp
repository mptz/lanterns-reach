// Terra's terrain from composed fields (terrain.h).

#include "cartographer/terrain.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "cartographer/terra_toy.h"
#include "digest.h"
#include "fatal.h"
#include "hash.h"

namespace cartographer {

namespace {

using terra::Field;

constexpr std::uint32_t kLandmass = terra::fieldId(Field::Landmass), kUplift = terra::fieldId(Field::Uplift),
                        kErosion = terra::fieldId(Field::Erosion), kDetail = terra::fieldId(Field::Detail),
                        kCaves = terra::fieldId(Field::Caves), kOverhang = terra::fieldId(Field::Overhang);

// Bounds between samples: the cubic kernel can overshoot its samples, so
// certainty adds this share of the samples' spread (a placeholder margin,
// checked by acceptance 5, not proven).
constexpr double kOvershootMargin = 0.125;

// Catmull–Rom weights at t in [0, 1).
std::array<double, 4> catmullRom(double t) {
    const double t2 = t * t, t3 = t2 * t;
    return {(-t3 + 2.0 * t2 - t) / 2.0, (3.0 * t3 - 5.0 * t2 + 2.0) / 2.0, (-3.0 * t3 + 4.0 * t2 + t) / 2.0,
            (t3 - t2) / 2.0};
}

// The bias's least and greatest values over depths [d0, d1]: at the ends and
// at every breakpoint between (it is piecewise linear).
std::pair<double, double> biasRange(double d0, double d1, const terra::BiasProfile& p) {
    double lo = std::min(terra::bias(d0, p), terra::bias(d1, p)), hi = std::max(terra::bias(d0, p), terra::bias(d1, p));
    for (double b : {-p.ramp, 0.0, 1.0, p.crustDepth, p.fallDepth})
        if (b > d0 && b < d1) {
            lo = std::min(lo, terra::bias(b, p));
            hi = std::max(hi, terra::bias(b, p));
        }
    return {lo, hi};
}

// How far `surface` may still move below a node of size 2^log2: the detail
// octaves to come, and the coarse fields' through their slopes.
double surfaceRemaining(int log2) {
    return terra::remainingAmplitude(Field::Detail, log2) +
           terra::kBaseSlopeLandmass * terra::remainingAmplitude(Field::Landmass, log2) +
           terra::kBaseSlopeUplift * terra::remainingAmplitude(Field::Uplift, log2) +
           terra::kBaseSlopeErosion * terra::remainingAmplitude(Field::Erosion, log2);
}

const Grid& required(const TerrainInputs& in, std::uint32_t id) {
    const Grid* g = in.field(id);
    FATAL_UNLESS(g != nullptr, "terrain from a node without a field it needs");
    return *g;
}

// Per column of a node's 2D grids: `surface` and its bias profile.
struct Columns {
    int n0 = 0, n1 = 0;
    std::vector<double> surface;
    std::vector<terra::BiasProfile> profile;
    double at(int i, int j) const { return surface[static_cast<std::size_t>(i + n0 * j)]; }
    const terra::BiasProfile& prof(int i, int j) const { return profile[static_cast<std::size_t>(i + n0 * j)]; }
};

Columns columns(const TerrainInputs& in) {
    const Grid& g = required(in, kLandmass);
    Columns c;
    c.n0 = g.size()[0];
    c.n1 = g.size()[1];
    c.surface.resize(static_cast<std::size_t>(c.n0 * c.n1));
    c.profile.resize(c.surface.size());
    for (int j = 0; j < c.n1; ++j)
        for (int i = 0; i < c.n0; ++i) {
            const auto s = static_cast<std::size_t>(i + c.n0 * j);
            c.surface[s] = surfaceAt(in, i, j);
            c.profile[s] = terra::biasProfile(overhangShareAt(in, i, j));
        }
    return c;
}

}  // namespace

const char* certaintyName(Certainty c) {
    switch (c) {
        case Certainty::Mixed: return "mixed";
        case Certainty::Air: return "air";
        case Certainty::Water: return "water";
        case Certainty::Solid: return "solid";
    }
    return "?";
}

const Grid* TerrainInputs::field(std::uint32_t id) const {
    for (const FieldGrid& f : fields)
        if (f.field == id) return &f.grid;
    return nullptr;
}

double weirdnessAt(const Grid& w, const glm::dvec3& p) {
    const double s = static_cast<double>(w.spacing());
    double u[3];
    int base[3];
    std::array<double, 4> wt[3];
    for (int a = 0; a < 3; ++a) {
        u[a] = (p[a] - static_cast<double>(w.origin()[static_cast<std::size_t>(a)])) / s;
        const double f = std::floor(u[a]);
        base[a] = static_cast<int>(f) - 1;
        wt[a] = catmullRom(u[a] - f);
        // Clamped to the grid (points past Terra's 3D extent read its edge).
        base[a] = std::clamp(base[a], 0, w.size()[static_cast<std::size_t>(a)] - 4);
    }
    double sz = 0.0;
    for (int k = 0; k < 4; ++k) {
        double sy = 0.0;
        for (int j = 0; j < 4; ++j) {
            double sx = 0.0;
            for (int i = 0; i < 4; ++i)
                sx += wt[0][static_cast<std::size_t>(i)] * static_cast<double>(w.at(base[0] + i, base[1] + j, base[2] + k));
            sy += wt[1][static_cast<std::size_t>(j)] * sx;
        }
        sz += wt[2][static_cast<std::size_t>(k)] * sy;
    }
    return sz;
}

std::uint64_t worldgenDigestTerm(const WorldgenMaterial& m) {
    return reduceMod(mix64(std::uint64_t{m.value} + 0x5745u));  // offset: air's term isn't mix64(0)
}

double surfaceAt(const TerrainInputs& in, int i, int j) {
    return terra::surface(required(in, kLandmass).at(i, j), required(in, kUplift).at(i, j),
                          required(in, kErosion).at(i, j), required(in, kDetail).at(i, j));
}

double overhangShareAt(const TerrainInputs& in, int i, int j) {
    return terra::overhangShare(static_cast<double>(required(in, kOverhang).at(i, j)));
}

double densityAt(const TerrainInputs& in, int i, int j, int k) {
    const Grid& caves = required(in, kCaves);
    const double z = static_cast<double>(caves.position(i, j, k)[2]);
    const double s = surfaceAt(in, i, j);
    return terra::bias(s - z, terra::biasProfile(overhangShareAt(in, i, j))) + static_cast<double>(caves.at(i, j, k));
}

SurfaceBounds surfaceBounds(const TerrainInputs& in) {
    const Columns c = columns(in);
    const auto [lo, hi] = std::minmax_element(c.surface.begin(), c.surface.end());
    const double margin = surfaceRemaining(in.box.log2Size) + kOvershootMargin * (*hi - *lo);
    double ramp = 0.0;
    for (const auto& p : c.profile) ramp = std::max(ramp, p.ramp);
    return {*lo - margin, *hi + margin, ramp};
}

Certainty classify(const TerrainInputs& in) {
    FATAL_UNLESS(in.box.kind == NodeKind::Cube, "classifying a column node");
    const Columns c = columns(in);
    const Grid& caves = required(in, kCaves);
    const auto [cl, ch] = std::minmax_element(caves.values().begin(), caves.values().end());
    const auto [sl, sh] = std::minmax_element(c.surface.begin(), c.surface.end());
    const double sMargin = surfaceRemaining(in.box.log2Size) + kOvershootMargin * (*sh - *sl);
    const double cMargin = terra::remainingAmplitude(Field::Caves, in.box.log2Size) +
                           kOvershootMargin * static_cast<double>(*ch - *cl);
    bool air = true, solid = true;
    const auto& n = caves.size();
    for (int k = 0; k < n[2] && (air || solid); ++k) {
        const double z = static_cast<double>(caves.position(0, 0, k)[2]);
        for (int j = 0; j < n[1] && (air || solid); ++j)
            for (int i = 0; i < n[0]; ++i) {
                const double s = c.at(i, j);
                const auto [bl, bh] = biasRange(s - sMargin - z, s + sMargin - z, c.prof(i, j));
                const double v = static_cast<double>(caves.at(i, j, k));
                if (bh + v + cMargin > terra::kDensityThreshold) air = false;
                if (bl + v - cMargin <= terra::kDensityThreshold) solid = false;
            }
    }
    if (solid) return Certainty::Solid;
    if (!air) return Certainty::Mixed;
    const std::int64_t size = std::int64_t{1} << in.box.log2Size;
    const double z0 = static_cast<double>(in.box.min.z), z1 = static_cast<double>(in.box.min.z + size);
    if (z0 >= terra::kSeaLevel) return Certainty::Air;
    if (z1 <= terra::kSeaLevel && z0 >= *sh + sMargin) return Certainty::Water;  // open sea above the floor
    if (z1 <= *sl - sMargin) return Certainty::Air;                               // a cavern under the surface
    return Certainty::Mixed;
}

std::vector<std::int32_t> chunkTops(const TerrainInputs& in) {
    if (in.box.log2Size > kChunkTopsMaxLog2) return {};
    const Grid& g = required(in, kLandmass);
    const Columns c = columns(in);
    const std::int64_t s = g.spacing(), chunk = std::int64_t{1} << kChunkLog2;
    const int n = 1 << (in.box.log2Size - kChunkLog2);
    const double margin = surfaceRemaining(in.box.log2Size);
    std::vector<std::int32_t> out(static_cast<std::size_t>(n * n));
    for (int b = 0; b < n; ++b)
        for (int a = 0; a < n; ++a) {
            // The samples over the chunk column, one beyond each side (the
            // kernel's reach between samples).
            auto range = [&](std::int64_t lo, std::int64_t origin, int size) {
                const int i0 = std::max(0, static_cast<int>((lo - s - origin) / s));
                const int i1 = std::min(size - 1, static_cast<int>((lo + chunk + s - origin + s - 1) / s));
                return std::pair{i0, i1};
            };
            const auto [i0, i1] = range(in.box.min.x + a * chunk, g.origin()[0], g.size()[0]);
            const auto [j0, j1] = range(in.box.min.y + b * chunk, g.origin()[1], g.size()[1]);
            double lo = std::numeric_limits<double>::infinity(), hi = -lo, ramp = 0.0;
            for (int j = j0; j <= j1; ++j)
                for (int i = i0; i <= i1; ++i) {
                    lo = std::min(lo, c.at(i, j));
                    hi = std::max(hi, c.at(i, j));
                    ramp = std::max(ramp, c.prof(i, j).ramp);
                }
            const double top = hi + ramp + margin + kOvershootMargin * (hi - lo);
            out[static_cast<std::size_t>(a + n * b)] = static_cast<std::int32_t>(std::floor(top / static_cast<double>(chunk)));
        }
    return out;
}

ColumnTop columnTop(const TerrainInputs& in) {
    const Grid& g = required(in, kLandmass);
    const double s = static_cast<double>(g.spacing());
    std::vector<float> top, water;
    std::vector<WorldgenMaterial> material, beneath;
    for (int j = 0; j < g.size()[1]; ++j)
        for (int i = 0; i < g.size()[0]; ++i) {
            // The top face at the node's block size; land or sea floor, and
            // the water over it, by the surface itself, so a plain lower than
            // half a coarse block is still land (and a shallow sea still sea).
            const double surface = surfaceAt(in, i, j);
            const double t = s * std::floor(surface / s + 0.5);
            top.push_back(static_cast<float>(t));
            water.push_back(static_cast<float>(surface < terra::kSeaLevel ? std::max(t, terra::kSeaLevel) : t));
            material.push_back(terra::material(surface - 0.5, true, surface));
            beneath.push_back(terra::material(t - s - 0.5, true, t));  // the cell under the top cell's top point
        }
    return {Grid(g.origin(), g.spacing(), g.size(), std::move(top)), Grid(g.origin(), g.spacing(), g.size(), std::move(water)),
            std::move(material), std::move(beneath)};
}

std::unique_ptr<Brick<WorldgenMaterial>> buildBrick(const TerrainInputs& in) {
    const Grid& caves = required(in, kCaves);
    const Columns c = columns(in);
    const auto& n = caves.size();
    FATAL_UNLESS(n[0] == kNodeGridSamples && n[1] == kNodeGridSamples && n[2] == kNodeGridSamples,
                 "a Brick from a grid that isn't a node's");
    const double s = static_cast<double>(caves.spacing());
    std::vector<WorldgenMaterial> cells(kBrickCells);
    std::vector<char> solid(static_cast<std::size_t>(n[2]));
    for (int j = 0; j < kChunkSize; ++j)
        for (int i = 0; i < kChunkSize; ++i) {
            const int si = i + kApronSamples, sj = j + kApronSamples;
            const double surface = c.at(si, sj);
            const terra::BiasProfile& p = c.prof(si, sj);
            for (int k = 0; k < n[2]; ++k) {
                const double z = static_cast<double>(caves.position(si, sj, k)[2]);
                solid[static_cast<std::size_t>(k)] =
                    terra::bias(surface - z, p) + static_cast<double>(caves.at(si, sj, k)) > terra::kDensityThreshold;
            }
            // The column's top: its highest solid sample under air near the
            // surface (shelves above it count; a cave floor far below doesn't),
            // else the surface itself (the column is solid past the grid).
            double top = surface;
            for (int k = n[2] - 2; k >= 0; --k) {
                if (!solid[static_cast<std::size_t>(k)] || solid[static_cast<std::size_t>(k + 1)]) continue;
                const double t = static_cast<double>(caves.position(si, sj, k)[2]) + s;
                if (t >= surface - 2.0 * s - 1.0) top = t;
                break;
            }
            for (int k = 0; k < kChunkSize; ++k) {
                const int sk = k + kApronSamples;
                const double zMin = static_cast<double>(caves.position(si, sj, sk)[2]);
                // The cell's topmost point decides its material (render/terrain).
                cells[brickCellIndex(i, j, k)] = terra::material(zMin + s - 0.5, solid[static_cast<std::size_t>(sk)] != 0, top);
            }
        }
    // The palette in order of first appearance (a handful of materials).
    std::vector<WorldgenMaterial> palette;
    for (const WorldgenMaterial m : cells)
        if (std::find(palette.begin(), palette.end(), m) == palette.end()) palette.push_back(m);
    if (palette.size() == 1) return std::make_unique<UniformBrick<WorldgenMaterial>>(palette[0]);
    unsigned width = 1;
    while (brickIndexLimit(width) < palette.size()) width *= 2;
    auto b = makePaletteBrick<WorldgenMaterial>(width, static_cast<std::uint32_t>(palette.size()));
    for (const WorldgenMaterial m : palette) (void)b->append(m);
    WorldgenMaterial last = palette[0];
    std::uint32_t lastIndex = 0;
    for (std::uint32_t cell = 0; cell < kBrickCells; ++cell) {
        if (cells[cell] != last) {
            last = cells[cell];
            lastIndex = static_cast<std::uint32_t>(std::find(palette.begin(), palette.end(), last) - palette.begin());
        }
        b->setIndex(cell, lastIndex);
    }
    return b;
}

}  // namespace cartographer
