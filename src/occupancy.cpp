// A made node's occupancy (occupancy.h).

#include "occupancy.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "cartographer/terra_toy.h"

namespace occupancy {

namespace {
bool solidMaterial(cartographer::WorldgenMaterial m) { return m != cartographer::kWorldgenAir && !cartographer::terra::isWater(m); }
}  // namespace

Grid build(const Brick<cartographer::WorldgenMaterial>& b) {
    Grid g;
    if (const auto* u = dynamic_cast<const UniformBrick<cartographer::WorldgenMaterial>*>(&b)) {
        if (solidMaterial(u->state())) g.bits.fill(~std::uint64_t{0});
        return g;
    }
    const auto* p = dynamic_cast<const PaletteBrick<cartographer::WorldgenMaterial>*>(&b);
    if (!p) {  // another kind of Brick: cell by cell
        for (int z = 0; z < kSide; ++z)
            for (int y = 0; y < kSide; ++y)
                for (int x = 0; x < kSide; ++x) {
                    bool any = false;
                    for (int k = 0; k < 8 && !any; ++k)
                        any = solidMaterial(b.at(static_cast<std::uint32_t>(brickCellIndex(2 * x + (k & 1), 2 * y + ((k >> 1) & 1), 2 * z + (k >> 2)))));
                    if (any) g.set(x, y, z);
                }
        return g;
    }
    // Per palette entry once, then the index stream.
    std::vector<char> solid(p->entries());
    for (std::uint32_t i = 0; i < p->entries(); ++i) solid[i] = solidMaterial(p->entry(i)) ? 1 : 0;
    std::vector<std::uint32_t> index(kBrickCells);
    p->exportIndices(index.data());
    for (int z = 0; z < kSide; ++z)
        for (int y = 0; y < kSide; ++y)
            for (int x = 0; x < kSide; ++x) {
                bool any = false;
                for (int k = 0; k < 8 && !any; ++k)
                    any = solid[index[brickCellIndex(2 * x + (k & 1), 2 * y + ((k >> 1) & 1), 2 * z + (k >> 2))]] != 0;
                if (any) g.set(x, y, z);
            }
    return g;
}

bool blocked(const Grid& g, const glm::dvec3& a, const glm::dvec3& b) {
    // Clip the segment a + s·(b − a), s in [0, 1], to the grid's box [0, 32]³.
    const glm::dvec3 d = b - a;
    double s0 = 0.0, s1 = 1.0;
    for (int ax = 0; ax < 3; ++ax) {
        if (d[ax] == 0.0) {
            if (a[ax] < 0.0 || a[ax] > kSide) return false;  // parallel to the slab, outside it
            continue;
        }
        double lo = (0.0 - a[ax]) / d[ax], hi = (kSide - a[ax]) / d[ax];
        if (lo > hi) std::swap(lo, hi);
        s0 = std::max(s0, lo);
        s1 = std::min(s1, hi);
        if (s0 > s1) return false;  // misses the box
    }
    // Amanatides and Woo over the blocks, from the clipped start to its end.
    const glm::dvec3 p = a + d * s0;
    int cell[3], step[3];
    double tMax[3], tDelta[3];
    for (int ax = 0; ax < 3; ++ax) {
        cell[ax] = std::clamp(static_cast<int>(std::floor(p[ax])), 0, kSide - 1);
        const double da = d[ax] * (s1 - s0);  // the extent along the axis
        if (da > 0.0) {
            step[ax] = 1;
            tDelta[ax] = 1.0 / da;
            tMax[ax] = (cell[ax] + 1 - p[ax]) / da;
        } else if (da < 0.0) {
            step[ax] = -1;
            tDelta[ax] = -1.0 / da;
            tMax[ax] = (p[ax] - cell[ax]) / -da;
        } else {
            step[ax] = 0;
            tDelta[ax] = tMax[ax] = INFINITY;
        }
    }
    for (;;) {
        if (g.solid(cell[0], cell[1], cell[2])) return true;
        const int ax = tMax[0] < tMax[1] ? (tMax[0] < tMax[2] ? 0 : 2) : (tMax[1] < tMax[2] ? 1 : 2);
        if (tMax[ax] > 1.0) return false;  // the segment ends in this block
        cell[ax] += step[ax];
        if (cell[ax] < 0 || cell[ax] >= kSide) return false;
        tMax[ax] += tDelta[ax];
    }
}

}  // namespace occupancy
