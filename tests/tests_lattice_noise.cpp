// Tests: one worldwide noise field per octave (src/noise/lattice.h;
// versions.md v0.2.16 step d, the baseline). Registered through
// beacon_tests.cpp.

#include "test_support.h"

#include <cmath>
#include <cstdint>
#include <vector>

#include "noise/lattice.h"

namespace {

using noise::Kind;
using noise::Octave;
using noise::Regions;
using noise::SimdLevel;

constexpr Kind kKinds[] = {Kind::Simplex2, Kind::SuperSimplex2, Kind::Simplex3};
const char* kindName(Kind k) { return k == Kind::Simplex2 ? "Simplex 2D" : k == Kind::SuperSimplex2 ? "SuperSimplex 2D" : "Simplex 3D"; }

// The near tier's grid (seed_keys.h), and a seed per region from a mix of
// its indices, with one region's seed replaceable.
const Regions kNear{std::int64_t{1} << 13, 3011};
struct Seeds {
    std::int64_t changedX = INT64_MIN, changedY = 0, changedZ = 0;
    std::int32_t salt = 0;
    std::int32_t operator()(std::int64_t x, std::int64_t y, std::int64_t z) const {
        std::uint64_t h = static_cast<std::uint64_t>(x) * 0x9E3779B97F4A7C15ull ^ static_cast<std::uint64_t>(y) * 0xC2B2AE3D27D4EB4Full ^
                          static_cast<std::uint64_t>(z) * 0x165667B19E3779F9ull;
        h ^= h >> 31;
        h *= 0xBF58476D1CE4E5B9ull;
        h ^= h >> 29;
        const auto s = static_cast<std::int32_t>(h);
        return x == changedX && y == changedY && z == changedZ ? s ^ salt : s;
    }
};

// A grid of n points an axis from `from`, `step` apart (z one point for 2D).
struct Grid {
    std::vector<double> xs, ys, zs;
};
Grid grid(Kind k, glm::dvec3 from, double step, int n) {
    Grid g;
    for (int i = 0; i < n; ++i) {
        g.xs.push_back(from.x + step * i);
        g.ys.push_back(from.y + step * i);
        g.zs.push_back(noise::is3D(k) ? from.z + step * i : 0.0);
    }
    if (!noise::is3D(k)) g.zs.resize(1);
    return g;
}
std::vector<float> run(Kind k, double f, const Grid& g, const Seeds& seeds, SimdLevel level = SimdLevel::Best) {
    std::vector<float> out(g.xs.size() * g.ys.size() * g.zs.size());
    const std::size_t m = noise::evaluate({k, f}, kNear, seeds, g.xs, g.ys, g.zs, {}, out, level);
    CHECK(m == out.size());
    return out;
}
bool same(const std::vector<float>& a, const std::vector<float>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::bit_cast<std::uint32_t>(a[i]) != std::bit_cast<std::uint32_t>(b[i])) return false;
    return true;
}

// Places to sample: the origin's region, one straddling a boundary on every
// axis (3011 + 2¹³ = 11203), and far out (about 10⁹ units).
const glm::dvec3 kPlaces[] = {{500.25, -700.5, 120.0}, {11203.0 - 40.0, 11203.0 - 40.0, 11203.0 - 40.0},
                              {987654321.5, -876543210.25, 1234.0}};

// Every SIMD level gives the same bits, at one seed and per corner.
void testLevels() {
    const Seeds seeds;
    bool ok = true;
    for (const Kind k : kKinds)
        for (const glm::dvec3& p : kPlaces) {  // the second across a boundary on every axis
            const Grid g = grid(k, p, 1.0, noise::is3D(k) ? 23 : 69);
            const std::vector<float> best = run(k, 1.0 / 16.0, g, seeds);
            for (const SimdLevel l : {SimdLevel::SSE2, SimdLevel::SSE41, SimdLevel::AVX2, SimdLevel::AVX512})
                if (noise::simdLevelAvailable(l)) ok = ok && same(best, run(k, 1.0 / 16.0, g, seeds, l));
        }
    CHECK(ok);
}

// A point has the same bits in every box: grids overlapping by a part, on
// either side of a boundary, and a lone point.
void testBoxIndependence() {
    const Seeds seeds;
    bool ok = true;
    for (const Kind k : kKinds)
        for (const glm::dvec3& p : kPlaces) {
            const int n = noise::is3D(k) ? 15 : 40;
            const double step = 3.0;
            const Grid a = grid(k, p, step, n);
            const Grid b = grid(k, p + glm::dvec3(step * 7, step * 7, noise::is3D(k) ? step * 7 : 0.0), step, n);
            const std::vector<float> va = run(k, 1.0 / 32.0, a, seeds), vb = run(k, 1.0 / 32.0, b, seeds);
            const std::size_t nz = a.zs.size();
            for (std::size_t z = 7; z < nz; ++z)
                for (std::size_t y = 7; y < a.ys.size(); ++y)
                    for (std::size_t x = 7; x < a.xs.size(); ++x) {
                        const std::size_t ia = x + a.xs.size() * (y + a.ys.size() * z);
                        const std::size_t zb = noise::is3D(k) ? z - 7 : 0;
                        const std::size_t ib = (x - 7) + b.xs.size() * ((y - 7) + b.ys.size() * zb);
                        ok = ok && std::bit_cast<std::uint32_t>(va[ia]) == std::bit_cast<std::uint32_t>(vb[ib]);
                    }
            // A lone point: the grid's corner.
            const double lone = noise::evaluate({k, 1.0 / 32.0}, kNear, seeds, {a.xs[9], a.ys[9], noise::is3D(k) ? a.zs[9] : 0.0});
            const std::size_t at = 9 + a.xs.size() * (9 + a.ys.size() * (noise::is3D(k) ? 9 : 0));
            ok = ok && static_cast<float>(lone) == va[at];
        }
    CHECK(ok);
}

// A box across a boundary decides its corners as boxes inside one region
// (whose owner tests find no boundary) take them: across the boundary on
// every axis, the points well inside either region have the same bits as
// in a box holding only them.
void testOwnershipAcross() {
    const Seeds seeds;
    bool ok = true;
    const double w = 11203.0;  // a boundary on every axis (kNear)
    for (const Kind k : kKinds) {
        const double f = 1.0 / 8.0, margin = noise::regionPad(k, f) + 1.0;
        const double step = noise::is3D(k) ? 2.0 : 1.0;
        const int n = noise::is3D(k) ? 41 : 121;
        const Grid across = grid(k, {w - step * (n / 2), w - step * (n / 2), w - step * (n / 2)}, step, n);
        const std::vector<float> va = run(k, f, across, seeds);
        for (const int side : {0, 1}) {
            Grid inside;
            std::vector<std::size_t> at[3];
            for (int a = 0; a < 3; ++a) {
                const std::vector<double>& c = a == 0 ? across.xs : a == 1 ? across.ys : across.zs;
                std::vector<double>& to = a == 0 ? inside.xs : a == 1 ? inside.ys : inside.zs;
                for (std::size_t q = 0; q < c.size(); ++q)
                    if ((a == 2 && !noise::is3D(k)) || (side == 0 ? c[q] < w - margin : c[q] >= w + margin)) {
                        to.push_back(c[q]);
                        at[a].push_back(q);
                    }
            }
            const std::vector<float> vi = run(k, f, inside, seeds);
            for (std::size_t z = 0; z < inside.zs.size(); ++z)
                for (std::size_t y = 0; y < inside.ys.size(); ++y)
                    for (std::size_t x = 0; x < inside.xs.size(); ++x) {
                        const std::size_t ia = at[0][x] + across.xs.size() * (at[1][y] + across.ys.size() * at[2][z]);
                        const std::size_t ii = x + inside.xs.size() * (y + inside.ys.size() * z);
                        ok = ok && std::bit_cast<std::uint32_t>(va[ia]) == std::bit_cast<std::uint32_t>(vi[ii]);
                    }
        }
    }
    CHECK(ok);
}

// A box across more than 2 regions on an axis is split (a coarse octave
// over a large node): every point has its bits as evaluated alone, in 2D
// across 3 regions on both axes, and in 3D across 3 on every axis with a z
// count per column (the split on z keeps each column's leading points).
void testSplitBoxes() {
    const Seeds seeds;
    bool ok = true;
    for (const Kind k : kKinds) {
        const bool threeD = noise::is3D(k);
        const double f = 1.0 / 512.0, step = threeD ? 1024.0 : 512.0;
        const int n = threeD ? 20 : 40;  // 19,456 or 19,968 units: 3 or 4 regions of 8,192
        Grid g = grid(k, {3011.0 - 5000.0, 3011.0 - 5000.0, 3011.0 - 5000.0}, step, n);
        std::vector<int> counts;
        if (threeD)
            for (std::size_t c = 0; c < g.xs.size() * g.ys.size(); ++c) counts.push_back(static_cast<int>((c * 7) % (g.zs.size() + 1)));
        std::vector<float> v(g.xs.size() * g.ys.size() * g.zs.size());
        const std::size_t m = noise::evaluate({k, f}, kNear, seeds, g.xs, g.ys, g.zs, counts, v);
        std::size_t at = 0;
        for (std::size_t z = 0; z < g.zs.size(); ++z)
            for (std::size_t y = 0; y < g.ys.size(); ++y)
                for (std::size_t x = 0; x < g.xs.size(); ++x) {
                    if (threeD && static_cast<int>(z) >= counts[x + g.xs.size() * y]) continue;
                    const double lone = noise::evaluate({k, f}, kNear, seeds, {g.xs[x], g.ys[y], g.zs[z]});
                    ok = ok && at < m && static_cast<float>(lone) == v[at];
                    ++at;
                }
        ok = ok && at == m;
    }
    CHECK(ok);
}

// Locality (the security argument, versions.md step d): changing one
// region's seed changes no value farther than the kernel's reach from that
// region, and does change values within it. Across a boundary on x (the
// grid inside one region on y and z).
void testLocality() {
    bool unchangedFar = true, changedNear = false, changedInside = true;
    for (const Kind k : kKinds) {
        const double f = 1.0 / 64.0;  // 64-unit cells: the reach about 50 units
        const double reach = noise::reach(k) / f;
        const double w = 11203.0;  // the boundary between regions 0 and 1 on x
        Grid g;
        for (double x = w - 200.0; x <= w + 200.0; x += 2.5) g.xs.push_back(x);
        for (double y = 5000.0; y <= 5040.0; y += 8.0) g.ys.push_back(y);
        g.zs = noise::is3D(k) ? std::vector<double>{5000.0, 5016.0} : std::vector<double>{0.0};
        const Seeds base;
        Seeds changed = base;
        changed.changedX = 1;
        changed.changedY = 0;
        changed.changedZ = 0;
        changed.salt = 0x5A5A5A5A;
        const std::vector<float> a = run(k, f, g, base), b = run(k, f, g, changed);
        bool near = false;
        for (std::size_t z = 0; z < g.zs.size(); ++z)
            for (std::size_t y = 0; y < g.ys.size(); ++y)
                for (std::size_t x = 0; x < g.xs.size(); ++x) {
                    const std::size_t i = x + g.xs.size() * (y + g.ys.size() * z);
                    const double distance = w - g.xs[x];  // to region 1, x ≥ w
                    const bool differs = std::bit_cast<std::uint32_t>(a[i]) != std::bit_cast<std::uint32_t>(b[i]);
                    if (distance > reach * (1.0 + 1e-9)) unchangedFar = unchangedFar && !differs;
                    if (distance < -reach) changedInside = changedInside && (differs || a[i] == 0.0f);
                    near = near || (std::abs(distance) < reach && differs);
                }
        changedNear = near;
        if (!changedNear) std::printf("  locality: %s changed nothing near the boundary\n", kindName(k));
        CHECK(changedNear);
    }
    CHECK(unchangedFar && changedInside);
}

// The field across a boundary: continuous (no step between neighbouring
// points beyond the noise's steepest slope), and far from the origin as
// smooth as near it (no f32 stepping: at 10⁹ a step of 1/256 of a cell
// still changes the value).
void testContinuityAndPrecision() {
    bool continuous = true, smoothFar = true;
    for (const Kind k : kKinds) {
        const double f = 1.0 / 32.0;
        const double step = 0.125;  // 1/256 of a cell
        for (const glm::dvec3& p : kPlaces) {
            Grid g;
            for (int i = 0; i < 1200; ++i) g.xs.push_back(p.x + step * i);
            g.ys = {p.y};
            g.zs = {noise::is3D(k) ? p.z : 0.0};
            const std::vector<float> v = run(k, f, g, Seeds{});
            int flat = 0;
            for (std::size_t i = 1; i < v.size(); ++i) {
                const double d = std::abs(static_cast<double>(v[i]) - v[i - 1]);
                continuous = continuous && d <= 12.0 * step * f + 1e-6;  // the steepest slope a cell (the old noise measured 8.93)
                flat += v[i] == v[i - 1] ? 1 : 0;
            }
            smoothFar = smoothFar && flat < 12;  // about 1%: where the slope is near zero
        }
    }
    CHECK(continuous && smoothFar);
}

// Values in [−1, 1], spread as noise should be, and a 3D column's first
// zCount points as the full grid's.
void testRangeAndColumns() {
    bool inRange = true;
    for (const Kind k : kKinds) {
        const Grid g = grid(k, {123.0, 456.0, 789.0}, 7.0, noise::is3D(k) ? 30 : 200);
        const std::vector<float> v = run(k, 1.0 / 16.0, g, Seeds{});
        double sum = 0.0, sq = 0.0;
        for (const float x : v) {
            inRange = inRange && std::abs(x) <= 1.0f;
            sum += x;
            sq += static_cast<double>(x) * x;
        }
        const double mean = sum / static_cast<double>(v.size()), sd = std::sqrt(sq / static_cast<double>(v.size()) - mean * mean);
        std::printf("  %s: mean %+.3f, sd %.3f over %zu values\n", kindName(k), mean, sd, v.size());
        CHECK(std::abs(mean) < 0.05 && sd > 0.1 && sd < 0.6);
    }
    CHECK(inRange);
    const Grid g = grid(Kind::Simplex3, {10.0, 20.0, 30.0}, 5.0, 12);
    const std::vector<float> full = run(Kind::Simplex3, 1.0 / 16.0, g, Seeds{});
    std::vector<int> counts(g.xs.size() * g.ys.size());
    for (std::size_t c = 0; c < counts.size(); ++c) counts[c] = static_cast<int>(c % 13);
    std::vector<float> some(full.size());
    const std::size_t m = noise::evaluate({Kind::Simplex3, 1.0 / 16.0}, kNear, Seeds{}, g.xs, g.ys, g.zs, counts, some);
    std::size_t at = 0;
    bool packed = true;
    for (std::size_t z = 0; z < g.zs.size(); ++z)
        for (std::size_t c = 0; c < counts.size(); ++c)
            if (static_cast<int>(z) < counts[c]) packed = packed && some[at++] == full[c + counts.size() * z];
    CHECK(packed && at == m);
}

}  // namespace

void runLatticeNoiseTests() {
    testLevels();
    testBoxIndependence();
    testOwnershipAcross();
    testSplitBoxes();
    testLocality();
    testContinuityAndPrecision();
    testRangeAndColumns();
}
