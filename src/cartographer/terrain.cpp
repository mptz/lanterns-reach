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

const Grid& required(const TerrainInputs& in, std::uint32_t id) {
    const Grid* g = in.field(id);
    FATAL_UNLESS(g != nullptr, "terrain from a node without a field it needs");
    return *g;
}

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

const char* contentName(Content c) {
    switch (c) {
        case Content::Mixed: return "mixed";
        case Content::Air: return "air";
        case Content::Water: return "water";
        case Content::Solid: return "solid";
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

SurfaceBounds surfaceBounds(const TerrainInputs& in) {
    // The columns of the node's own cells: its footprint, without the apron
    // and the far edge.
    const Grid& g = required(in, kLandmass);
    const std::int64_t spacing = g.spacing();
    const int cells = static_cast<int>((std::int64_t{1} << in.box.log2Size) / spacing);
    double lo = std::numeric_limits<double>::infinity(), hi = -lo;
    for (int j = 0; j < cells; ++j)
        for (int i = 0; i < cells; ++i) {
            const double s = surfaceAt(in, i + kApronSamples, j + kApronSamples);
            lo = std::min(lo, s);
            hi = std::max(hi, s);
        }
    return {lo, hi, spacing == 1};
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

namespace {

// Each cell's material in turn (column by column, bottom up), to `f(index,
// material)`, until `f` returns false.
template <class F>
void forEachCell(const TerrainInputs& in, F&& f) {
    const Grid& caves = required(in, kCaves);
    const Columns c = columns(in);
    const auto& n = caves.size();
    FATAL_UNLESS(n[0] == kNodeGridSamples && n[1] == kNodeGridSamples && n[2] == kNodeGridSamples,
                 "a Brick from a grid that isn't a node's");
    const double s = static_cast<double>(caves.spacing());
    const terra::BiasProfile& p = terra::biasProfile();
    for (int j = 0; j < kChunkSize; ++j)
        for (int i = 0; i < kChunkSize; ++i) {
            const int si = i + kApronSamples, sj = j + kApronSamples;
            const double surface = c.at(si, sj);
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
                const double d = surface - zMin;
                // The caves field is read only below the surface, where it was sampled.
                const bool solid = d > 0.0 && terra::solidAt(d, static_cast<double>(caves.at(si, sj, sk)), p);
                const WorldgenMaterial m = terra::material(zMin + s - 0.5, solid, surface, p.crustDepth);
                if (!f(brickCellIndex(i, j, k), m == terra::kWater ? water : m)) return;
            }
        }
}

// Which uniform kinds the cells seen so far still allow.
struct Kinds {
    bool air = true, water = true, solid = true;
    void add(WorldgenMaterial m) {
        const bool a = m == kWorldgenAir, w = terra::isWater(m);
        air = air && a;
        water = water && w;
        solid = solid && !a && !w;
    }
    bool any() const { return air || water || solid; }
};

Classification classifyKinds(const NodeBox& box, const Kinds& k) {
    const bool chunk = box.log2Size == kChunkLog2;
    Classification c;
    if (k.air) c.content = Content::Air;
    else if (k.water) c.content = Content::Water;
    // Solid only at chunk size (owner, 2026-12-05): a coarse node's rock
    // stays Mixed, so its faces beside air are drawn.
    else if (chunk && k.solid) c.content = Content::Solid;
    // Exact at chunk size (its cells are the voxels); and air at any size
    // above the declared ceiling (nothing solid above the surface).
    const bool aboveAll = terra::kNothingSolidAboveSurface && static_cast<double>(box.min.z) >= terra::kSurfaceCeiling;
    c.certain = c.content != Content::Mixed && (chunk || (aboveAll && c.content == Content::Air));
    return c;
}

}  // namespace

std::vector<WorldgenMaterial> cellMaterials(const TerrainInputs& in) {
    std::vector<WorldgenMaterial> cells(kBrickCells);
    forEachCell(in, [&](std::size_t at, WorldgenMaterial m) {
        cells[at] = m;
        return true;
    });
    return cells;
}

Classification classify(const TerrainInputs& in) {
    FATAL_UNLESS(in.box.kind == NodeKind::Cube, "classifying a column node");
    Kinds k;
    forEachCell(in, [&](std::size_t, WorldgenMaterial m) {
        k.add(m);
        return k.any();
    });
    return classifyKinds(in.box, k);
}

Classification classify(const TerrainInputs& in, const std::vector<WorldgenMaterial>& cells) {
    FATAL_UNLESS(in.box.kind == NodeKind::Cube, "classifying a column node");
    FATAL_UNLESS(cells.size() == kBrickCells, "classifying from other than a Brick's cells");
    Kinds k;
    for (const WorldgenMaterial m : cells) k.add(m);
    return classifyKinds(in.box, k);
}

std::unique_ptr<Brick<WorldgenMaterial>> buildBrick(const std::vector<WorldgenMaterial>& cells) {
    FATAL_UNLESS(cells.size() == kBrickCells, "a Brick from other than a Brick's cells");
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

ChildGuesses childGuesses(const TerrainInputs& in) {
    FATAL_UNLESS(in.box.kind == NodeKind::Cube && in.box.log2Size > kChunkLog2, "guessing the children of a column node or a chunk");
    // Nothing is solid above the surface (worldgen carves below it; built
    // and floating things come into the octree apart from worldgen), so a
    // cell wholly above its column's surface is air or water by height
    // alone: forEachCell's rule, read from the columns, no cell evaluated.
    static_assert(terra::kNothingSolidAboveSurface, "the guesses read only the surface");
    const Grid& g = required(in, kLandmass);
    const double s = static_cast<double>(g.spacing()), z0 = static_cast<double>(in.box.min.z);
    constexpr int half = kChunkSize / 2;
    ChildGuesses out{};
    for (int c = 0; c < 8; ++c) {
        const int i0 = (c & 1) ? half : 0, j0 = (c & 2) ? half : 0, k0 = (c & 4) ? half : 0;
        double lo = std::numeric_limits<double>::infinity(), hi = -lo;
        for (int j = j0; j < j0 + half; ++j)
            for (int i = i0; i < i0 + half; ++i) {
                const double v = surfaceAt(in, i + kApronSamples, j + kApronSamples);  // a cell column's, as forEachCell reads it
                lo = std::min(lo, v);
                hi = std::max(hi, v);
            }
        const double zLow = z0 + k0 * s, zHigh = zLow + (half - 1) * s;  // the octant's cells' lowest and highest minimum corners
        if (zLow >= hi) {
            // Every cell above the surface: water where its top point is
            // below sea level, else air.
            const double topLow = zLow + s - 0.5, topHigh = zHigh + s - 0.5;
            out[static_cast<std::size_t>(c)] = topLow >= terra::kSeaLevel ? Guess::Air : topHigh < terra::kSeaLevel ? Guess::Water : Guess::Mixed;
        } else if (zHigh + s <= lo) {
            out[static_cast<std::size_t>(c)] = Guess::Buried;  // every cell below the surface: rock, or caves
        } else {
            out[static_cast<std::size_t>(c)] = Guess::Mixed;
        }
    }
    return out;
}

}  // namespace cartographer
