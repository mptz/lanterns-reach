// Terra's terrain from composed fields (terrain.h).

#include "cartographer/terrain.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include "cartographer/terra.h"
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

// The rock at a point (v0.2.43; design/geology.md, geology/rock-selection):
// the geology's inputs interpolated from its lattice (trilinearly, the 2D
// ones bilinearly), the superclass with the highest score. The scores are
// linear in the inputs, so a lattice cell whose eight corners all choose one
// rock is that rock throughout (each score difference is a weighted average
// of its corners'): such cells are decided once, and only cells a contact
// crosses are decided point by point. Corners agree when their tier and
// rock both do (v0.2.44 a): the tiers are by the signs of two linear
// inputs, and one colour may come from different tiers' tables.
//
// The specific rocks (v0.2.44 c; proposals/chunk-variety.md, "Rocks"): in
// a cube node of 1- or 2-unit cells (1× and 2×, the node its own chunk),
// each chunk's set is its groups' top members at its centre (a 1× chunk's
// within its 2× parent's), a corner of the chunk lists what all 8 chunks
// around it have, and a member's presence is trilinear from the chunk's
// corners. Preference and presence are both trilinear within a lattice cell
// (at 1× the chunk is one; at 2×, eight), so (tier, superclass, member) is
// decided together, once a cell where the corners agree.
class Geology {
public:
    explicit Geology(const TerrainInputs& in)
        : setting_(required(in, terra::fieldId(terra::Field::GeoSetting))),
          composition_(required(in, terra::fieldId(terra::Field::GeoComposition))),
          variety_(in.field(terra::fieldId(terra::Field::Variety))),
          belt_(required(in, kGeoBelt)),
          base_(required(in, kGeoBase)),
          volcanic_(required(in, kGeoVolcanic)),
          rift_(required(in, kGeoRift)),
          l_(static_cast<double>(setting_.spacing())) {
        const auto& n = setting_.size();
        FATAL_UNLESS(n[0] >= 2 && n[1] >= 2 && n[2] >= 2 && composition_.size() == n && (!variety_ || variety_->size() == n) && belt_.size()[0] == n[0] &&
                         belt_.size()[1] == n[1] && base_.size() == belt_.size() && volcanic_.size() == belt_.size() && rift_.size() == belt_.size(),
                     "a node's geology lattice malformed");
        FATAL_UNLESS(belt_.origin()[0] == setting_.origin()[0] && belt_.origin()[1] == setting_.origin()[1] && base_.origin() == belt_.origin() &&
                         belt_.spacing() == setting_.spacing() && base_.spacing() == belt_.spacing() && volcanic_.origin() == belt_.origin() &&
                         volcanic_.spacing() == belt_.spacing() && rift_.origin() == belt_.origin() && rift_.spacing() == belt_.spacing() &&
                         composition_.origin() == setting_.origin() && composition_.spacing() == setting_.spacing() &&
                         (!variety_ || (variety_->origin() == setting_.origin() && variety_->spacing() == setting_.spacing())),
                     "a node's geology grids not on one lattice");
        cells_.assign(static_cast<std::size_t>(n[0] - 1) * static_cast<std::size_t>(n[1] - 1) * static_cast<std::size_t>(n[2] - 1), kUnknown);
        const Grid* caves = in.field(kCaves);
        FATAL_UNLESS(!variety_ == !(caves && caves->spacing() <= terra::kMemberSpacing), "the variety field where the rocks aren't chosen, or not where they are");
        if (variety_) initMembers(in.box);
    }
    terra::Rock at(double x, double y, double z) { return decide(x, y, z).rock; }
    terra::TieredRock tiered(double x, double y, double z) {
        const Decision d = decide(x, y, z);
        return {d.tier, d.rock};
    }
    // The member at a point, −1 where the node chooses none (coarser than 2×).
    int member(double x, double y, double z) { return decide(x, y, z).member; }
    // A generic stone or gravel's material at a point: the specific rock's
    // stone at 1× and 2×, the superclass's otherwise; gravel by superclass.
    WorldgenMaterial withRock(WorldgenMaterial m, double x, double y, double z) {
        if (m != terra::kStone && m != terra::kGravel) return m;
        const Decision d = decide(x, y, z);
        if (m == terra::kStone && d.member >= 0) return terra::memberStone(static_cast<terra::Member>(d.member));
        return terra::withRock(m, d.rock);
    }
    bool members() const { return members_; }
    terra::MemberSet set() const { return set_; }
    const std::array<terra::MemberSet, 8>& corners() const { return corner_; }

private:
    static constexpr std::uint8_t kUnknown = 0xFE, kMixed = 0xFF;
    static constexpr std::uint8_t kMemberCode = 3 * terra::kRockCount;  // codes from here: a member
    static constexpr double kGradeDepth = 4000.0;                       // the grade's depth scale below the cover's base
    struct Decision {
        terra::RockTier tier;
        terra::Rock rock;
        int member;  // −1: none
    };
    struct Point {
        terra::RockInputs rock;
        terra::MemberInputs member;
    };
    // Each member's tier and superclass (its group's).
    static const std::array<terra::TieredRock, terra::kMemberCount>& groupOf() {
        static const std::array<terra::TieredRock, terra::kMemberCount> t = [] {
            std::array<terra::TieredRock, terra::kMemberCount> g{};
            for (int tier = 0; tier < 3; ++tier)
                for (int r = 0; r < terra::kRockCount; ++r)
                    for (const terra::Member m : terra::candidates(static_cast<terra::RockTier>(tier), static_cast<terra::Rock>(r)))
                        g[static_cast<std::size_t>(m)] = {static_cast<terra::RockTier>(tier), static_cast<terra::Rock>(r)};
            return g;
        }();
        return t;
    }
    std::uint8_t code(const Decision& d) const {
        return d.member >= 0 ? static_cast<std::uint8_t>(kMemberCode + d.member)
                             : static_cast<std::uint8_t>(static_cast<int>(d.tier) * terra::kRockCount + static_cast<int>(d.rock));
    }
    static Decision decode(std::uint8_t c) {
        if (c >= kMemberCode) {
            const int m = c - kMemberCode;
            const terra::TieredRock g = groupOf()[static_cast<std::size_t>(m)];
            return {g.tier, g.rock, m};
        }
        return {static_cast<terra::RockTier>(c / terra::kRockCount), static_cast<terra::Rock>(c % terra::kRockCount), -1};
    }
    double gradeAt(int i, int j, int k) const {
        const double z = static_cast<double>(setting_.position(i, j, k)[2]);
        return std::clamp((static_cast<double>(base_.at(i, j)) - z) / kGradeDepth, 0.0, 1.0);
    }
    // The lattice cell a point is in and its place there.
    struct Place {
        int i, j, k;
        double u, v, w;
    };
    Place place(double x, double y, double z) const {
        const auto& n = setting_.size();
        const double fx = (x - static_cast<double>(setting_.origin()[0])) / l_, fy = (y - static_cast<double>(setting_.origin()[1])) / l_,
                     fz = (z - static_cast<double>(setting_.origin()[2])) / l_;
        const int i = std::clamp(static_cast<int>(std::floor(fx)), 0, n[0] - 2), j = std::clamp(static_cast<int>(std::floor(fy)), 0, n[1] - 2),
                  k = std::clamp(static_cast<int>(std::floor(fz)), 0, n[2] - 2);
        return {i, j, k, std::clamp(fx - i, 0.0, 1.0), std::clamp(fy - j, 0.0, 1.0), std::clamp(fz - k, 0.0, 1.0)};
    }
    Point pointAt(double x, double y, double z) const {
        const Place p = place(x, y, z);
        const double belt = bilinear(belt_, p), rift = bilinear(rift_, p), setting = trilinear(setting_, p), composition = trilinear(composition_, p);
        const double grade = std::lerp(std::lerp(std::lerp(gradeAt(p.i, p.j, p.k), gradeAt(p.i + 1, p.j, p.k), p.u),
                                                 std::lerp(gradeAt(p.i, p.j + 1, p.k), gradeAt(p.i + 1, p.j + 1, p.k), p.u), p.v),
                                       std::lerp(std::lerp(gradeAt(p.i, p.j, p.k + 1), gradeAt(p.i + 1, p.j, p.k + 1), p.u),
                                                 std::lerp(gradeAt(p.i, p.j + 1, p.k + 1), gradeAt(p.i + 1, p.j + 1, p.k + 1), p.u), p.v),
                                       p.w);
        return {{belt, setting, composition, z - bilinear(base_, p), z - bilinear(volcanic_, p), rift},
                {belt, setting, composition, rift, grade, variety_ ? trilinear(*variety_, p) : 0.0}};
    }
    Point cornerPoint(int i, int j, int k) const {
        const double z = static_cast<double>(setting_.position(i, j, k)[2]);
        const double belt = static_cast<double>(belt_.at(i, j)), rift = static_cast<double>(rift_.at(i, j));
        const double setting = static_cast<double>(setting_.at(i, j, k)), composition = static_cast<double>(composition_.at(i, j, k));
        return {{belt, setting, composition, z - static_cast<double>(base_.at(i, j)), z - static_cast<double>(volcanic_.at(i, j)), rift},
                {belt, setting, composition, rift, gradeAt(i, j, k), variety_ ? static_cast<double>(variety_->at(i, j, k)) : 0.0}};
    }
    Decision choose(const Point& p, double x, double y, double z) const {
        const terra::TieredRock r = terra::tieredRockOf(p.rock);
        if (!members_ || terra::candidates(r.tier, r.rock).empty()) return {r.tier, r.rock, -1};
        const std::array<double, 8> w = chunkWeights(x, y, z);
        const terra::Member m = terra::memberOf(r.tier, r.rock, p.member, [&](terra::Member c) {
            double presence = 0.0;
            for (std::size_t q = 0; q < 8; ++q)
                if (corner_[q] & terra::bit(c)) presence += w[q];
            return presence;
        });
        return {r.tier, r.rock, static_cast<int>(m)};
    }
    // A point's trilinear weights over the chunk's corners (corner q at
    // the box's min + (q & 1, q >> 1 & 1, q >> 2 & 1) × size), clamped to it.
    std::array<double, 8> chunkWeights(double x, double y, double z) const {
        const double a = std::clamp((x - chunkMin_[0]) / chunkSize_, 0.0, 1.0), b = std::clamp((y - chunkMin_[1]) / chunkSize_, 0.0, 1.0),
                     c = std::clamp((z - chunkMin_[2]) / chunkSize_, 0.0, 1.0);
        std::array<double, 8> w{};
        for (std::size_t q = 0; q < 8; ++q)
            w[q] = ((q & 1) ? a : 1.0 - a) * ((q & 2) ? b : 1.0 - b) * ((q & 4) ? c : 1.0 - c);
        return w;
    }
    Decision decide(double x, double y, double z) {
        const Place p = place(x, y, z);
        const auto& n = setting_.size();
        std::uint8_t& cell = cells_[static_cast<std::size_t>(p.i) + static_cast<std::size_t>(n[0] - 1) *
                                                                      (static_cast<std::size_t>(p.j) + static_cast<std::size_t>(n[1] - 1) * static_cast<std::size_t>(p.k))];
        if (cell == kUnknown) {
            std::uint8_t first = kUnknown;
            cell = 0;
            for (int q = 0; q < 8; ++q) {
                const int ci = p.i + (q & 1), cj = p.j + ((q >> 1) & 1), ck = p.k + ((q >> 2) & 1);
                const auto pos = setting_.position(ci, cj, ck);
                const std::uint8_t c = code(choose(cornerPoint(ci, cj, ck), static_cast<double>(pos[0]), static_cast<double>(pos[1]),
                                                   static_cast<double>(pos[2])));
                if (q == 0) first = c;
                else if (c != first) {
                    first = kMixed;
                    break;
                }
            }
            cell = first;
        }
        if (cell != kMixed) return decode(cell);
        return choose(pointAt(x, y, z), x, y, z);
    }
    // The chunk sets (see the class's comment): the node's box, its 26
    // neighbours', and for a 1× chunk the 2× parents' they lie within.
    void initMembers(const NodeBox& box) {
        members_ = true;
        const std::int64_t size = std::int64_t{1} << box.log2Size;
        chunkSize_ = static_cast<double>(size);
        chunkMin_ = {static_cast<double>(box.min.x), static_cast<double>(box.min.y), static_cast<double>(box.min.z)};
        const bool fine = box.log2Size == kChunkLog2;
        auto inputsAt = [&](std::int64_t x, std::int64_t y, std::int64_t z) {
            return pointAt(static_cast<double>(x), static_cast<double>(y), static_cast<double>(z)).member;
        };
        auto floorTo = [](std::int64_t v, std::int64_t m) { return (v >= 0 ? v / m : -((-v + m - 1) / m)) * m; };
        std::array<terra::MemberSet, 27> sets{};
        for (int o = 0; o < 27; ++o) {
            const std::int64_t x = box.min.x + (o % 3 - 1) * size, y = box.min.y + (o / 3 % 3 - 1) * size, z = box.min.z + (o / 9 - 1) * size;
            terra::MemberSet within = terra::kAllMembers;
            if (fine) {
                const std::int64_t p = 2 * size;
                within = terra::chunkSet(inputsAt(floorTo(x, p) + size, floorTo(y, p) + size, floorTo(z, p) + size));
            }
            sets[static_cast<std::size_t>(o)] = terra::chunkSet(inputsAt(x + size / 2, y + size / 2, z + size / 2), within);
        }
        set_ = sets[13];
        for (std::size_t q = 0; q < 8; ++q) {
            terra::MemberSet m = terra::kAllMembers;
            // The chunks around corner q: offsets (q's bit − 1 + d) per axis, d 0 or 1.
            for (int d = 0; d < 8; ++d) {
                const int ox = static_cast<int>(q & 1) + (d & 1), oy = static_cast<int>((q >> 1) & 1) + ((d >> 1) & 1),
                          oz = static_cast<int>((q >> 2) & 1) + ((d >> 2) & 1);  // 0 to 2: the offset + 1
                m &= sets[static_cast<std::size_t>(ox + 3 * oy + 9 * oz)];
            }
            corner_[q] = m;
        }
    }
    static double bilinear(const Grid& g, const Place& p) {
        const double a = std::lerp(static_cast<double>(g.at(p.i, p.j)), static_cast<double>(g.at(p.i + 1, p.j)), p.u);
        const double b = std::lerp(static_cast<double>(g.at(p.i, p.j + 1)), static_cast<double>(g.at(p.i + 1, p.j + 1)), p.u);
        return std::lerp(a, b, p.v);
    }
    static double trilinear(const Grid& g, const Place& p) {
        auto plane = [&](int kk) {
            const double a = std::lerp(static_cast<double>(g.at(p.i, p.j, kk)), static_cast<double>(g.at(p.i + 1, p.j, kk)), p.u);
            const double b = std::lerp(static_cast<double>(g.at(p.i, p.j + 1, kk)), static_cast<double>(g.at(p.i + 1, p.j + 1, kk)), p.u);
            return std::lerp(a, b, p.v);
        };
        return std::lerp(plane(p.k), plane(p.k + 1), p.w);
    }
    const Grid &setting_, &composition_;
    const Grid* variety_;  // at 1× and 2× only
    const Grid &belt_, &base_, &volcanic_, &rift_;
    double l_;
    std::vector<std::uint8_t> cells_;
    bool members_ = false;
    double chunkSize_ = 0.0;
    std::array<double, 3> chunkMin_{};
    terra::MemberSet set_ = 0;
    std::array<terra::MemberSet, 8> corner_{};
};

// Tier 2 (v0.2.42 g2; design/crust.md, worldgen/nearest-surface): for a cell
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
        double distance;    // cells: to the nearest point
        glm::dvec3 normal;  // the nearby points' normals blended (v0.2.42 g3), unnormalised
    };
    SurfaceSearch(const TerrainInputs& in, const Columns& c, double spacing) : c_(c), s_(spacing) {
        const terra::SoilTuning& t = terra::soilTuning();
        g_ = t.taper;
        scree_units_ = t.scree;  // in units: it shows on tops, a world-space pattern (design/crust.md, worldgen/crust-levels-of-detail)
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
        normal_.resize(soil_.size());
        stoneLine_.resize(soil_.size());
        const Grid &sx = required(in, kSurfaceSlopeX), &sy = required(in, kSurfaceSlopeY), &line = required(in, kStoneLine);
        for (int sj = 0; sj < c.n1; ++sj)
            for (int si = 0; si < c.n0; ++si) {
                soil_[index(si, sj)] = soilAt(in, si, sj);
                normal_[index(si, sj)] =
                    glm::normalize(glm::dvec3(-static_cast<double>(sx.at(si, sj)), -static_cast<double>(sy.at(si, sj)), 1.0));
                stoneLine_[index(si, sj)] = static_cast<double>(line.at(si, sj));
            }
        scree_.assign(soil_.size(), -1.0);
        low_.assign(soil_.size(), std::numeric_limits<double>::quiet_NaN());
    }
    std::size_t index(int si, int sj) const { return static_cast<std::size_t>(si + c_.n0 * sj); }
    const terra::ColumnSoil& soil(int si, int sj) const { return soil_[index(si, sj)]; }

    // The nearest point's distance, and the normals of the points within
    // kBlend·2 of it blended, each weighted by how much farther it is
    // (v0.2.42 g3: continuous through the solid, where the nearest point's
    // normal would jump wherever the nearest point changes).
    Nearest nearest(int si, int sj, double z) {
        const double h = c_.at(si, sj);
        const std::size_t self = index(si, sj);
        const double own = std::max(0.0, (h - z) / s_) * soil_[self].cos;
        // Past the thickest profile no point can give anything but stone.
        const double cut = std::min(own, thickest_);
        // No neighbour can come within the blend of the nearest when none is
        // below the cell (no side) and none of their tops is near enough: a
        // top's diagonal is at least g (one column out) and at least its
        // height above the cell.
        const double reachable = cut + 2.0 * kBlend;
        const double low = lowest(si, sj);
        if (low >= z && (reachable <= g_ || low >= z + reachable * s_)) return {own, normal_[self]};
        struct Candidate {
            double e;
            std::size_t sample;
        };
        std::array<Candidate, 96> found;
        std::size_t count = 0;
        found[count++] = {own, self};
        double best = own;
        for (const Offset& o : ring_) {
            const double side = g_ * (o.r - 0.5);
            if (side >= std::min(best, thickest_) + 2.0 * kBlend) break;  // nearest first: none further counts
            const int ti = si + o.dx, tj = sj + o.dy;
            if (ti < 0 || tj < 0 || ti >= c_.n0 || tj >= c_.n1) continue;  // past the grid (its outermost samples only)
            const double h2 = c_.at(ti, tj);
            Candidate cand;
            if (h2 < z) {
                // Air beside the cell: the side between this column and the
                // one before it, toward the cell; the steeper of the two.
                const int bi = si + static_cast<int>(std::lround(o.dx * (o.r - 1.0) / o.r));
                const int bj = sj + static_cast<int>(std::lround(o.dy * (o.r - 1.0) / o.r));
                const std::size_t a = index(ti, tj), b = index(bi, bj);
                cand = {side, soil_[a].cos <= soil_[b].cos ? a : b};
            } else {
                const double up = (h2 - z) / s_;
                cand = {std::sqrt(g_ * g_ * o.r * o.r + up * up), index(ti, tj)};
            }
            if (cand.e >= std::min(best, thickest_) + 2.0 * kBlend) continue;
            best = std::min(best, cand.e);
            if (count < found.size()) found[count++] = cand;
        }
        glm::dvec3 sum(0.0);
        for (std::size_t q = 0; q < count; ++q) {
            const double x = (found[q].e - best) / kBlend;
            sum += std::exp(-x * x) * normal_[found[q].sample];
        }
        return {best, sum};
    }

    // A land cell's material: its reference point at z, `top` the column's
    // top cell (the surface in it).
    WorldgenMaterial land(int si, int sj, double z, bool top) {
        if (const double cover = scree(si, sj); cover > 0.0 && c_.at(si, sj) - z < cover) return terra::kGravel;
        const Nearest n = nearest(si, sj, z);
        // The soil the blended normal's steepness gives, at this column's
        // elevation and stone line.
        const double nz = std::max(n.normal.z, 1e-6);
        const terra::ColumnSoil soil =
            terra::columnSoil(c_.at(si, sj), -n.normal.x / nz, -n.normal.y / nz, stoneLine_[index(si, sj)]);
        constexpr double kNoFace = std::numeric_limits<double>::infinity();
        return terra::soilLayer(n.distance * s_, soil, true, kNoFace, s_, top);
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
    std::vector<glm::dvec3> normal_;
    std::vector<double> stoneLine_;
    static constexpr double kBlend = 1.0;  // cells: a point's weight falls with how much farther it is than the nearest
};

// The crust (v0.2.42 g3; design/crust.md, worldgen/crust-strength):
// its strength at height z over 2D sample (si, sj) is the profile
// (terra::bias, its strength curve) read at e ÷ f. e is the distance to the
// nearest surface point, isotropic, in units: the column's own top along
// its normal (d⊥, C2), a neighbour's top, or an exposed side within
// terra::kCrustReach (so walls behind faces keep a crust unless they open);
// f the depth factor from the steepness of the blended normal there (the
// nearby surface points' height-field normals weighted by how much farther
// each is than the nearest: continuous through the solid, where the
// nearest point's would jump) and the column's openness. In units at every
// level (it changes the shape).
class Crust {
public:
    // `cached`: per-node caches (the surface, normals, lowest neighbours),
    // for a node's many cells; without, each value computed when asked (one
    // sample, densityAt).
    explicit Crust(const TerrainInputs& in, bool cached = true)
        : cached_(cached),
          land_(required(in, kLandmass)),
          sx_(required(in, kSurfaceSlopeX)),
          sy_(required(in, kSurfaceSlopeY)),
          open_(required(in, kOpenness)),
          s_(static_cast<double>(land_.spacing())),
          p_(terra::biasProfile()),
          t_(terra::crustTuning()),
          safe_(terra::safeDepth(p_)) {
        // Faces whose side lies within the reach: (r − ½) · s < kCrustReach.
        for (int dy = -3; dy <= 3; ++dy)
            for (int dx = -3; dx <= 3; ++dx) {
                const double r = std::sqrt(static_cast<double>(dx * dx + dy * dy));
                if ((dx != 0 || dy != 0) && (r - 0.5) * s_ < terra::kCrustReach) ring_.push_back({dx, dy, r});
            }
        std::stable_sort(ring_.begin(), ring_.end(), [](const Offset& a, const Offset& b) { return a.r < b.r; });
        if (!cached_) return;
        const std::size_t count = static_cast<std::size_t>(land_.size()[0]) * static_cast<std::size_t>(land_.size()[1]);
        low_.assign(count, std::numeric_limits<double>::quiet_NaN());
        surface_.resize(count);
        normal_.resize(count);
        opening_.resize(count);
        for (int sj = 0; sj < land_.size()[1]; ++sj)
            for (int si = 0; si < land_.size()[0]; ++si) {
                const std::size_t k = static_cast<std::size_t>(si + land_.size()[0] * sj);
                surface_[k] = terra::surface(static_cast<double>(land_.at(si, sj)));
                opening_[k] = terra::crustOpening(static_cast<double>(open_.at(si, sj)), surface_[k], t_);
                normal_[k] = glm::normalize(glm::dvec3(-static_cast<double>(sx_.at(si, sj)), -static_cast<double>(sy_.at(si, sj)), 1.0));
            }
    }
    double surface(int si, int sj) const {
        return cached_ ? surface_[static_cast<std::size_t>(si + land_.size()[0] * sj)] : terra::surface(static_cast<double>(land_.at(si, sj)));
    }
    // The depth along the normal above which the caves can't cut in this
    // column whatever the slope near it (the profile's safe depth times the
    // column's least factor): the safe band per column.
    // The depth along the normal above which the caves can't cut in this
    // column whatever the slope near it (the profile's safe depth times the
    // column's least factor): the safe band per column.
    double band(int si, int sj) const { return safe_ * (1.0 - opening(si, sj)); }
    double opening(int si, int sj) const {
        if (cached_) return opening_[static_cast<std::size_t>(si + land_.size()[0] * sj)];
        return terra::crustOpening(static_cast<double>(open_.at(si, sj)), surface(si, sj), t_);
    }
    double cos(int si, int sj) const { return normal(si, sj).z; }
    // The strength at height z (below the surface) over (si, sj).
    double strength(int si, int sj, double z) {
        const double h = surface(si, sj);
        const glm::dvec3 own = normal(si, sj);
        const double e0 = (h - z) * own.z;  // d⊥
        // Deep: the own top at least the profile's fall below, and every
        // neighbour's top at least as far above (no side, no nearer top):
        // e ≥ fall, so e ÷ f is too, whatever f. The deep floor (most of an
        // underground node's cells).
        if (e0 >= p_.fallDepth && lowest(si, sj) >= z + p_.fallDepth) return p_.deepFloor;
        double e = e0;
        glm::dvec3 n = own;
        // Where the crust can't thin here (no opening: most land) f is 1
        // whatever the normal, so only the distance counts.
        const double opening = this->opening(si, sj);
        if (opening <= 0.0) {
            if (lowest(si, sj) < z + e0)
                for (const Offset& o : ring_) {
                    if ((o.r - 0.5) * s_ >= e) break;  // nearest first: none further can be nearer
                    const int ti = si + o.dx, tj = sj + o.dy;
                    if (ti < 0 || tj < 0 || ti >= land_.size()[0] || tj >= land_.size()[1]) continue;
                    const double h2 = surface(ti, tj);
                    e = std::min(e, h2 < z ? (o.r - 0.5) * s_ : std::sqrt(o.r * s_ * o.r * s_ + (h2 - z) * (h2 - z)));
                }
            return terra::bias(e, p_);
        }
        // No neighbour can come near when none is below the cell and their
        // tops are all farther than the own top (plus the blend's width).
        if (lowest(si, sj) < z + e0 + 2.0 * kBlend) {
            struct Candidate {
                double e;
                glm::dvec3 n;
            };
            std::array<Candidate, 64> found;
            std::size_t count = 0;
            found[count++] = {e0, own};
            for (const Offset& o : ring_) {
                const int ti = si + o.dx, tj = sj + o.dy;
                if (ti < 0 || tj < 0 || ti >= land_.size()[0] || tj >= land_.size()[1]) continue;
                const double h2 = surface(ti, tj);
                Candidate c;
                if (h2 < z) {
                    // An exposed side: the steeper of the columns either side.
                    const int bi = si + static_cast<int>(std::lround(o.dx * (o.r - 1.0) / o.r));
                    const int bj = sj + static_cast<int>(std::lround(o.dy * (o.r - 1.0) / o.r));
                    const glm::dvec3 a = normal(ti, tj), b = normal(bi, bj);
                    c = {(o.r - 0.5) * s_, a.z <= b.z ? a : b};
                } else {
                    c = {std::sqrt(o.r * s_ * o.r * s_ + (h2 - z) * (h2 - z)), normal(ti, tj)};
                }
                if (c.e < e0 + 2.0 * kBlend && count < found.size()) found[count++] = c;
                e = std::min(e, c.e);
            }
            glm::dvec3 sum(0.0);
            for (std::size_t q = 0; q < count; ++q) {
                const double x = (found[q].e - e) / kBlend;
                sum += std::exp(-x * x) * found[q].n;
            }
            n = sum;
        }
        const double f = 1.0 - terra::crustSteepness(degreesOf(n), t_) * opening;
        return terra::bias(e / f, p_);
    }
    // The density at height z over (si, sj) with the caves' value there
    // (positive: solid); air above the surface.
    double density(int si, int sj, double z, double caves) {
        if (surface(si, sj) - z <= 0.0) return -p_.crust;
        return strength(si, sj, z) + caves;
    }

private:
    struct Offset {
        int dx, dy;
        double r;
    };
    static constexpr double kBlend = 1.0;  // units: a point's weight falls with how much farther it is than the nearest
    static double degreesOf(const glm::dvec3& n) {
        const double xy = std::sqrt(n.x * n.x + n.y * n.y);
        return n.z > 0.0 ? std::atan2(xy, n.z) * (180.0 / std::numbers::pi) : 90.0;
    }
    glm::dvec3 normal(int si, int sj) const {
        if (cached_) return normal_[static_cast<std::size_t>(si + land_.size()[0] * sj)];
        return glm::normalize(glm::dvec3(-static_cast<double>(sx_.at(si, sj)), -static_cast<double>(sy_.at(si, sj)), 1.0));
    }
    double lowest(int si, int sj) {
        double scratch = std::numeric_limits<double>::quiet_NaN();
        double& v = cached_ ? low_[static_cast<std::size_t>(si + land_.size()[0] * sj)] : scratch;
        if (!std::isnan(v)) return v;
        v = std::numeric_limits<double>::infinity();
        for (const Offset& o : ring_) {
            const int ti = si + o.dx, tj = sj + o.dy;
            if (ti >= 0 && tj >= 0 && ti < land_.size()[0] && tj < land_.size()[1]) v = std::min(v, surface(ti, tj));
        }
        return v;
    }
    bool cached_;
    const Grid &land_, &sx_, &sy_, &open_;
    double s_;
    const terra::BiasProfile& p_;
    const terra::CrustTuning& t_;
    double safe_;
    std::vector<Offset> ring_;
    std::vector<double> low_, surface_, opening_;
    std::vector<glm::dvec3> normal_;
};
}  // namespace

terra::Rock rockAt(const TerrainInputs& in, double x, double y, double z) { return Geology(in).at(x, y, z); }
terra::TieredRock tieredRockAt(const TerrainInputs& in, double x, double y, double z) { return Geology(in).tiered(x, y, z); }
int memberAt(const TerrainInputs& in, double x, double y, double z) { return Geology(in).member(x, y, z); }
MemberSets memberSets(const TerrainInputs& in) {
    const Geology g(in);
    return {g.members(), g.set(), g.corners()};
}

double densityAt(const TerrainInputs& in, int i, int j, int k) {
    const Grid& caves = required(in, kCaves);
    // (i, j, k) the caves grid's; its column the 2D grids' (i, j) + kApronOffset.
    Crust crust(in, false);
    return crust.density(i + kApronOffset, j + kApronOffset, static_cast<double>(caves.position(i, j, k)[2]), static_cast<double>(caves.at(i, j, k)));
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
    Geology geology(in);  // v0.2.43: the rock under each column
    const int n0 = g.size()[0], n1 = g.size()[1];
    // Land or sea by the surface itself, so a plain lower than half a coarse
    // block is still land and a shallow sea still sea. Land: the top face at
    // the node's block size. Sea: the water's top at sea level (opaque in the
    // 2D, so no floor under it).
    for (int j = 0; j < n1; ++j)
        for (int i = 0; i < n0; ++i) {
            const double surface = surfaceAt(in, i, j);
            const bool sea = surface < terra::kSeaLevel;
            top.push_back(static_cast<float>(sea ? terra::kSeaLevel : s * std::floor(surface / s + 0.5)));
            unrounded.push_back(static_cast<float>(sea ? terra::kSeaLevel : surface));
        }
    auto topAt = [&](int i, int j) { return static_cast<double>(top[static_cast<std::size_t>(i + n0 * j)]); };
    // The samples the meshers read: the node's own and its far edge for the
    // tops (a far surface's vertices, one beyond for its skirts), the node's
    // own for the sides.
    auto drawnTop = [&](int i, int j) {
        return i >= kApron2D - 1 && j >= kApron2D - 1 && i <= kApron2D + kChunkSize + 1 && j <= kApron2D + kChunkSize + 1;
    };
    auto drawnSide = [&](int i, int j) { return i >= kApron2D && j >= kApron2D && i < kApron2D + kChunkSize && j < kApron2D + kChunkSize; };
    constexpr double kNoFace = std::numeric_limits<double>::infinity();
    constexpr int kSkirt = 2;  // a tile edge's side reaches this far below its neighbour's top (terrain_mesh.cpp)
    for (int j = 0; j < n1; ++j)
        for (int i = 0; i < n0; ++i) {
            const double surface = surfaceAt(in, i, j);
            if (surface < terra::kSeaLevel) {
                const WorldgenMaterial band = terra::waterBand(terra::kSeaLevel - surface);
                material.push_back(band);
                runs.assign(1, {band, kRunOpen});
                pushRuns(runs);
                continue;
            }
            // The 3D's rule (v0.2.42 c, g1, g2, g3): each cell's material from
            // the surface points nearest it (tier 2), the layers in cells (a
            // coarse level's: design/crust.md,
            // worldgen/crust-levels-of-detail). Samples no mesher reads take their own column's soil.
            const auto pos = g.position(i, j);
            const double x = static_cast<double>(pos[0]), y = static_cast<double>(pos[1]);
            auto rocky = [&](WorldgenMaterial m, double z) { return geology.withRock(m, x, y, z); };
            if (drawnTop(i, j)) material.push_back(rocky(search.land(i, j, surface - 0.5, true), surface - 0.5));
            else material.push_back(rocky(terra::soilLayer(0.5 * search.soil(i, j).cos, search.soil(i, j), true, kNoFace, s, true), surface - 0.5));
            // Its sides: each cell below the top cell by its top point, in
            // runs, as deep as a side can be drawn (to the lowest of its four
            // neighbours' tops, and a skirt's cells below); stone past that,
            // never drawn.
            runs.clear();
            int deepest = 0;
            if (drawnSide(i, j)) {
                const double t = topAt(i, j);
                for (const auto [di, dj] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}})
                    deepest = std::max(deepest, static_cast<int>(std::llround((t - topAt(i + di, j + dj)) / s)) - 1 + kSkirt);
            }
            for (int k = 1; k <= std::min(deepest, 64); ++k) {
                const double z = surface - (k * s + 0.5);
                const WorldgenMaterial m = rocky(search.land(i, j, z, false), z);
                if (!runs.empty() && runs.back().material == m) runs.back().end = static_cast<std::uint16_t>(k);
                else if (runs.size() == static_cast<std::size_t>(kBeneathRuns)) break;  // full: the last run goes on down (the blend can alternate materials)
                else runs.push_back({m, static_cast<std::uint16_t>(k)});
                if (terra::isStone(m)) break;
            }
            if (runs.empty()) runs.push_back({rocky(terra::kStone, surface - 0.5), kRunOpen});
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
    Crust crust(in);
    // Per column of the node: its surface, soil, water, its safe band, and (on land) its
    // cells' materials from the top cell down, by tier 2 (v0.2.42 g2: the
    // surface point nearest each cell and that point's soil; the cell
    // lattice is global, so a column's cells sit at the same depths below
    // its top in every node), for the levels the box holds; deeper than
    // kLevels below the top, stone.
    SurfaceSearch search(in, c, s);
    Geology geology(in);  // v0.2.43: each stone and gravel cell's rock
    std::array<double, kChunkSize> xs{}, ys{};
    for (int t = 0; t < kChunkSize; ++t) {
        xs[static_cast<std::size_t>(t)] = static_cast<double>(caves.position(t + kApronSamples, 0, 0)[0]);
        ys[static_cast<std::size_t>(t)] = static_cast<double>(caves.position(0, t + kApronSamples, 0)[1]);
    }
    constexpr int kLevels = 16;
    struct Column {
        double surface, zTop;  // zTop: the top cell's (the surface in it)
        double band;           // the safe band, along the normal (v0.2.42 g3: per column)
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
            col.band = crust.band(si, sj);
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
                    m = terra::material(top, false, col.surface, terra::kCaveWaterDepth);  // above the surface: air (or water)
                } else {
                    const double dn = d * col.soil.cos;
                    // Within the safe band solid whatever the caves (not
                    // sampled there, compose.cpp); below it, by the caves.
                    const bool solid =
                        dn < col.band || crust.strength(i + kApron2D, j + kApron2D, z) +
                                                 static_cast<double>(caves.at(i + kApronSamples, j + kApronSamples, k + kApronSamples)) >
                                             0.0;
                    if (!solid) {
                        m = terra::material(top, false, col.surface, terra::kCaveWaterDepth);
                    } else if (col.land) {
                        const auto level = static_cast<std::int64_t>(std::llround((col.zTop - z) / s));
                        m = level < kLevels ? col.level[static_cast<std::size_t>(level)] : terra::kStone;
                        if (m == terra::kStone || m == terra::kGravel)
                            m = geology.withRock(m, xs[static_cast<std::size_t>(i)], ys[static_cast<std::size_t>(j)], top);
                    } else {
                        // Under the sea: gravel by depth (the layers in
                        // cells, design/crust.md, worldgen/crust-levels-of-detail),
                        // the sea's mixed gravel (v0.2.43); the rock below it.
                        const double dm = std::max(0.0, col.surface - top) * col.soil.cos;
                        m = terra::soilLayer(dm, col.soil, false, std::numeric_limits<double>::infinity(), s, col.surface <= z + s);
                        m = m == terra::kGravel ? terra::kGravelMixed
                                                : geology.withRock(m, xs[static_cast<std::size_t>(i)], ys[static_cast<std::size_t>(j)], top);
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
    // The density at a sample, as the cells' solidity reads it (positive:
    // solid; the caves 0 where not sampled, the safe band, solid anyway;
    // v0.2.42 g3: the crust's).
    Crust crust(in);
    auto density = [&](int si, int sj, int sk) {  // the caves grid's indices
        const int ti = si + kApronOffset, tj = sj + kApronOffset;  // the 2D grids'
        return crust.density(ti, tj, static_cast<double>(caves.position(si, sj, sk)[2]), static_cast<double>(caves.at(si, sj, sk)));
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
                if ((c.at(ti, tj) - z) * crust.cos(ti, tj) < crust.band(ti, tj)) continue;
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

std::vector<std::uint8_t> shellSolidity(const TerrainInputs& in) {
    const Grid& caves = required(in, kCaves);
    const Columns c = columns(in);
    Crust crust(in);
    constexpr int side = kChunkSize + 2;
    std::vector<std::uint8_t> out(static_cast<std::size_t>(side * side * side), 0);
    std::vector<double> cosines(static_cast<std::size_t>(side * side));
    for (int j = -1; j <= kChunkSize; ++j)
        for (int i = -1; i <= kChunkSize; ++i) cosines[static_cast<std::size_t>((i + 1) + side * (j + 1))] = soilAt(in, i + kApron2D, j + kApron2D).cos;
    for (int k = -1; k <= kChunkSize; ++k) {
        const double z = static_cast<double>(caves.position(0, 0, k + kApronSamples)[2]);
        for (int j = -1; j <= kChunkSize; ++j)
            for (int i = -1; i <= kChunkSize; ++i) {
                const bool inside = i >= 0 && j >= 0 && k >= 0 && i < kChunkSize && j < kChunkSize && k < kChunkSize;
                if (inside) continue;
                const int si = i + kApron2D, sj = j + kApron2D;
                const double d = c.at(si, sj) - z;
                if (d <= 0.0) continue;
                // forEachCell's solidity, at the cell across the node's face.
                const double dn = d * cosines[static_cast<std::size_t>((i + 1) + side * (j + 1))];
                const bool solid = dn < crust.band(si, sj) ||
                                   crust.strength(si, sj, z) + static_cast<double>(caves.at(i + kApronSamples, j + kApronSamples, k + kApronSamples)) > 0.0;
                out[static_cast<std::size_t>((i + 1) + side * ((j + 1) + side * (k + 1)))] = solid ? 1 : 0;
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
