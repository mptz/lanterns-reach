// beacon_tests --time-noise (Release; v0.2.16 step d, step 4): the noise in
// isolation. Each kind at each SIMD level this CPU has, on grids the size
// of the Cartographer's (a column node's 2D grid, 64 cells and the aprons:
// 69 × 69; a cube chunk's 3D grid, 69³), at two frequencies (4 samples a
// lattice cell, as a band's finest sampled octave; a quarter of a cell
// across the box, as its coarser ones). Per sample, the best of repeated
// calls, in nanoseconds:
//   - ours, a box inside one key region;
//   - ours, a box with a region boundary through its middle on every axis
//     (one path for both: the same work, owner, 2026-12-11);
//   - stock FastNoise2, GenUniformGrid on the same lattice positions (near
//     the origin: stock takes f32 world positions);
//   - stock FastNoise2, GenPositionArray on the same positions, given as
//     arrays (the old path's shape; building the arrays not counted).
// Stock's Simplex and SuperSimplex are what our kernels were ported from.

#include "test_support.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>

#include <FastNoise/FastNoise.h>

#include "noise/lattice.h"

namespace {

using noise::Kind;
using noise::SimdLevel;
using Clock = std::chrono::steady_clock;

// The best time of one call, in nanoseconds: repeated for at least `budget`
// seconds and 5 calls.
double bestOf(const std::function<void()>& call, double budget = 0.4) {
    call();  // warm (scratch, tables)
    double best = 1e30;
    const auto start = Clock::now();
    for (int n = 0; n < 5 || std::chrono::duration<double>(Clock::now() - start).count() < budget; ++n) {
        const auto t0 = Clock::now();
        call();
        best = std::min(best, std::chrono::duration<double, std::nano>(Clock::now() - t0).count());
    }
    return best;
}

FastSIMD::FeatureSet featureSet(SimdLevel l) {
    switch (l) {
        case SimdLevel::SSE2: return FastSIMD::FeatureSet::SSE2;
        case SimdLevel::SSE41: return FastSIMD::FeatureSet::SSE41;
        case SimdLevel::AVX2: return FastSIMD::FeatureSet::AVX2;
        case SimdLevel::AVX512: return FastSIMD::FeatureSet::AVX512;
        default: return FastSIMD::FeatureSet::Max;
    }
}

const char* kindName(Kind k) { return k == Kind::Simplex2 ? "Simplex 2D" : k == Kind::SuperSimplex2 ? "SuperSimplex 2D" : "Simplex 3D"; }

std::int32_t seedOf(std::int64_t x, std::int64_t y, std::int64_t z) {
    return static_cast<std::int32_t>(static_cast<std::uint64_t>(x * 73856093 ^ y * 19349663 ^ z * 83492791) & 0x7fffffff);
}

}  // namespace

void timeNoise() {
    constexpr int kN = 69;  // samples an axis: 64 cells, an apron of 2 each side
    // Inside a near-tier region (2¹³ units, offset 3011), far out.
    const noise::Regions regions{std::int64_t{1} << 13, 3011};
    const double bx = 3011.0 + 8192.0 * 61000.0, by = 3011.0 - 8192.0 * 12000.0, bz = 3011.0;  // boundaries
    const double x0 = bx + 4000.0, y0 = by + 4000.0, z0 = bz + 4000.0;                        // inside
    const SimdLevel levels[] = {SimdLevel::SSE2, SimdLevel::SSE41, SimdLevel::AVX2, SimdLevel::AVX512};
    std::printf("ns a sample, best of repeated calls; 2D %d x %d, 3D %d^3, 1 unit apart\n", kN, kN, kN);
    std::printf("%-16s %-7s %-14s %10s %10s %10s %10s\n", "kind", "level", "cells/sample", "inside", "across", "stock grid",
                "stock array");
    for (const Kind k : {Kind::Simplex2, Kind::SuperSimplex2, Kind::Simplex3}) {
        const bool threeD = noise::is3D(k);
        const std::size_t count = threeD ? std::size_t{kN} * kN * kN : std::size_t{kN} * kN;
        std::vector<double> xs, ys, zs, xa, ya, za;
        for (int i = 0; i < kN; ++i) {
            xs.push_back(x0 + i);
            ys.push_back(y0 + i);
            zs.push_back(threeD ? z0 + i : 0.0);
            xa.push_back(bx - kN / 2 + i);
            ya.push_back(by - kN / 2 + i);
            za.push_back(threeD ? bz - kN / 2 + i : 0.0);
        }
        if (!threeD) {
            zs.resize(1);
            za.resize(1);
        }
        std::vector<float> out(count);
        for (const double f : {0.25, 1.0 / 256.0}) {
            // Stock's positions: the same lattice positions, near the origin.
            std::vector<float> px, py, pz;
            for (int kz = 0; kz < (threeD ? kN : 1); ++kz)
                for (int j = 0; j < kN; ++j)
                    for (int i = 0; i < kN; ++i) {
                        px.push_back(static_cast<float>((100.0 + i) * f));
                        py.push_back(static_cast<float>((200.0 + j) * f));
                        pz.push_back(static_cast<float>((300.0 + kz) * f));
                    }
            for (const SimdLevel level : levels) {
                if (!noise::simdLevelAvailable(level)) continue;
                const noise::Octave o{k, f};
                const double one = bestOf([&] { (void)noise::evaluate(o, regions, seedOf, xs, ys, zs, {}, out, level); });
                const double corner = bestOf([&] { (void)noise::evaluate(o, regions, seedOf, xa, ya, za, {}, out, level); });
                FastNoise::SmartNode<FastNoise::Generator> gen;
                if (k == Kind::SuperSimplex2) gen = FastNoise::New<FastNoise::SuperSimplex>(featureSet(level));
                else gen = FastNoise::New<FastNoise::Simplex>(featureSet(level));
                const auto fs = static_cast<float>(f);
                auto grid = [&] {
                    if (threeD)
                        (void)gen->GenUniformGrid3D(out.data(), 100.0f * fs, 200.0f * fs, 300.0f * fs, kN, kN, kN, fs, fs, fs, 1337);
                    else
                        (void)gen->GenUniformGrid2D(out.data(), 100.0f * fs, 200.0f * fs, kN, kN, fs, fs, 1337);
                };
                auto array = [&] {
                    if (threeD)
                        (void)gen->GenPositionArray3D(out.data(), static_cast<int>(count), px.data(), py.data(), pz.data(), 0, 0, 0, 1337);
                    else
                        (void)gen->GenPositionArray2D(out.data(), static_cast<int>(count), px.data(), py.data(), 0, 0, 1337);
                };
                const double g = bestOf(grid), a = bestOf(array);
                const auto c = static_cast<double>(count);
                std::printf("%-16s %-7s %-14g %10.2f %10.2f %10.2f %10.2f\n", kindName(k), noise::simdLevelName(level), f, one / c,
                            corner / c, g / c, a / c);
            }
        }
    }
}
