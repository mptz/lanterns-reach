// One worldwide noise field per octave (lattice.h): the scalar preparation
// of a box's points (anchors, offsets) and of who owns its corners, then the
// kernels (lattice_simd.inl).

#include "noise/lattice.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <mutex>
#include <vector>

#include <FastSIMD/DispatchClass.h>

#include "fatal.h"
#include "noise/lattice_kernels.h"
#include "profiling.h"

namespace noise {
namespace {

using detail::kNoBoundary;
using detail::kOwnP;
using detail::kOwnQ;
using detail::kPad;
using detail::kSpan;
using detail::Ownership;

constexpr double kRoot3 = 1.7320508075688772935274463415059;
constexpr double kF2 = (kRoot3 - 1.0) / 2.0;  // 2D skew
constexpr double kG2 = (3.0 - kRoot3) / 6.0;  // 2D unskew

std::atomic<SimdLevel> gForcedLevel{SimdLevel::Best};

FastSIMD::FeatureSet featureSet(SimdLevel l) {
    switch (l) {
        case SimdLevel::SSE2: return FastSIMD::FeatureSet::SSE2;
        case SimdLevel::SSE41: return FastSIMD::FeatureSet::SSE41;
        case SimdLevel::AVX2: return FastSIMD::FeatureSet::AVX2;
        case SimdLevel::AVX512: return FastSIMD::FeatureSet::AVX512;
        default: return FastSIMD::FeatureSet::Max;
    }
}

// The kernels at a level, made once (stateless, shared by every thread).
const detail::Kernels& kernels(SimdLevel level) {
    static std::array<std::unique_ptr<detail::Kernels>, 5> made;
    static std::array<std::once_flag, 5> once;
    const auto k = static_cast<std::size_t>(level);
    std::call_once(once[k], [&] { made[k].reset(FastSIMD::NewDispatchClass<detail::Kernels>(featureSet(level))); });
    FATAL_UNLESS(made[k] != nullptr, "noise: no kernels for a SIMD level");
    return *made[k];
}

std::int64_t floorDiv(std::int64_t a, std::int64_t b) { return a / b - ((a % b != 0) && ((a < 0) != (b < 0)) ? 1 : 0); }
std::int64_t floorToInt(double v) { return static_cast<std::int64_t>(std::floor(v)); }
std::int32_t toIndex(std::int64_t v) {
    FATAL_UNLESS(v > -(std::int64_t{1} << 30) && v < (std::int64_t{1} << 30), "noise: a lattice index past what the kernels hold");
    return static_cast<std::int32_t>(v);
}
std::int64_t roundUp(std::size_t n) { return static_cast<std::int64_t>((n + kPad - 1) / kPad * kPad); }

// Per thread, the kernel's padded inputs and output.
struct Scratch {
    std::vector<float> x, y, z, out;
    std::vector<std::int32_t> ai, aj, ak;
    void size(std::size_t n, bool threeD) {
        const auto p = static_cast<std::size_t>(roundUp(n));
        x.assign(p, 0.0f);
        y.assign(p, 0.0f);
        out.assign(p, 0.0f);
        ai.assign(p, 0);
        aj.assign(p, 0);
        if (threeD) {
            z.assign(p, 0.0f);
            ak.assign(p, 0);
        }
    }
};

}  // namespace

bool simdLevelAvailable(SimdLevel level) {
    if (level == SimdLevel::Best) return true;
    const auto have = static_cast<std::uint32_t>(FastSIMD::DetectCpuMaxFeatureSet());
    const auto want = static_cast<std::uint32_t>(featureSet(level));
    return (have & want) == want;
}

const char* simdLevelName(SimdLevel level) {
    switch (level) {
        case SimdLevel::Best: return "best";
        case SimdLevel::SSE2: return "sse2";
        case SimdLevel::SSE41: return "sse41";
        case SimdLevel::AVX2: return "avx2";
        case SimdLevel::AVX512: return "avx512";
    }
    return "?";
}

std::optional<SimdLevel> simdLevelNamed(std::string_view name) {
    for (const SimdLevel l : {SimdLevel::Best, SimdLevel::SSE2, SimdLevel::SSE41, SimdLevel::AVX2, SimdLevel::AVX512})
        if (name == simdLevelName(l)) return l;
    return std::nullopt;
}

void forceSimdLevel(SimdLevel level) {
    FATAL_UNLESS(simdLevelAvailable(level), "noise: a SIMD level forced that this CPU doesn't have");
    gForcedLevel.store(level);
}

SimdLevel forcedSimdLevel() { return gForcedLevel.load(); }

std::int64_t Regions::at(double c) const { return floorDiv(floorToInt(c) - offset, spacing); }

double reach(Kind k) {
    switch (k) {
        case Kind::Simplex2: return std::sqrt(0.5);
        case Kind::SuperSimplex2: return std::sqrt(2.0 / 3.0);
        case Kind::Simplex3: return std::sqrt(0.6);
    }
    return 1.0;
}

double regionPad(Kind k, double frequency) { return (reach(k) + 1.0 / 1024.0) / frequency + 1.0; }

std::size_t evaluate(const Octave& octave, const Regions& regions, const SeedOf& seedOf, std::span<const double> xs,
                     std::span<const double> ys, std::span<const double> zs, std::span<const int> zCount, std::span<float> out,
                     SimdLevel level) {
    ZoneScopedN("noise.evaluate");
    if (level == SimdLevel::Best) level = gForcedLevel.load(std::memory_order_relaxed);
    const bool threeD = is3D(octave.kind);
    const std::size_t nx = xs.size(), ny = ys.size(), nz = threeD ? zs.size() : 1;
    FATAL_UNLESS(zCount.empty() || zCount.size() == nx * ny, "noise: a z count per column of another grid");
    FATAL_UNLESS(threeD || zs.size() <= 1, "noise: a 2D octave at more than one z");
    int mantissa = 0;
    FATAL_UNLESS(std::frexp(octave.frequency, &mantissa) == 0.5 && octave.frequency > 0.0, "noise: a frequency that isn't a power of two");
    FATAL_UNLESS(regions.spacing > 0, "noise: key regions of no size");
    std::size_t m = 0;
    for (std::size_t j = 0; j < ny; ++j)
        for (std::size_t i = 0; i < nx; ++i) m += zCount.empty() ? nz : static_cast<std::size_t>(std::clamp<int>(zCount[i + nx * j], 0, static_cast<int>(nz)));
    if (m == 0 || nx == 0 || ny == 0 || (threeD && zs.empty())) return 0;
    FATAL_UNLESS(out.size() >= m, "noise: fewer values than points");
    const double f = octave.frequency;
    const std::array<std::span<const double>, 3> axes{xs, ys, threeD ? zs : std::span<const double>()};
    const std::size_t dims = threeD ? 3 : 2;

    // Who owns the corners: the regions within the kernel's reach of the
    // box's points, on each axis, with a margin past the 2D line's drift
    // (lattice_kernels.h), so where an axis has one region no corner that
    // contributes lies past its boundary. The kernels take at most 2 regions
    // an axis; a box across more is split (below).
    Ownership own;
    std::array<std::int64_t, 3> r0{0, 0, 0}, r1{0, 0, 0};
    const double pad = regionPad(octave.kind, f);
    for (std::size_t a = 0; a < dims; ++a) {
        const auto [lo, hi] = std::minmax_element(axes[a].begin(), axes[a].end());
        r0[a] = regions.at(*lo - pad);
        r1[a] = regions.at(*hi + pad);
    }
    // A box across more than 2 regions on an axis (a coarse octave over a
    // large node): split it through the middle of its second region (the
    // margin is far less than half a region, so each part takes fewer), each
    // part evaluated alone (the same bits: a point's value doesn't depend on
    // its box), and the parts' values put back in this grid's order.
    for (std::size_t a = 0; a < dims; ++a) {
        if (r1[a] - r0[a] <= 1) continue;
        FATAL_UNLESS(pad < 0.25 * static_cast<double>(regions.spacing), "noise: a kernel margin near half a key region");
        const double cut = static_cast<double>(regions.offset + (r0[a] + 1) * regions.spacing) + 0.5 * static_cast<double>(regions.spacing);
        std::vector<std::uint8_t> side;  // per coordinate on axis a: 1 past the cut
        std::array<std::vector<double>, 2> part;
        for (const double c : axes[a]) {
            side.push_back(c >= cut ? 1 : 0);
            part[side.back()].push_back(c);
        }
        FATAL_UNLESS(!part[0].empty() && !part[1].empty(), "noise: a box split with an empty side");
        const std::size_t na = axes[a].size();
        if (a == 2 && !zCount.empty())
            for (std::size_t k = 1; k < na; ++k)
                FATAL_UNLESS(side[k] >= side[k - 1], "noise: a z count over z coordinates out of order");
        std::array<std::vector<float>, 2> got;
        for (int p = 0; p < 2; ++p) {
            std::array<std::span<const double>, 3> sub = axes;
            sub[a] = part[static_cast<std::size_t>(p)];
            const std::size_t sx = sub[0].size(), sy = sub[1].size();
            std::vector<int> counts;
            if (!zCount.empty()) {
                const int below = static_cast<int>(part[0].size());
                for (std::size_t j = 0; j < ny; ++j) {
                    if (a == 1 && side[j] != p) continue;
                    for (std::size_t i = 0; i < nx; ++i) {
                        if (a == 0 && side[i] != p) continue;
                        const int c = zCount[i + nx * j];
                        counts.push_back(a != 2 ? c : p == 0 ? std::min(c, below) : std::max(c - below, 0));
                    }
                }
                FATAL_UNLESS(counts.size() == sx * sy, "noise: a split's z counts of another grid");
            }
            got[static_cast<std::size_t>(p)].resize(sx * sy * (threeD ? sub[2].size() : 1));
            const std::size_t made =
                evaluate(octave, regions, seedOf, sub[0], sub[1], threeD ? sub[2] : zs, counts, got[static_cast<std::size_t>(p)], level);
            got[static_cast<std::size_t>(p)].resize(made);
        }
        std::array<std::size_t, 2> next{0, 0};
        std::size_t at = 0;
        for (std::size_t k = 0; k < nz; ++k)
            for (std::size_t j = 0; j < ny; ++j)
                for (std::size_t i = 0; i < nx; ++i) {
                    if (!zCount.empty() && static_cast<int>(k) >= zCount[i + nx * j]) continue;
                    const std::size_t p = side[a == 0 ? i : a == 1 ? j : k];
                    FATAL_UNLESS(next[p] < got[p].size(), "noise: a split's part with fewer values than its points");
                    out[at++] = got[p][next[p]++];
                }
        FATAL_UNLESS(at == m && next[0] == got[0].size() && next[1] == got[1].size(), "noise: a split's values not all placed");
        return m;
    }
    // A seed per owner index (rx + 2 ry + 4 rz), each region asked once.
    {
        std::array<std::int32_t, 8> got{};
        std::array<bool, 8> asked{};
        for (int k = 0; k < 8; ++k) {
            const int bx = (k & 1) && r1[0] > r0[0] ? 1 : 0, by = (k & 2) && r1[1] > r0[1] ? 1 : 0, bz = (k & 4) && r1[2] > r0[2] ? 1 : 0;
            const int key = bx + 2 * by + 4 * bz;
            if (!asked[static_cast<std::size_t>(key)]) {
                got[static_cast<std::size_t>(key)] = seedOf(r0[0] + bx, r0[1] + by, threeD ? r0[2] + bz : 0);
                asked[static_cast<std::size_t>(key)] = true;
            }
            own.seeds[k] = got[static_cast<std::size_t>(key)];
        }
    }

    // Each point's anchor (its block's, from the point alone) and offset.
    thread_local Scratch s;
    s.size(m, threeD);
    std::array<std::int64_t, 3> amin{std::numeric_limits<std::int64_t>::max(), std::numeric_limits<std::int64_t>::max(),
                                     std::numeric_limits<std::int64_t>::max()};
    std::array<std::int64_t, 3> amax{std::numeric_limits<std::int64_t>::min(), std::numeric_limits<std::int64_t>::min(),
                                     std::numeric_limits<std::int64_t>::min()};
    auto note = [&](int a, std::int64_t v) {
        amin[static_cast<std::size_t>(a)] = std::min(amin[static_cast<std::size_t>(a)], v);
        amax[static_cast<std::size_t>(a)] = std::max(amax[static_cast<std::size_t>(a)], v);
    };
    if (threeD) {
        // Blocks 3 cells across: an anchor's unskewed position is 3 × its
        // block on each axis, its skewed indices 4 bx + by + bz (and turns),
        // and an offset is exact (a dyadic position less an integer).
        std::array<std::vector<std::int64_t>, 3> block;
        std::array<std::vector<float>, 3> off;
        for (int a = 0; a < 3; ++a)
            for (const double c : axes[static_cast<std::size_t>(a)]) {
                const double p = c * f;
                const std::int64_t b = floorDiv(floorToInt(p), 3);
                block[static_cast<std::size_t>(a)].push_back(b);
                off[static_cast<std::size_t>(a)].push_back(static_cast<float>(p - 3.0 * static_cast<double>(b)));
            }
        std::size_t at = 0;
        for (std::size_t k = 0; k < nz; ++k)
            for (std::size_t j = 0; j < ny; ++j)
                for (std::size_t i = 0; i < nx; ++i) {
                    if (!zCount.empty() && static_cast<int>(k) >= zCount[i + nx * j]) continue;
                    const std::int64_t bx = block[0][i], by = block[1][j], bz = block[2][k];
                    const std::int64_t a3[3] = {4 * bx + by + bz, bx + 4 * by + bz, bx + by + 4 * bz};
                    for (int a = 0; a < 3; ++a) note(a, a3[a]);
                    s.x[at] = off[0][i];
                    s.y[at] = off[1][j];
                    s.z[at] = off[2][k];
                    s.ai[at] = toIndex(a3[0]);
                    s.aj[at] = toIndex(a3[1]);
                    s.ak[at] = toIndex(a3[2]);
                    ++at;
                }
    } else {
        // Blocks one cell across, anchored at the lattice point found from
        // the block's corner (its skewed position, floored).
        std::array<std::vector<std::int64_t>, 2> block;
        std::array<std::vector<double>, 2> pos;
        for (int a = 0; a < 2; ++a)
            for (const double c : axes[static_cast<std::size_t>(a)]) {
                const double p = c * f;
                pos[static_cast<std::size_t>(a)].push_back(p);
                block[static_cast<std::size_t>(a)].push_back(floorToInt(p));
            }
        const std::int64_t bx0 = *std::min_element(block[0].begin(), block[0].end());
        const std::int64_t by0 = *std::min_element(block[1].begin(), block[1].end());
        const auto wx = static_cast<std::size_t>(*std::max_element(block[0].begin(), block[0].end()) - bx0 + 1);
        const auto wy = static_cast<std::size_t>(*std::max_element(block[1].begin(), block[1].end()) - by0 + 1);
        FATAL_UNLESS(wx <= 4096 && wy <= 4096, "noise: a box spanning too many lattice cells");
        struct Anchor {
            std::int64_t a, b;
            double ux, uy;
        };
        thread_local std::vector<Anchor> anchors;
        anchors.assign(wx * wy, Anchor{});
        std::vector<bool> made(wx * wy, false);
        auto anchorOf = [&](std::int64_t bx, std::int64_t by) -> const Anchor& {
            const std::size_t k = static_cast<std::size_t>(bx - bx0) + wx * static_cast<std::size_t>(by - by0);
            if (!made[k]) {
                const double cx = static_cast<double>(bx), cy = static_cast<double>(by);
                const double skew = kF2 * (cx + cy);
                const std::int64_t a = floorToInt(cx + skew), b = floorToInt(cy + skew);
                const double t = kG2 * static_cast<double>(a + b);
                anchors[k] = {a, b, static_cast<double>(a) - t, static_cast<double>(b) - t};
                made[k] = true;
            }
            return anchors[k];
        };
        std::size_t at = 0;
        for (std::size_t j = 0; j < ny; ++j)
            for (std::size_t i = 0; i < nx; ++i) {
                if (!zCount.empty() && zCount[i + nx * j] < 1) continue;
                const Anchor& an = anchorOf(block[0][i], block[1][j]);
                note(0, an.a);
                note(1, an.b);
                s.x[at] = static_cast<float>(pos[0][i] - an.ux);
                s.y[at] = static_cast<float>(pos[1][j] - an.uy);
                s.ai[at] = toIndex(an.a);
                s.aj[at] = toIndex(an.b);
                ++at;
            }
    }

    // The owner tests' thresholds (lattice_kernels.h, Ownership), exact in
    // 128-bit integers from the box's origin; corners lie within a few cells
    // of their points' anchors.
    [[maybe_unused]] bool across = false;  // (the profiling text)
    for (std::size_t a = 0; a < dims; ++a) {
        const std::int64_t lo = amin[a] - 8, hi = amax[a] + 12;
        FATAL_UNLESS(hi - lo < kSpan, "noise: a box's corners spanning more than the owner tests hold");
        own.origin[a] = toIndex(lo);
    }
    for (std::size_t a = 0; a < dims; ++a) {
        if (r1[a] == r0[a]) continue;
        across = true;
        // The boundary in lattice cells, β = W × f, as W × 2^e exactly.
        const std::int64_t w = regions.offset + r1[a] * regions.spacing;
        int e = 0;
        (void)std::frexp(f, &e);
        e -= 1;  // f = 2^e
        // ceil(m × β) for an integer m.
        auto ceilTimes = [&](__int128 m) -> __int128 {
            const __int128 v = m * static_cast<__int128>(w);
            if (e >= 0) return v << e;
            const __int128 d = static_cast<__int128>(1) << (-e);
            return v >= 0 ? (v + d - 1) / d : -((-v) / d);
        };
        const __int128 i0 = own.origin[0], j0 = own.origin[1], k0 = own.origin[2];
        __int128 t = 0;
        if (threeD) {
            const __int128 c[3] = {i0, j0, k0};
            t = ceilTimes(6) - (6 * c[a] - (i0 + j0 + k0));
        } else {
            const __int128 c = a == 0 ? i0 : j0;
            t = ceilTimes(kOwnQ) - (static_cast<__int128>(kOwnQ) * c - static_cast<__int128>(kOwnP) * (i0 + j0));
        }
        FATAL_UNLESS(t > -(static_cast<__int128>(1) << 31) && t < kNoBoundary, "noise: an owner threshold past what the kernels hold");
        own.t[a] = static_cast<std::int32_t>(t);
    }

#ifdef TRACY_ENABLE
    {
        // For the measurement's reading of a capture (tracy-csvexport -u):
        // kind, points, and whether the box is across a boundary.
        char text[48];
        const int len = std::snprintf(text, sizeof text, "%s %zu %s",
                                      octave.kind == Kind::Simplex2        ? "simplex2"
                                      : octave.kind == Kind::SuperSimplex2 ? "supersimplex2"
                                                                           : "simplex3",
                                      m, across ? "across" : "inside");
        ZoneText(text, static_cast<std::size_t>(len));
    }
#endif
    const detail::Kernels& k = kernels(level);
    const auto n = static_cast<std::size_t>(roundUp(m));
    {
        ZoneScopedN("noise.kernel");
        switch (octave.kind) {
            case Kind::Simplex2: k.simplex2(own, n, s.x.data(), s.y.data(), s.ai.data(), s.aj.data(), s.out.data()); break;
            case Kind::SuperSimplex2: k.superSimplex2(own, n, s.x.data(), s.y.data(), s.ai.data(), s.aj.data(), s.out.data()); break;
            case Kind::Simplex3:
                k.simplex3(own, n, s.x.data(), s.y.data(), s.z.data(), s.ai.data(), s.aj.data(), s.ak.data(), s.out.data());
                break;
        }
    }
    std::copy(s.out.begin(), s.out.begin() + static_cast<std::ptrdiff_t>(m), out.begin());
    return m;
}

double evaluate(const Octave& octave, const Regions& regions, const SeedOf& seedOf, const glm::dvec3& p, SimdLevel level) {
    float v = 0.0f;
    const double x = p.x, y = p.y, z = is3D(octave.kind) ? p.z : 0.0;
    (void)evaluate(octave, regions, seedOf, std::span<const double>(&x, 1), std::span<const double>(&y, 1),
                   std::span<const double>(&z, 1), {}, std::span<float>(&v, 1), level);
    return static_cast<double>(v);
}

}  // namespace noise
