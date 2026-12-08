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

constexpr std::uint32_t kLandmass = terra::fieldId(Field::Landmass), kCaves = terra::fieldId(Field::Caves);

// The bias's least and greatest values over depths (d0, d1], both > 0: at
// the ends and at every breakpoint between (it is piecewise linear; just
// below the surface it is the crust's).
std::pair<double, double> biasRange(double d0, double d1, const terra::BiasProfile& p) {
    const double a = d0 > 0.0 ? terra::bias(d0, p) : p.crust;
    double lo = std::min(a, terra::bias(d1, p)), hi = std::max(a, terra::bias(d1, p));
    for (double b : {p.crustDepth, p.fallDepth})
        if (b > d0 && b < d1) {
            lo = std::min(lo, terra::bias(b, p));
            hi = std::max(hi, terra::bias(b, p));
        }
    return {lo, hi};
}

const Grid& required(const TerrainInputs& in, std::uint32_t id) {
    const Grid* g = in.field(id);
    FATAL_UNLESS(g != nullptr, "terrain from a node without a field it needs");
    return *g;
}

// How far `surface` at full detail may be from the node's samples anywhere
// in its footprint: the octaves its spacing omits, and the sampled ones'
// change to any point within half a diagonal of a sample.
double surfaceMargin(std::int64_t spacing) {
    return terra::omittedAmplitude(Field::Landmass, spacing) +
           terra::betweenSamples(Field::Landmass, spacing, 0.5 * std::sqrt(2.0) * static_cast<double>(spacing));
}
// The same for a node, local where its `ranges` values are known.
double surfaceMargin(const TerrainInputs& in, std::int64_t spacing) {
    if (std::isnan(in.rangesLo)) return surfaceMargin(spacing);
    return terra::localSurfaceMargin(spacing, 0.5 * std::sqrt(2.0) * static_cast<double>(spacing), in.rangesLo, in.rangesHi);
}

// The same for the 3D noise, within half a cube's diagonal.
double cavesMargin(std::int64_t spacing) {
    return terra::omittedAmplitude(Field::Caves, spacing) +
           terra::betweenSamples(Field::Caves, spacing, 0.5 * std::sqrt(3.0) * static_cast<double>(spacing));
}

std::int64_t spacingOf(int log2) { return log2 == kRootLog2 ? kRoot2DSpacing : (std::int64_t{1} << log2) / kGridSamples; }

// `surface` per column of a node's 2D grid.
struct Columns {
    int n0 = 0, n1 = 0;
    std::vector<double> surface;
    double at(int i, int j) const { return surface[static_cast<std::size_t>(i + n0 * j)]; }
};

Columns columns(const TerrainInputs& in) {
    const Grid& g = required(in, kLandmass);
    Columns c;
    c.n0 = g.size()[0];
    c.n1 = g.size()[1];
    c.surface.resize(static_cast<std::size_t>(c.n0 * c.n1));
    for (int j = 0; j < c.n1; ++j)
        for (int i = 0; i < c.n0; ++i) c.surface[static_cast<std::size_t>(i + c.n0 * j)] = surfaceAt(in, i, j);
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

std::uint64_t worldgenDigestTerm(const WorldgenMaterial& m) {
    return reduceMod(mix64(std::uint64_t{m.value} + 0x5745u));  // offset: air's term isn't mix64(0)
}

double surfaceAt(const TerrainInputs& in, int i, int j) { return terra::surface(required(in, kLandmass).at(i, j)); }

double densityAt(const TerrainInputs& in, int i, int j, int k) {
    const Grid& caves = required(in, kCaves);
    const double d = surfaceAt(in, i, j) - static_cast<double>(caves.position(i, j, k)[2]);
    if (d <= 0.0) return -terra::biasProfile().crust;  // above the surface: air, the caves field not sampled
    return terra::bias(d) + static_cast<double>(caves.at(i, j, k));
}

double surfaceStillToCome(int log2) { return terra::omittedAmplitude(Field::Landmass, spacingOf(log2)); }

SurfaceBounds surfaceBounds(const TerrainInputs& in) {
    const Columns c = columns(in);
    const auto [lo, hi] = std::minmax_element(c.surface.begin(), c.surface.end());
    const double margin = surfaceMargin(in, required(in, kLandmass).spacing());
    return {*lo - margin, *hi + margin};
}

Certainty classify(const TerrainInputs& in) {
    FATAL_UNLESS(in.box.kind == NodeKind::Cube, "classifying a column node");
    const Columns c = columns(in);
    const Grid& caves = required(in, kCaves);
    const auto [sl, sh] = std::minmax_element(c.surface.begin(), c.surface.end());
    const std::int64_t spacing = caves.spacing();
    const double sMargin = surfaceMargin(in, spacing), cMargin = cavesMargin(spacing);
    const double half = 0.5 * static_cast<double>(spacing);  // a cell's z is within half a spacing of a sample's
    const terra::BiasProfile& p = terra::biasProfile();
    const double cavesBound = terra::totalAmplitude(Field::Caves);  // |caves| never exceeds it
    bool air = true, solid = true;
    const auto& n = caves.size();
    for (int k = 0; k < n[2] && (air || solid); ++k) {
        const double z = static_cast<double>(caves.position(0, 0, k)[2]);
        for (int j = 0; j < n[1] && (air || solid); ++j)
            for (int i = 0; i < n[0]; ++i) {
                const double s = c.at(i, j);
                // Depths the sample's cells may have at full detail. Above the
                // surface nothing is solid; below it bias + caves decides, the
                // caves field known within its margin where it was sampled
                // (below the sampled surface), else only within its bound.
                const double d0 = s - sMargin - z - half, d1 = s + sMargin - z + half;
                if (d0 <= 0.0) solid = false;
                if (d1 <= 0.0) continue;
                const auto [bl, bh] = biasRange(d0, d1, p);
                const bool sampled = z < s;
                const double v = sampled ? static_cast<double>(caves.at(i, j, k)) : 0.0;
                const double vHi = sampled ? std::min(v + cMargin, cavesBound) : cavesBound;
                const double vLo = sampled ? std::max(v - cMargin, -cavesBound) : -cavesBound;
                if (bh + vHi > terra::kDensityThreshold) air = false;
                if (bl + vLo <= terra::kDensityThreshold) solid = false;
            }
    }
    // Solid only at chunk size (owner, 2026-12-05): a larger node passes
    // only if every sample clears the deep floor by its wider caves margin
    // (+0.05 at 128), which none of 768 tried did; Mixed instead, it is
    // split like any other, and nothing larger than a chunk is ever
    // certain solid (Terrain::reveal needs no plan to split one).
    if (solid && in.box.log2Size == kChunkLog2) return Certainty::Solid;
    if (!air) return Certainty::Mixed;
    const std::int64_t size = std::int64_t{1} << in.box.log2Size;
    const double z0 = static_cast<double>(in.box.min.z), z1 = static_cast<double>(in.box.min.z + size);
    if (z0 >= terra::kSeaLevel) return Certainty::Air;
    if (z1 <= terra::kSeaLevel && z0 >= *sh + sMargin) return Certainty::Water;  // open sea above the floor
    // A cavern under the surface, dry where below sea level: deeper than the
    // crust (owner, 2026-12-05: water reaches that far below the surface).
    if (z1 <= *sl - sMargin && std::min(z1, terra::kSeaLevel) <= *sl - sMargin - p.crustDepth) return Certainty::Air;
    return Certainty::Mixed;
}

ColumnTop columnTop(const TerrainInputs& in) {
    const Grid& g = required(in, kLandmass);
    const double s = static_cast<double>(g.spacing());
    std::vector<float> top, unrounded;
    std::vector<WorldgenMaterial> material, beneath;
    for (int j = 0; j < g.size()[1]; ++j)
        for (int i = 0; i < g.size()[0]; ++i) {
            // Land or sea by the surface itself, so a plain lower than half a
            // coarse block is still land and a shallow sea still sea. Land:
            // the top face at the node's block size. Sea: the water's top at
            // sea level (opaque in the 2D, so no floor under it).
            const double surface = surfaceAt(in, i, j);
            if (surface < terra::kSeaLevel) {
                const WorldgenMaterial band = terra::waterBand(terra::kSeaLevel - surface);
                top.push_back(static_cast<float>(terra::kSeaLevel));
                unrounded.push_back(static_cast<float>(terra::kSeaLevel));
                material.push_back(band);
                beneath.push_back(band);
                continue;
            }
            const double t = s * std::floor(surface / s + 0.5);
            top.push_back(static_cast<float>(t));
            unrounded.push_back(static_cast<float>(surface));
            material.push_back(terra::material(surface - 0.5, true, surface, 0.0));
            beneath.push_back(terra::material(t - s - 0.5, true, t, 0.0));  // the cell under the top cell's top point
        }
    return {Grid(g.origin(), g.spacing(), g.size(), std::move(top)), std::move(material), std::move(beneath),
            std::move(unrounded)};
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
            const terra::BiasProfile& p = terra::biasProfile();
            for (int k = 0; k < n[2]; ++k) {
                const double d = surface - static_cast<double>(caves.position(si, sj, k)[2]);
                // The caves field is read only below the surface, where it was sampled.
                solid[static_cast<std::size_t>(k)] = d > 0.0 && terra::solidAt(d, static_cast<double>(caves.at(si, sj, k)), p);
            }
            // Each cell's material from what is known at the cell: its
            // solidity and its depth below the column's `surface` (owner,
            // 2026-12-04: generation stays local, no search of the column for
            // its topmost solid cell; grass where a cave cuts just under the
            // surface is lost and its depth may vary, accepted). The same at
            // every cell size, so coarse Bricks follow the same rule; the
            // cell's topmost point decides (render/terrain: a coarse block's
            // material is its topmost visible cell's).
            // A coarse Brick's water shows its depth straight down by band
            // (v0.2.14 step f: drawn opaque); a chunk's is plain water.
            const WorldgenMaterial water = in.box.log2Size > kChunkLog2 ? terra::waterBand(terra::kSeaLevel - surface) : terra::kWater;
            for (int k = 0; k < kChunkSize; ++k) {
                const int sk = k + kApronSamples;
                const double zMin = static_cast<double>(caves.position(si, sj, sk)[2]);
                const WorldgenMaterial m =
                    terra::material(zMin + s - 0.5, solid[static_cast<std::size_t>(sk)] != 0, surface, p.crustDepth);
                cells[brickCellIndex(i, j, k)] = m == terra::kWater ? water : m;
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
