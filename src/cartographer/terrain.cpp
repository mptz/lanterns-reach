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

constexpr std::uint32_t kLandmass = terra::fieldId(Field::Landmass), kCaves = terra::fieldId(Field::Caves),
                        kStoneLine = terra::fieldId(Field::StoneLine);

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

namespace {
// A column's soil (v0.2.42 c: terra::columnSoil from its surface, its slope
// and the stone line there), at sample (i, j) of the node's 2D grids.
terra::ColumnSoil soilAt(const TerrainInputs& in, int i, int j) {
    return terra::columnSoil(surfaceAt(in, i, j), static_cast<double>(required(in, kSurfaceSlopeX).at(i, j)),
                             static_cast<double>(required(in, kSurfaceSlopeY).at(i, j)), static_cast<double>(required(in, kStoneLine).at(i, j)));
}

// Tier 2 (v0.2.42 g2; proposals/surface-fields.md "Tier 2"): for a cell
// whose reference point (its top point less half a unit) is at height z in
// column (si, sj) of the node's 2D grids, the surface point nearest it under
// the anisotropic metric (horizontal distance weighted by the taper g, in
// cells), and which sample's normal and values that point carries: its own
// top (d⊥), a neighbour's top above z (the diagonal), or an exposed side
// where a neighbour's surface is below z (about g·(r − ½), carrying the
// steeper of the columns either side of it: the height field's normal
// there, not the voxel side's). The block is chosen from that distance and
// that point's soil (its normal's steepness, the stone line there), so a
// cell beside a cliff face takes the face's (bare), and one under a gentle
// riser the riser's (mantled). Gentle ground's scree: gravel laid at the
// foot of steep ground rising beside a column.
class SurfaceSearch {
public:
    struct Nearest {
        double distance;  // cells
        int sample;       // the 2D sample the point's normal and values are
    };
    SurfaceSearch(const TerrainInputs& in, const Columns& c, double spacing) : c_(c), s_(spacing) {
        const terra::SoilTuning& t = terra::soilTuning();
        g_ = t.taper;
        scree_units_ = t.scree;  // in units: it shows on tops, a world-space pattern (proposals/surface-fields.md "Levels of detail")
        for (const terra::LayerTuning& l : t.layers) thickest_ += l.thickness;
        // A neighbour matters only nearer than the thickest profile (and the
        // cell's own top): g·(r − ½) < thickest; short of the apron's
        // outermost samples, whose slopes are one-sided.
        const int reach = std::clamp(static_cast<int>(std::ceil(thickest_ / g_ + 0.5)), 1, kApron2D - 1);
        for (int dy = -reach; dy <= reach; ++dy)
            for (int dx = -reach; dx <= reach; ++dx)
                if ((dx != 0 || dy != 0) && dx * dx + dy * dy <= reach * reach)
                    ring_.push_back({dx, dy, std::sqrt(static_cast<double>(dx * dx + dy * dy))});
        std::stable_sort(ring_.begin(), ring_.end(), [](const Offset& a, const Offset& b) { return a.r < b.r; });
        soil_.resize(static_cast<std::size_t>(c.n0 * c.n1));
        for (int sj = 0; sj < c.n1; ++sj)
            for (int si = 0; si < c.n0; ++si) soil_[index(si, sj)] = soilAt(in, si, sj);
        scree_.assign(soil_.size(), -1.0);
        low_.assign(soil_.size(), std::numeric_limits<double>::quiet_NaN());
    }
    std::size_t index(int si, int sj) const { return static_cast<std::size_t>(si + c_.n0 * sj); }
    const terra::ColumnSoil& soil(int si, int sj) const { return soil_[index(si, sj)]; }

    Nearest nearest(int si, int sj, double z) {
        const double h = c_.at(si, sj);
        const std::size_t self = index(si, sj);
        Nearest best{std::max(0.0, (h - z) / s_) * soil_[self].cos, static_cast<int>(self)};
        // Past the thickest profile no point can give anything but stone.
        double bound = std::min(best.distance, thickest_);
        // No neighbour can win when none is below the cell (no side) and
        // none of their tops is nearer than the bound: a top's diagonal is
        // at least g (one column out) and at least its height above the cell.
        const double low = lowest(si, sj);
        if (low >= z && (bound <= g_ || low >= z + bound * s_)) return best;
        for (const Offset& o : ring_) {
            const double side = g_ * (o.r - 0.5);
            if (side >= bound) break;  // nearest first: none further can win
            const int ti = si + o.dx, tj = sj + o.dy;
            if (ti < 0 || tj < 0 || ti >= c_.n0 || tj >= c_.n1) continue;  // past the grid (its outermost samples only)
            const double h2 = c_.at(ti, tj);
            if (h2 < z) {
                // Air beside the cell: the side between this column and the
                // one before it, toward the cell.
                const int bi = si + static_cast<int>(std::lround(o.dx * (o.r - 1.0) / o.r));
                const int bj = sj + static_cast<int>(std::lround(o.dy * (o.r - 1.0) / o.r));
                const std::size_t a = index(ti, tj), b = index(bi, bj);
                best = {side, static_cast<int>(soil_[a].cos <= soil_[b].cos ? a : b)};
            } else {
                const double up = (h2 - z) / s_;
                const double diagonal = std::sqrt(g_ * g_ * o.r * o.r + up * up);
                if (diagonal >= best.distance) continue;
                best = {diagonal, static_cast<int>(index(ti, tj))};
            }
            bound = std::min(best.distance, thickest_);
        }
        return best;
    }

    // A land cell's material: its reference point at z, `top` the column's
    // top cell (the surface in it).
    WorldgenMaterial land(int si, int sj, double z, bool top) {
        if (const double cover = scree(si, sj); cover > 0.0 && c_.at(si, sj) - z < cover) return terra::kGravel;
        const Nearest n = nearest(si, sj, z);
        constexpr double kNoFace = std::numeric_limits<double>::infinity();
        return terra::soilLayer(n.distance * s_, soil_[static_cast<std::size_t>(n.sample)], true, kNoFace, s_, top);
    }

private:
    struct Offset {
        int dx, dy;
        double r;  // columns
    };
    // The scree on a gentle column at the foot of steep ground rising beside
    // it (a neighbour bare by slope and more than a cell higher), units:
    // full beside it, thinning to nothing kScreeReach units out, so it
    // fades with the cell size like any detail under a cell.
    static constexpr double kScreeReach = 4.0;
    // A sample's lowest neighbour within reach (what lets a search stop
    // before its ring), when first needed.
    double lowest(int si, int sj) {
        double& v = low_[index(si, sj)];
        if (!std::isnan(v)) return v;
        v = std::numeric_limits<double>::infinity();
        for (const Offset& o : ring_) {
            const int ti = si + o.dx, tj = sj + o.dy;
            if (ti >= 0 && tj >= 0 && ti < c_.n0 && tj < c_.n1) v = std::min(v, c_.at(ti, tj));
        }
        return v;
    }
    double scree(int si, int sj) {
        double& v = scree_[index(si, sj)];
        if (v >= 0.0) return v;
        v = 0.0;
        if (soil_[index(si, sj)].steep || scree_units_ <= 0.0) return v;
        const double h = c_.at(si, sj);
        for (const Offset& o : ring_) {
            const double units = o.r * s_;
            if (units > kScreeReach) break;
            const int ti = si + o.dx, tj = sj + o.dy;
            if (ti < 0 || tj < 0 || ti >= c_.n0 || tj >= c_.n1) continue;
            if (soil_[index(ti, tj)].steep && c_.at(ti, tj) > h + s_) {
                v = scree_units_ * (1.0 - (units - 1.0) / kScreeReach);
                break;  // nearest first
            }
        }
        return v;
    }

    const Columns& c_;
    double s_, g_ = 3.0, scree_units_ = 0.0, thickest_ = 0.0;
    std::vector<Offset> ring_;
    std::vector<terra::ColumnSoil> soil_;
    std::vector<double> scree_;
    std::vector<double> low_;
};
}  // namespace

double densityAt(const TerrainInputs& in, int i, int j, int k) {
    const Grid& caves = required(in, kCaves);
    // (i, j, k) the caves grid's; its column the 2D grids' (i, j) + kApronOffset.
    const double d = surfaceAt(in, i + kApronOffset, j + kApronOffset) - static_cast<double>(caves.position(i, j, k)[2]);
    if (d <= 0.0) return -terra::biasProfile().crust;  // above the surface: air, the caves field not sampled
    // The depth along the normal (v0.2.42 c: C2, one depth with the soil).
    return terra::bias(d * soilAt(in, i + kApronOffset, j + kApronOffset).cos) + static_cast<double>(caves.at(i, j, k));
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
            const double s = surfaceAt(in, i + kApron2D, j + kApron2D);
            lo = std::min(lo, s);
            hi = std::max(hi, s);
        }
    return {lo, hi, spacing == 1};
}

ColumnTop columnTop(const TerrainInputs& in) {
    const Grid& g = required(in, kLandmass);
    const double s = static_cast<double>(g.spacing());
    std::vector<float> top, unrounded;
    std::vector<WorldgenMaterial> material;
    std::vector<SideRun> beneath;
    // A sample's side runs, padded to kBeneathRuns with the last.
    auto pushRuns = [&](std::vector<SideRun>& runs) {
        FATAL_UNLESS(!runs.empty() && runs.size() <= static_cast<std::size_t>(kBeneathRuns), "a column's side in more runs than it holds");
        runs.back().end = kRunOpen;
        while (runs.size() < static_cast<std::size_t>(kBeneathRuns)) runs.push_back(runs.back());
        beneath.insert(beneath.end(), runs.begin(), runs.end());
    };
    std::vector<SideRun> runs;
    const Columns cols = columns(in);
    SurfaceSearch search(in, cols, s);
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
                runs.assign(1, {band, kRunOpen});
                pushRuns(runs);
                continue;
            }
            const double t = s * std::floor(surface / s + 0.5);
            top.push_back(static_cast<float>(t));
            unrounded.push_back(static_cast<float>(surface));
            // The 3D's rule (v0.2.42 c, g1, g2): each cell's material from
            // the surface point nearest it and that point's soil (tier 2),
            // the layers in cells (a coarse level's: proposals/surface-fields.md
            // "Levels of detail"). The top cell, then each cell below it by
            // its top point, in runs to the stone (at most 64 cells down).
            material.push_back(search.land(i, j, surface - 0.5, true));
            runs.clear();
            for (int k = 1;; ++k) {
                const WorldgenMaterial m = k > 64 ? terra::kStone : search.land(i, j, surface - (k * s + 0.5), false);
                if (!runs.empty() && runs.back().material == m) runs.back().end = static_cast<std::uint16_t>(k);
                else runs.push_back({m, static_cast<std::uint16_t>(k)});
                if (m == terra::kStone) break;
            }
            pushRuns(runs);
        }
    ColumnTop out{Grid(g.origin(), g.spacing(), g.size(), std::move(top)), std::move(material), std::move(beneath),
                  std::move(unrounded), {}, {}};
    fillSlope(out);
    return out;
}

void gradient(const std::vector<float>& heights, int n0, int n1, double spacing, std::vector<float>& dx, std::vector<float>& dy) {
    FATAL_UNLESS(n0 >= 2 && n1 >= 2 && heights.size() == static_cast<std::size_t>(n0 * n1), "a gradient of a grid under 2 samples a side");
    dx.assign(heights.size(), 0.0f);
    dy.assign(heights.size(), 0.0f);
    auto h = [&](int i, int j) { return static_cast<double>(heights[static_cast<std::size_t>(i + n0 * j)]); };
    // Rows, then columns: each a pass over contiguous samples. The interior's
    // central difference is the meshers' (h(i + 1) − h(i − 1)) / 2s, so the
    // 2D's normals are what they were.
    for (int j = 0; j < n1; ++j)
        for (int i = 0; i < n0; ++i) {
            const int lo = i == 0 ? 0 : i - 1, hi = i == n0 - 1 ? i : i + 1;
            dx[static_cast<std::size_t>(i + n0 * j)] = static_cast<float>((h(hi, j) - h(lo, j)) / (static_cast<double>(hi - lo) * spacing));
        }
    for (int j = 0; j < n1; ++j) {
        const int lo = j == 0 ? 0 : j - 1, hi = j == n1 - 1 ? j : j + 1;
        for (int i = 0; i < n0; ++i)
            dy[static_cast<std::size_t>(i + n0 * j)] = static_cast<float>((h(i, hi) - h(i, lo)) / (static_cast<double>(hi - lo) * spacing));
    }
}

std::vector<FieldGrid> surfaceFields(const Grid& landmass) {
    const int n0 = landmass.size()[0], n1 = landmass.size()[1];
    std::vector<float> s(landmass.values().size());
    for (std::size_t k = 0; k < s.size(); ++k) s[k] = static_cast<float>(terra::surface(static_cast<double>(landmass.values()[k])));
    std::vector<float> dx, dy;
    gradient(s, n0, n1, static_cast<double>(landmass.spacing()), dx, dy);
    return {{kSurfaceSlopeX, Grid(landmass.origin(), landmass.spacing(), landmass.size(), std::move(dx))},
            {kSurfaceSlopeY, Grid(landmass.origin(), landmass.spacing(), landmass.size(), std::move(dy))}};
}

void fillSlope(ColumnTop& top) {
    gradient(top.surface, top.top.size()[0], top.top.size()[1], static_cast<double>(top.top.spacing()), top.slopeX, top.slopeY);
}

namespace {

// Each cell's material in turn, to `f(index, material)`, until `f` returns
// false; layer by layer, bottom up, x fastest (v0.2.42: the Brick's and the
// caves grid's own order, so both are read and written in sequence; column
// by column, a layer apart each step, nearly every access missed the
// cache).
//
// What crosses columns (tier 2: the surface point nearest each cell, v0.2.42
// g2) and what is the same through a column (its surface, its soil, its
// water) is gathered per column first, so filling reads no neighbour.
// Within a column the air above the surface and the safe band's solid (no
// bias or caves to read: the caves can't cut there) need no more than a
// comparison; only cells below the safe band read the caves.
template <class F>
void forEachCell(const TerrainInputs& in, F&& f) {
    const Grid& caves = required(in, kCaves);
    const Columns c = columns(in);
    const auto& n = caves.size();
    FATAL_UNLESS(n[0] == kNodeGridSamples && n[1] == kNodeGridSamples && n[2] == kNodeGridSamples && c.n0 == kNodeGrid2DSamples &&
                     c.n1 == kNodeGrid2DSamples,
                 "a Brick from a grid that isn't a node's");
    const double s = static_cast<double>(caves.spacing());
    const terra::BiasProfile& p = terra::biasProfile();
    const double safe = terra::safeDepth(p);
    // Per column of the node: its surface, soil, water, and (on land) its
    // cells' materials from the top cell down, by tier 2 (v0.2.42 g2: the
    // surface point nearest each cell and that point's soil; the cell
    // lattice is global, so a column's cells sit at the same depths below
    // its top in every node), for the levels the box holds; deeper than
    // kLevels below the top, stone.
    SurfaceSearch search(in, c, s);
    constexpr int kLevels = 16;
    struct Column {
        double surface, zTop;  // zTop: the top cell's (the surface in it)
        terra::ColumnSoil soil;
        bool land;
        WorldgenMaterial water;
        std::array<WorldgenMaterial, kLevels> level;
    };
    std::vector<Column> cols(static_cast<std::size_t>(kChunkSize * kChunkSize));
    const double zLow = static_cast<double>(caves.position(0, 0, kApronSamples)[2]);
    const double zHigh = static_cast<double>(caves.position(0, 0, kChunkSize - 1 + kApronSamples)[2]);
    for (int j = 0; j < kChunkSize; ++j)
        for (int i = 0; i < kChunkSize; ++i) {
            const int si = i + kApron2D, sj = j + kApron2D;  // the 2D grids'
            Column& col = cols[static_cast<std::size_t>(i + kChunkSize * j)];
            col.surface = c.at(si, sj);
            col.zTop = s * std::ceil(col.surface / s) - s;
            col.soil = search.soil(si, sj);
            col.land = col.surface > terra::kSeaLevel;
            // A coarse Brick's water shows its depth straight down by band
            // (v0.2.14 step f: drawn opaque); a chunk's is plain water.
            col.water = in.box.log2Size > kChunkLog2 ? terra::waterBand(terra::kSeaLevel - col.surface) : terra::kWater;
            col.level.fill(terra::kStone);
            if (!col.land) continue;
            for (int k = 0; k < kLevels; ++k) {
                const double z = col.zTop - k * s;
                if (z > zHigh) continue;
                if (z < zLow) break;
                col.level[static_cast<std::size_t>(k)] = search.land(si, sj, z + s - 0.5, k == 0);
            }
        }
    // Each cell's material from what is known at the cell and its column:
    // its solidity (its depth along the normal below the column's
    // `surface`, v0.2.42 c) and, on land, its column's level (tier 2). The
    // same at every cell size, so
    // coarse Bricks follow the same rule; the cell's topmost point decides
    // (render/terrain: a coarse block's material is its topmost visible
    // cell's).
    for (int k = 0; k < kChunkSize; ++k) {
        const double z = static_cast<double>(caves.position(0, 0, k + kApronSamples)[2]);
        const double top = z + s - 0.5;
        for (int j = 0; j < kChunkSize; ++j)
            for (int i = 0; i < kChunkSize; ++i) {
                const Column& col = cols[static_cast<std::size_t>(i + kChunkSize * j)];
                const double d = col.surface - z;
                WorldgenMaterial m;
                if (d <= 0.0) {
                    m = terra::material(top, false, col.surface, p.crustDepth);  // above the surface: air (or water)
                } else {
                    const double dn = d * col.soil.cos;
                    // Within the safe band solid whatever the caves (not
                    // sampled there, compose.cpp); below it, by the caves.
                    const bool solid =
                        dn < safe || terra::solidAt(dn, static_cast<double>(caves.at(i + kApronSamples, j + kApronSamples, k + kApronSamples)), p);
                    if (!solid) {
                        m = terra::material(top, false, col.surface, p.crustDepth);
                    } else if (col.land) {
                        const auto level = static_cast<std::int64_t>(std::llround((col.zTop - z) / s));
                        m = level < kLevels ? col.level[static_cast<std::size_t>(level)] : terra::kStone;
                    } else {
                        // Under the sea: gravel by depth (the layers in
                        // cells, proposals/surface-fields.md "Levels of detail").
                        const double dm = std::max(0.0, col.surface - top) * col.soil.cos;
                        m = terra::soilLayer(dm, col.soil, false, std::numeric_limits<double>::infinity(), s, col.surface <= z + s);
                    }
                }
                if (!f(brickCellIndex(i, j, k), m == terra::kWater ? col.water : m)) return;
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
    // Solid only at chunk size: a coarse node's rock
    // stays Mixed, so its faces beside air are drawn.
    else if (chunk && k.solid) c.content = Content::Solid;
    // Exact at chunk size (its cells are the voxels); and air at any size
    // above the declared ceiling (nothing solid above the surface).
    const bool aboveAll = terra::kNothingSolidAboveSurface && static_cast<double>(box.min.z) >= terra::kSurfaceCeiling;
    c.certain = c.content != Content::Mixed && (chunk || (aboveAll && c.content == Content::Air));
    return c;
}

}  // namespace

std::vector<NodeContent::CaveNormal> caveNormals(const TerrainInputs& in, const std::vector<WorldgenMaterial>& cells) {
    FATAL_UNLESS(cells.size() == kBrickCells, "cave normals from other than a Brick's cells");
    const Grid& caves = required(in, kCaves);
    const Columns c = columns(in);
    const double s = static_cast<double>(caves.spacing());
    const terra::BiasProfile& p = terra::biasProfile();
    const double safe = terra::safeDepth(p);
    std::vector<double> cos(static_cast<std::size_t>(c.n0 * c.n1));
    for (int sj = 0; sj < c.n1; ++sj)
        for (int si = 0; si < c.n0; ++si) cos[static_cast<std::size_t>(si + c.n0 * sj)] = soilAt(in, si, sj).cos;
    // The density at a sample, as the cells' solidity reads it (positive:
    // solid; the caves 0 where not sampled, the safe band, solid anyway).
    auto density = [&](int si, int sj, int sk) {  // the caves grid's indices
        const int ti = si + kApronOffset, tj = sj + kApronOffset;  // the 2D grids'
        const double d = c.at(ti, tj) - static_cast<double>(caves.position(si, sj, sk)[2]);
        if (d <= 0.0) return -p.crust;
        return terra::bias(d * cos[static_cast<std::size_t>(ti + c.n0 * tj)], p) + static_cast<double>(caves.at(si, sj, sk));
    };
    auto solidCell = [&](int i, int j, int k) {
        if (i < 0 || j < 0 || k < 0 || i >= kChunkSize || j >= kChunkSize || k >= kChunkSize)
            return density(i + kApronSamples, j + kApronSamples, k + kApronSamples) > 0.0;  // beyond the Brick: the apron's sample
        const WorldgenMaterial m = cells[brickCellIndex(i, j, k)];
        return m != kWorldgenAir && !terra::isWater(m);
    };
    std::vector<NodeContent::CaveNormal> out;
    for (int k = 0; k < kChunkSize; ++k) {
        const double z = static_cast<double>(caves.position(0, 0, k + kApronSamples)[2]);
        for (int j = 0; j < kChunkSize; ++j)
            for (int i = 0; i < kChunkSize; ++i) {
                const int si = i + kApronSamples, sj = j + kApronSamples, sk = k + kApronSamples;
                // Below the safe band only: above it no cave reaches, so every
                // face is the height field's.
                const int ti = si + kApronOffset, tj = sj + kApronOffset;
                if ((c.at(ti, tj) - z) * cos[static_cast<std::size_t>(ti + c.n0 * tj)] < safe) continue;
                if (!solidCell(i, j, k)) continue;
                if (solidCell(i - 1, j, k) && solidCell(i + 1, j, k) && solidCell(i, j - 1, k) && solidCell(i, j + 1, k) &&
                    solidCell(i, j, k - 1) && solidCell(i, j, k + 1))
                    continue;  // no face
                const double twoS = 2.0 * s;
                const double gx = (density(si + 1, sj, sk) - density(si - 1, sj, sk)) / twoS;
                const double gy = (density(si, sj + 1, sk) - density(si, sj - 1, sk)) / twoS;
                const double gz = (density(si, sj, sk + 1) - density(si, sj, sk - 1)) / twoS;
                out.push_back({static_cast<std::uint32_t>(brickCellIndex(i, j, k)), static_cast<float>(-gx), static_cast<float>(-gy),
                               static_cast<float>(-gz)});
            }
    }
    return out;
}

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

std::unique_ptr<Brick<WorldgenMaterial>> buildBrick(const std::vector<WorldgenMaterial>& cells, int extent) {
    FATAL_UNLESS(cells.size() == kBrickCells, "a Brick from other than a Brick's cells");
    FATAL_UNLESS(extent >= 1 && extent <= kChunkSize, "a Brick extent outside 1 to 64");
    // The palette in order of first appearance (a handful of materials), each
    // cell's index found by a table on the material's value, then written in
    // one pass (importIndices).
    thread_local std::vector<std::int32_t> slot(std::size_t{1} << 16, -1);
    thread_local std::vector<std::uint32_t> index(kBrickCells);
    std::vector<WorldgenMaterial> palette;
    auto see = [&](WorldgenMaterial m) {
        std::int32_t& s = slot[m.value];
        if (s < 0) {
            s = static_cast<std::int32_t>(palette.size());
            palette.push_back(m);
        }
        return static_cast<std::uint32_t>(s);
    };
    if (extent == kChunkSize) {
        for (std::uint32_t cell = 0; cell < kBrickCells; ++cell) index[cell] = see(cells[cell]);
    } else {
        // Row by row in cell order, as the whole scan would meet them: the
        // corner's cells, then the row's air past it; rows past the corner all
        // air. So the palette's order, and the Brick, are the whole scan's.
        constexpr int E = kChunkSize;
        std::uint32_t air = 0;
        bool airSeen = false;
        for (int z = 0; z < E; ++z)
            for (int y = 0; y < E; ++y) {
                const auto base = static_cast<std::uint32_t>((y + E * z) * E);
                int x = 0;
                if (y < extent && z < extent)
                    for (; x < extent; ++x) index[base + static_cast<std::uint32_t>(x)] = see(cells[base + static_cast<std::uint32_t>(x)]);
                if (x < E) {
                    if (!airSeen) air = see(kWorldgenAir), airSeen = true;
                    std::fill(index.begin() + base + x, index.begin() + base + E, air);
                }
            }
    }
    for (const WorldgenMaterial m : palette) slot[m.value] = -1;  // the table clean for the next
    if (palette.size() == 1) return std::make_unique<UniformBrick<WorldgenMaterial>>(palette[0]);
    unsigned width = 1;
    while (brickIndexLimit(width) < palette.size()) width *= 2;
    auto b = makePaletteBrick<WorldgenMaterial>(width, static_cast<std::uint32_t>(palette.size()));
    for (const WorldgenMaterial m : palette) (void)b->append(m);
    std::vector<std::uint32_t> identity(palette.size());
    for (std::uint32_t k = 0; k < identity.size(); ++k) identity[k] = k;
    b->importIndices(index.data(), identity.data());
    return b;
}


}  // namespace cartographer
