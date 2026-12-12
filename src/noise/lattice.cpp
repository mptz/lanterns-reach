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

// Per thread, reused buffers that are never cleared: a buffer's contents
// are whatever was last written (each use writes what it reads).
template<typename T>
struct Buffer {
    std::unique_ptr<T[]> p;
    std::size_t cap = 0;
    T* take(std::size_t n) {
        if (n > cap) {
            cap = std::max(n, cap * 2);
            p.reset(new T[cap]);
        }
        return p.get();
    }
};

// The kernel's inputs and output, padded to kPad (the padding zeroed: its
// lanes are computed and dropped).
struct Scratch {
    Buffer<float> x, y, z, out;
    Buffer<std::int32_t> ai, aj, ak;
};

// Per axis, the preparation's working arrays.
struct AxisScratch {
    Buffer<double> pos;
    Buffer<std::int64_t> block;
    Buffer<float> off;
    Buffer<std::uint32_t> slot;  // 2D: the coordinate's block among the axis's distinct blocks
    std::vector<std::int64_t> distinct;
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
    std::size_t m = nx * ny * nz;
    if (!zCount.empty()) {
        m = 0;
        for (const int c : zCount) m += static_cast<std::size_t>(std::clamp<int>(c, 0, static_cast<int>(nz)));
    }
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

    // Each point's anchor (its block's, from the point alone) and offset,
    // into the kernel's arrays. The same f64 arithmetic per point as ever (a
    // point's bits don't depend on this layout); the anchors' ranges, which
    // place the owner tests' origin, found per axis or per anchor (a
    // superset of the points' where z counts drop some). Run a chunk at a
    // time (whole rows, about kChunk points), so the kernel's inputs stay in
    // cache.
    constexpr std::size_t kChunk = 1024;
    thread_local Scratch s;
    thread_local std::array<AxisScratch, 3> ax;
    const std::size_t cap = kChunk + nx + 2 * kPad;
    float* const sx = s.x.take(cap);
    float* const sy = s.y.take(cap);
    float* const sout = s.out.take(cap);
    std::int32_t* const sai = s.ai.take(cap);
    std::int32_t* const saj = s.aj.take(cap);
    float* const sz = threeD ? s.z.take(cap) : nullptr;
    std::int32_t* const sak = threeD ? s.ak.take(cap) : nullptr;
    std::array<std::int64_t, 3> amin{0, 0, 0}, amax{0, 0, 0};

    // The owner tests' thresholds (lattice_kernels.h, Ownership), exact in
    // 128-bit integers from the box's origin; corners lie within a few cells
    // of their points' anchors. Once the anchors' ranges are known.
    [[maybe_unused]] bool across = false;  // (the profiling text)
    auto planOwnership = [&] {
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
            // ceil(q × β) for an integer q.
            auto ceilTimes = [&](__int128 q) -> __int128 {
                const __int128 v = q * static_cast<__int128>(w);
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
        // For the measurement's reading of a capture (tracy-csvexport -u):
        // kind, points, and whether the box is across a boundary.
        char text[48];
        const int len = std::snprintf(text, sizeof text, "%s %zu %s",
                                      octave.kind == Kind::Simplex2        ? "simplex2"
                                      : octave.kind == Kind::SuperSimplex2 ? "supersimplex2"
                                                                           : "simplex3",
                                      m, across ? "across" : "inside");
        ZoneText(text, static_cast<std::size_t>(len));
#endif
    };

    // The kernel over the points filled so far: all of them at the end,
    // else the whole registers' worth, the rest moved to the front.
    const detail::Kernels& kern = kernels(level);
    std::size_t fill = 0, done = 0;
    auto flush = [&](bool last) {
        const std::size_t count = last ? fill : fill / kPad * kPad;
        if (count == 0) return;
        const auto nk = static_cast<std::size_t>(roundUp(count));
        for (std::size_t q = count; q < nk; ++q) {  // the padding: computed and dropped
            sx[q] = sy[q] = 0.0f;
            sai[q] = saj[q] = 0;
            if (threeD) {
                sz[q] = 0.0f;
                sak[q] = 0;
            }
        }
        // Straight into `out` where the whole registers fit in it; else
        // through the scratch.
        float* const to = done + nk <= out.size() ? out.data() + done : sout;
        {
            ZoneScopedN("noise.kernel");
            switch (octave.kind) {
                case Kind::Simplex2: kern.simplex2(own, nk, sx, sy, sai, saj, to); break;
                case Kind::SuperSimplex2: kern.superSimplex2(own, nk, sx, sy, sai, saj, to); break;
                case Kind::Simplex3: kern.simplex3(own, nk, sx, sy, sz, sai, saj, sak, to); break;
            }
        }
        if (to == sout) std::copy(sout, sout + count, out.begin() + static_cast<std::ptrdiff_t>(done));
        done += count;
        const std::size_t rest = fill - count;
        if (rest > 0) {
            std::copy(sx + count, sx + fill, sx);
            std::copy(sy + count, sy + fill, sy);
            std::copy(sai + count, sai + fill, sai);
            std::copy(saj + count, saj + fill, saj);
            if (threeD) {
                std::copy(sz + count, sz + fill, sz);
                std::copy(sak + count, sak + fill, sak);
            }
        }
        fill = rest;
    };

    if (threeD) {
        // Blocks 3 cells across: an anchor's unskewed position is 3 × its
        // block on each axis, its skewed indices 4 bx + by + bz (and turns),
        // and an offset is exact (a dyadic position less an integer).
        std::array<std::int64_t, 3> bmin{}, bmax{};
        for (std::size_t a = 0; a < 3; ++a) {
            std::int64_t* const b = ax[a].block.take(axes[a].size());
            float* const o = ax[a].off.take(axes[a].size());
            bmin[a] = std::numeric_limits<std::int64_t>::max();
            bmax[a] = std::numeric_limits<std::int64_t>::min();
            for (std::size_t t = 0; t < axes[a].size(); ++t) {
                const double p = axes[a][t] * f;
                b[t] = floorDiv(floorToInt(p), 3);
                o[t] = static_cast<float>(p - 3.0 * static_cast<double>(b[t]));
                bmin[a] = std::min(bmin[a], b[t]);
                bmax[a] = std::max(bmax[a], b[t]);
            }
        }
        for (std::size_t a = 0; a < 3; ++a) {
            const std::size_t u = (a + 1) % 3, v = (a + 2) % 3;
            amin[a] = 4 * bmin[a] + bmin[u] + bmin[v];
            amax[a] = 4 * bmax[a] + bmax[u] + bmax[v];
            (void)toIndex(amin[a]);
            (void)toIndex(amax[a]);
        }
        planOwnership();
        const std::int64_t* const bx = ax[0].block.p.get();
        const std::int64_t* const by = ax[1].block.p.get();
        const std::int64_t* const bz = ax[2].block.p.get();
        const float* const ox = ax[0].off.p.get();
        const float* const oy = ax[1].off.p.get();
        const float* const oz = ax[2].off.p.get();
        for (std::size_t k = 0; k < nz; ++k)
            for (std::size_t j = 0; j < ny; ++j) {
                const std::int64_t ci = by[j] + bz[k], cj = 4 * by[j] + bz[k], ck = by[j] + 4 * bz[k];
                const float fy = oy[j], fz = oz[k];
                if (zCount.empty()) {
                    for (std::size_t i = 0; i < nx; ++i) {
                        sx[fill + i] = ox[i];
                        sy[fill + i] = fy;
                        sz[fill + i] = fz;
                        sai[fill + i] = static_cast<std::int32_t>(4 * bx[i] + ci);
                        saj[fill + i] = static_cast<std::int32_t>(bx[i] + cj);
                        sak[fill + i] = static_cast<std::int32_t>(bx[i] + ck);
                    }
                    fill += nx;
                } else {
                    const int* const zc = zCount.data() + nx * j;
                    for (std::size_t i = 0; i < nx; ++i) {
                        if (static_cast<int>(k) >= zc[i]) continue;
                        sx[fill] = ox[i];
                        sy[fill] = fy;
                        sz[fill] = fz;
                        sai[fill] = static_cast<std::int32_t>(4 * bx[i] + ci);
                        saj[fill] = static_cast<std::int32_t>(bx[i] + cj);
                        sak[fill] = static_cast<std::int32_t>(bx[i] + ck);
                        ++fill;
                    }
                }
                if (fill >= kChunk) flush(false);
            }
    } else {
        // Blocks one cell across, anchored at the lattice point found from
        // the block's corner (its skewed position, floored): a table over
        // the blocks the axes use, made at once.
        for (std::size_t a = 0; a < 2; ++a) {
            const std::size_t na = axes[a].size();
            double* const pos = ax[a].pos.take(na);
            std::int64_t* const b = ax[a].block.take(na);
            std::uint32_t* const slot = ax[a].slot.take(na);
            std::vector<std::int64_t>& d = ax[a].distinct;
            d.clear();
            for (std::size_t t = 0; t < na; ++t) {
                pos[t] = axes[a][t] * f;
                b[t] = floorToInt(pos[t]);
                if (d.empty() || d.back() != b[t]) d.push_back(b[t]);
            }
            std::sort(d.begin(), d.end());
            d.erase(std::unique(d.begin(), d.end()), d.end());
            for (std::size_t t = 0; t < na; ++t)
                slot[t] = static_cast<std::uint32_t>(std::lower_bound(d.begin(), d.end(), b[t]) - d.begin());
        }
        const std::size_t dx = ax[0].distinct.size(), dy = ax[1].distinct.size();
        thread_local Buffer<std::int32_t> ta, tb;
        thread_local Buffer<double> tux, tuy;
        std::int32_t* const tA = ta.take(dx * dy);
        std::int32_t* const tB = tb.take(dx * dy);
        double* const tUx = tux.take(dx * dy);
        double* const tUy = tuy.take(dx * dy);
        amin = {std::numeric_limits<std::int64_t>::max(), std::numeric_limits<std::int64_t>::max(), 0};
        amax = {std::numeric_limits<std::int64_t>::min(), std::numeric_limits<std::int64_t>::min(), 0};
        for (std::size_t v = 0; v < dy; ++v)
            for (std::size_t u = 0; u < dx; ++u) {
                const double cx = static_cast<double>(ax[0].distinct[u]), cy = static_cast<double>(ax[1].distinct[v]);
                const double skew = kF2 * (cx + cy);
                const std::int64_t a = floorToInt(cx + skew), b = floorToInt(cy + skew);
                const double t = kG2 * static_cast<double>(a + b);
                const std::size_t e = u + dx * v;
                tA[e] = toIndex(a);
                tB[e] = toIndex(b);
                tUx[e] = static_cast<double>(a) - t;
                tUy[e] = static_cast<double>(b) - t;
                amin[0] = std::min(amin[0], a);
                amax[0] = std::max(amax[0], a);
                amin[1] = std::min(amin[1], b);
                amax[1] = std::max(amax[1], b);
            }
        planOwnership();
        const double* const px = ax[0].pos.p.get();
        const double* const py = ax[1].pos.p.get();
        const std::uint32_t* const ux = ax[0].slot.p.get();
        const std::uint32_t* const uy = ax[1].slot.p.get();
        // Runs of x coordinates in one block (ascending coordinates, as the
        // Cartographer's: one run a block), over which a row's anchor, and
        // so its y offset, is constant.
        thread_local std::vector<std::uint32_t> runs;  // each run's first coordinate; then nx
        runs.clear();
        for (std::size_t i = 0; i < nx; ++i)
            if (i == 0 || ux[i] != ux[i - 1]) runs.push_back(static_cast<std::uint32_t>(i));
        runs.push_back(static_cast<std::uint32_t>(nx));
        for (std::size_t j = 0; j < ny; ++j) {
            const std::size_t row = dx * uy[j];
            const double pj = py[j];
            if (zCount.empty()) {
                float* __restrict const ox = sx + fill;
                float* __restrict const oy = sy + fill;
                std::int32_t* __restrict const oa = sai + fill;
                std::int32_t* __restrict const ob = saj + fill;
                for (std::size_t r = 0; r + 1 < runs.size(); ++r) {
                    const std::size_t i0 = runs[r], i1 = runs[r + 1];
                    const std::size_t e = row + ux[i0];
                    const double cx = tUx[e];
                    const float fy = static_cast<float>(pj - tUy[e]);
                    const std::int32_t a = tA[e], b = tB[e];
                    for (std::size_t i = i0; i < i1; ++i) {
                        ox[i] = static_cast<float>(px[i] - cx);
                        oy[i] = fy;
                        oa[i] = a;
                        ob[i] = b;
                    }
                }
                fill += nx;
            } else {
                for (std::size_t i = 0; i < nx; ++i) {
                    if (zCount[i + nx * j] < 1) continue;
                    const std::size_t e = row + ux[i];
                    sx[fill] = static_cast<float>(px[i] - tUx[e]);
                    sy[fill] = static_cast<float>(pj - tUy[e]);
                    sai[fill] = tA[e];
                    saj[fill] = tB[e];
                    ++fill;
                }
            }
            if (fill >= kChunk) flush(false);
        }
    }
    flush(true);
    FATAL_UNLESS(done == m, "noise: a grid's points miscounted");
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
