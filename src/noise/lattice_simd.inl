// The lattice kernels (lattice_kernels.h), compiled once per SIMD level by
// FastSIMD (CMakeLists.txt: BeaconNoiseSIMD, strict floating point: no FMA,
// no fast-math, so every level gives the same bits).
//
// Ported from FastNoise2 v1.1.1 (MIT; Copyright (c) 2020 Jordan Peck,
// third_party/fastnoise2/LICENSE): Simplex 2D and 3D and SuperSimplex 2D
// from Generators/Simplex.inl, the gradients and the prime hash from
// Generators/Utils.inl, copied so ours don't depend on its internals. What
// changed (v0.2.16 step d, the baseline): the lattice floor is of a point's
// offset from its anchor, and the anchor's global indices are added to it;
// each corner's global indices give both its primed hash input and its
// owner, and each corner is hashed with its owner's seed (one path for every
// box: the owner tests always run); no positions
// scaled and no seed offset (the caller's); the value scaled to [−1, 1] by
// the kind's bound, and −0 made +0.

#include <algorithm>
#include <cstdint>

#include <FastSIMD/ToolSet.h>

#include "noise/lattice_kernels.h"

namespace {

static constexpr std::size_t kRegisterSize = std::max<std::size_t>(4, FS::NativeRegisterCount<float>() * 2);
using float32v = FS::Register<float, kRegisterSize>;
using int32v = FS::Register<std::int32_t, kRegisterSize>;
using mask32v = typename float32v::MaskType;
static_assert(noise::detail::kPad % kRegisterSize == 0, "the padding: a multiple of every level's registers");

namespace Primes {
static constexpr int X = (int)0xF797C5C7;
static constexpr int Y = (int)0x6C060C89;
static constexpr int Z = (int)0x465FD04F;
}  // namespace Primes
static constexpr int kHashMultiplier = (int)0xB7E0A5F5;

static constexpr double kRoot2 = 1.4142135623730950488016887242097;
static constexpr double kRoot3 = 1.7320508075688772935274463415059;
static constexpr float kRoot2f = kRoot2;

// FastNoise2's HashPrimes.
template<typename... P>
FS_FORCEINLINE int32v hashPrimes(int32v seed, P... primedPos) {
    int32v hash = seed;
    hash ^= (primedPos ^ ...);
    hash *= int32v(kHashMultiplier);
    return (hash >> 15) ^ hash;
}

// FastNoise2's GetGradientDotPerlin (2D).
template<FastSIMD::FeatureSet SIMD = FastSIMD::FeatureSetDefault()>
FS_FORCEINLINE float32v gradientDotPerlin(int32v hash, float32v fX, float32v fY) {
    if constexpr (SIMD & FastSIMD::FeatureFlag::AVX512_F) {
        float32v gX = FS::NativeExec<float32v>(FS_BIND_INTRINSIC(_mm512_permutexvar_ps), hash,
                                               FS::Constant<float>(1 + kRoot2f, -1 - kRoot2f, 1 + kRoot2f, -1 - kRoot2f, 1, -1, 1, -1,
                                                                   1 + kRoot2f, -1 - kRoot2f, 1 + kRoot2f, -1 - kRoot2f, 1, -1, 1, -1));
        float32v gY = FS::NativeExec<float32v>(FS_BIND_INTRINSIC(_mm512_permutexvar_ps), hash,
                                               FS::Constant<float>(1, 1, -1, -1, 1 + kRoot2f, 1 + kRoot2f, -1 - kRoot2f, -1 - kRoot2f,
                                                                   1, 1, -1, -1, 1 + kRoot2f, 1 + kRoot2f, -1 - kRoot2f, -1 - kRoot2f));
        return FS::FMulAdd(gX, fX, fY * gY);
    } else if constexpr (SIMD & FastSIMD::FeatureFlag::AVX2) {
        float32v gX = FS::NativeExec<float32v>(FS_BIND_INTRINSIC(_mm256_permutevar8x32_ps),
                                               FS::Constant<float>(1 + kRoot2f, -1 - kRoot2f, 1 + kRoot2f, -1 - kRoot2f, 1, -1, 1, -1), hash);
        float32v gY = FS::NativeExec<float32v>(FS_BIND_INTRINSIC(_mm256_permutevar8x32_ps),
                                               FS::Constant<float>(1, 1, -1, -1, 1 + kRoot2f, 1 + kRoot2f, -1 - kRoot2f, -1 - kRoot2f), hash);
        return FS::FMulAdd(gX, fX, fY * gY);
    } else {
        fX ^= FS::Cast<float>(hash << 31);
        fY ^= FS::Cast<float>((hash >> 1) << 31);
        float32v u = FS::SelectHighBit(hash << 29, fY, fX);
        float32v v = FS::SelectHighBit(hash << 29, fX, fY);
        return FS::FMulAdd(float32v(1.0f + kRoot2f), u, v);
    }
}

// FastNoise2's GetGradientDotCommon (3D).
template<FastSIMD::FeatureSet SIMD = FastSIMD::FeatureSetDefault()>
FS_FORCEINLINE float32v gradientDotCommon(int32v hash, float32v fX, float32v fY, float32v fZ) {
    if constexpr (SIMD & FastSIMD::FeatureFlag::AVX512_F) {
        float32v gX = FS::NativeExec<float32v>(FS_BIND_INTRINSIC(_mm512_permutexvar_ps), hash,
                                               FS::Constant<float>(1, -1, 1, -1, 1, -1, 1, -1, 0, 0, 0, 0, 1, 0, -1, 0));
        float32v gY = FS::NativeExec<float32v>(FS_BIND_INTRINSIC(_mm512_permutexvar_ps), hash,
                                               FS::Constant<float>(1, 1, -1, -1, 0, 0, 0, 0, 1, -1, 1, -1, 1, -1, 1, -1));
        float32v gZ = FS::NativeExec<float32v>(FS_BIND_INTRINSIC(_mm512_permutexvar_ps), hash,
                                               FS::Constant<float>(0, 0, 0, 0, 1, 1, -1, -1, 1, 1, -1, -1, 0, 1, 0, -1));
        return FS::FMulAdd(gX, fX, FS::FMulAdd(fY, gY, fZ * gZ));
    } else {
        int32v hasha13 = hash & int32v(13);
        mask32v gt7;
        if constexpr (SIMD & FastSIMD::FeatureFlag::SSE41) gt7 = FS::Cast<FS::Mask<32>>(hash << 28);
        else gt7 = hasha13 > int32v(7);
        float32v u = FS::Select(gt7, fY, fX);
        float32v v = FS::Select(hasha13 == int32v(12), fX, fZ);
        v = FS::Select(hasha13 < int32v(2), fY, v);
        float32v h1 = FS::Cast<float>(hash << 31);
        float32v h2 = FS::Cast<float>((hash >> 1) << 31);
        return (u ^ h1) + (v ^ h2);
    }
}

using noise::detail::Ownership;

// Whether this level looks a seed up by one permute (AVX2, AVX-512): the 8
// seeds in one register; else by a select tree, a register a seed.
template<FastSIMD::FeatureSet SIMD = FastSIMD::FeatureSetDefault()>
constexpr bool kPermute = (SIMD & FastSIMD::FeatureFlag::AVX2) != 0;

// A box's ownership plan in registers, made once a call (locals, so the loop
// needn't reload them past its stores).
struct Own {
    int32v origin[3], t[3], seeds[8], table;
    explicit Own(const Ownership& o) {
        for (int a = 0; a < 3; ++a) {
            origin[a] = int32v(o.origin[a]);
            t[a] = int32v(o.t[a]);
        }
        if constexpr (kPermute<>) {
            alignas(64) std::int32_t rep[int32v::ElementCount];
            for (std::size_t k = 0; k < int32v::ElementCount; ++k) rep[k] = o.seeds[k % 8];
            table = FS::Load<int32v>(rep);
        } else {
            for (int k = 0; k < 8; ++k) seeds[k] = int32v(o.seeds[k]);
        }
    }
};

// The seed of owner index bx + 2 by + 4 bz (each a test's mask).
template<FastSIMD::FeatureSet SIMD = FastSIMD::FeatureSetDefault()>
FS_FORCEINLINE int32v seedOf(const Own& o, mask32v bx, mask32v by, mask32v bz) {
    if constexpr (SIMD & FastSIMD::FeatureFlag::AVX512_F) {
        const int32v idx = FS::Masked(bx, int32v(1)) | FS::Masked(by, int32v(2)) | FS::Masked(bz, int32v(4));
        return FS::NativeExec<int32v>(FS_BIND_INTRINSIC(_mm512_permutexvar_epi32), idx, o.table);
    } else if constexpr (SIMD & FastSIMD::FeatureFlag::AVX2) {
        const int32v idx = FS::Masked(bx, int32v(1)) | FS::Masked(by, int32v(2)) | FS::Masked(bz, int32v(4));
        return FS::NativeExec<int32v>(FS_BIND_INTRINSIC(_mm256_permutevar8x32_epi32), o.table, idx);
    } else {
        const int32v lo = FS::Select(by, FS::Select(bx, o.seeds[3], o.seeds[2]), FS::Select(bx, o.seeds[1], o.seeds[0]));
        const int32v hi = FS::Select(by, FS::Select(bx, o.seeds[7], o.seeds[6]), FS::Select(bx, o.seeds[5], o.seeds[4]));
        return FS::Select(bz, hi, lo);
    }
}
template<FastSIMD::FeatureSet SIMD = FastSIMD::FeatureSetDefault()>
FS_FORCEINLINE int32v seedOf(const Own& o, mask32v bx, mask32v by) {
    if constexpr (SIMD & FastSIMD::FeatureFlag::AVX512_F) {
        const int32v idx = FS::Masked(bx, int32v(1)) | FS::Masked(by, int32v(2));
        return FS::NativeExec<int32v>(FS_BIND_INTRINSIC(_mm512_permutexvar_epi32), idx, o.table);
    } else if constexpr (SIMD & FastSIMD::FeatureFlag::AVX2) {
        const int32v idx = FS::Masked(bx, int32v(1)) | FS::Masked(by, int32v(2));
        return FS::NativeExec<int32v>(FS_BIND_INTRINSIC(_mm256_permutevar8x32_epi32), o.table, idx);
    } else {
        return FS::Select(by, FS::Select(bx, o.seeds[3], o.seeds[2]), FS::Select(bx, o.seeds[1], o.seeds[0]));
    }
}

// A 2D corner's owner's seed (lattice_kernels.h, Ownership): the x and y
// tests, then the seed by their bits.
FS_FORCEINLINE int32v seed2(const Own& o, int32v i, int32v j) {
    const int32v ri = i - o.origin[0], rj = j - o.origin[1];
    const int32v p = (ri + rj) * int32v(noise::detail::kOwnP);
    const mask32v bx = ri * int32v(noise::detail::kOwnQ) - p >= o.t[0];
    const mask32v by = rj * int32v(noise::detail::kOwnQ) - p >= o.t[1];
    return seedOf(o, bx, by);
}

// A 3D corner's owner's seed: 6x = 5i − j − k, exact, and its turns.
FS_FORCEINLINE int32v seed3(const Own& o, int32v i, int32v j, int32v k) {
    const int32v ri = i - o.origin[0], rj = j - o.origin[1], rk = k - o.origin[2];
    const int32v sum = ri + rj + rk;
    auto six = [](int32v v) { return (v + (v << 1)) << 1; };
    const mask32v bx = six(ri) - sum >= o.t[0];
    const mask32v by = six(rj) - sum >= o.t[1];
    const mask32v bz = six(rk) - sum >= o.t[2];
    return seedOf(o, bx, by, bz);
}

// Simplex 2D at offsets (x, y) from anchors (ai, aj).
FS_FORCEINLINE float32v simplex2(const Own& o, float32v x, float32v y, int32v ai, int32v aj) {
    constexpr double kSkew2 = 1.0 / (kRoot3 + 1.0);
    constexpr double kUnskew2 = -1.0 / (kRoot3 + 3.0);
    constexpr double kFalloffRadiusSquared = 0.5;

    float32v skewDelta = float32v(kSkew2) * (x + y);
    float32v xSkewed = x + skewDelta;
    float32v ySkewed = y + skewDelta;
    float32v xSkewedBase = FS::Floor(xSkewed);
    float32v ySkewedBase = FS::Floor(ySkewed);
    float32v dxSkewed = xSkewed - xSkewedBase;
    float32v dySkewed = ySkewed - ySkewedBase;

    const int32v i = ai + FS::Convert<std::int32_t>(xSkewedBase);
    const int32v j = aj + FS::Convert<std::int32_t>(ySkewedBase);

    mask32v xGreaterEqualY = dxSkewed >= dySkewed;

    float32v unskewDelta = float32v(kUnskew2) * (dxSkewed + dySkewed);
    float32v dx0 = dxSkewed + unskewDelta;
    float32v dy0 = dySkewed + unskewDelta;
    float32v dx1 = FS::MaskedIncrement(~xGreaterEqualY, dx0) - float32v(kUnskew2 + 1);
    float32v dy1 = FS::MaskedIncrement(xGreaterEqualY, dy0) - float32v(kUnskew2 + 1);
    float32v dx2 = dx0 - float32v(kUnskew2 * 2 + 1);
    float32v dy2 = dy0 - float32v(kUnskew2 * 2 + 1);

    float32v falloff0 = FS::FNMulAdd(dx0, dx0, FS::FNMulAdd(dy0, dy0, float32v(kFalloffRadiusSquared)));
    float32v falloff1 = FS::FNMulAdd(dx1, dx1, FS::FNMulAdd(dy1, dy1, float32v(kFalloffRadiusSquared)));
    float32v falloff2 = falloff0 + FS::FMulAdd(unskewDelta, float32v(-4.0 * (kRoot3 + 2.0) / (kRoot3 + 3.0)), float32v(-2.0 / 3.0));
    falloff0 = FS::Max(falloff0, float32v(0));
    falloff1 = FS::Max(falloff1, float32v(0));
    falloff2 = FS::Max(falloff2, float32v(0));
    falloff0 *= falloff0; falloff0 *= falloff0;
    falloff1 *= falloff1; falloff1 *= falloff1;
    falloff2 *= falloff2; falloff2 *= falloff2;

    // The corners: (0, 0); (1, 0) or (0, 1); (1, 1).
    const int32v i1 = FS::MaskedIncrement(xGreaterEqualY, i), j1 = FS::MaskedIncrement(~xGreaterEqualY, j);
    const int32v i2 = i + int32v(1), j2 = j + int32v(1);
    float32v g0 = gradientDotPerlin(hashPrimes(seed2(o, i, j), i * int32v(Primes::X), j * int32v(Primes::Y)), dx0, dy0);
    float32v g1 = gradientDotPerlin(hashPrimes(seed2(o, i1, j1), i1 * int32v(Primes::X), j1 * int32v(Primes::Y)), dx1, dy1);
    float32v g2 = gradientDotPerlin(hashPrimes(seed2(o, i2, j2), i2 * int32v(Primes::X), j2 * int32v(Primes::Y)), dx2, dy2);

    float32v value = FS::FMulAdd(g0, falloff0, FS::FMulAdd(g1, falloff1, g2 * falloff2));
    constexpr float kBounding = 0.0261208079755306243896484375f;
    return value * float32v(1.0f / kBounding) + float32v(0.0f);
}

// SuperSimplex 2D at offsets (x, y) from anchors (ai, aj).
FS_FORCEINLINE float32v superSimplex2(const Own& o, float32v x, float32v y, int32v ai, int32v aj) {
    constexpr double kSkew2 = 1.0 / (kRoot3 + 1.0);
    constexpr double kUnskew2 = -1.0 / (kRoot3 + 3.0);
    constexpr double kFalloffRadiusSquared = 2.0 / 3.0;

    float32v skewDelta = float32v(kSkew2) * (x + y);
    float32v xSkewed = x + skewDelta;
    float32v ySkewed = y + skewDelta;
    float32v xSkewedBase = FS::Floor(xSkewed);
    float32v ySkewedBase = FS::Floor(ySkewed);
    float32v dxSkewed = xSkewed - xSkewedBase;
    float32v dySkewed = ySkewed - ySkewedBase;

    const int32v i = ai + FS::Convert<std::int32_t>(xSkewedBase);
    const int32v j = aj + FS::Convert<std::int32_t>(ySkewedBase);

    mask32v forwardXY = dxSkewed + dySkewed > float32v(1.0f);
    float32v boundaryXY = FS::Masked(forwardXY, float32v(-1.0f));
    mask32v forwardX = FS::FMulAdd(dxSkewed, float32v(-2.0f), dySkewed) < boundaryXY;
    mask32v forwardY = FS::FMulAdd(dySkewed, float32v(-2.0f), dxSkewed) < boundaryXY;

    float32v unskewDelta = float32v(kUnskew2) * (dxSkewed + dySkewed);
    float32v dxBase = dxSkewed + unskewDelta;
    float32v dyBase = dySkewed + unskewDelta;

    float32v falloffBase0, value;
    {  // (0, 0)
        float32v g = gradientDotPerlin(hashPrimes(seed2(o, i, j), i * int32v(Primes::X), j * int32v(Primes::Y)), dxBase, dyBase);
        falloffBase0 = FS::FNMulAdd(dxBase, dxBase, FS::FNMulAdd(dyBase, dyBase, float32v(kFalloffRadiusSquared)));
        float32v falloff = falloffBase0; falloff *= falloff; falloff *= falloff;
        value = falloff * g;
    }
    {  // (1, 1)
        const int32v ic = i + int32v(1), jc = j + int32v(1);
        float32v g = gradientDotPerlin(hashPrimes(seed2(o, ic, jc), ic * int32v(Primes::X), jc * int32v(Primes::Y)),
                                       dxBase - float32v(2 * kUnskew2 + 1), dyBase - float32v(2 * kUnskew2 + 1));
        float32v falloff = FS::FMulAdd(unskewDelta, float32v(-4.0 * (kRoot3 + 2.0) / (kRoot3 + 3.0)), falloffBase0 - float32v(kFalloffRadiusSquared));
        falloff *= falloff; falloff *= falloff;
        value = FS::FMulAdd(falloff, g, value);
    }
    float32v xyDelta = FS::Select(forwardXY, float32v(kUnskew2 + 1), float32v(-kUnskew2));
    dxBase -= xyDelta;
    dyBase -= xyDelta;
    {  // (1, 0), (−1, 0), or with forwardXY (2, 1), (0, 1): FastNoise2's primed offsets, in indices
        const int32v ic = FS::InvMaskedSub(forwardXY, FS::MaskedAdd(forwardX, i, int32v(2)), int32v(1));
        const int32v jc = FS::MaskedIncrement(forwardXY, j);
        float32v dx = dxBase - FS::Select(forwardX, float32v(1 + 2 * kUnskew2), float32v(-1));
        float32v dy = FS::MaskedSub(forwardX, dyBase, float32v(2 * kUnskew2));
        float32v g = gradientDotPerlin(hashPrimes(seed2(o, ic, jc), ic * int32v(Primes::X), jc * int32v(Primes::Y)), dx, dy);
        float32v falloff = FS::Max(FS::FNMulAdd(dx, dx, FS::FNMulAdd(dy, dy, float32v(kFalloffRadiusSquared))), float32v(0));
        falloff *= falloff; falloff *= falloff;
        value = FS::FMulAdd(falloff, g, value);
    }
    {  // (0, 1), (0, −1), or with forwardXY (1, 2), (1, 0)
        const int32v ic = FS::MaskedIncrement(forwardXY, i);
        const int32v jc = FS::InvMaskedSub(forwardXY, FS::MaskedAdd(forwardY, j, int32v(2)), int32v(1));
        float32v dx = FS::MaskedSub(forwardY, dxBase, float32v(2 * kUnskew2));
        float32v dy = dyBase - FS::Select(forwardY, float32v(1 + 2 * kUnskew2), float32v(-1));
        float32v g = gradientDotPerlin(hashPrimes(seed2(o, ic, jc), ic * int32v(Primes::X), jc * int32v(Primes::Y)), dx, dy);
        float32v falloff = FS::Max(FS::FNMulAdd(dx, dx, FS::FNMulAdd(dy, dy, float32v(kFalloffRadiusSquared))), float32v(0));
        falloff *= falloff; falloff *= falloff;
        value = FS::FMulAdd(falloff, g, value);
    }
    constexpr float kBounding = 0.14084912836551666259765625f;
    return value * float32v(1.0f / kBounding) + float32v(0.0f);
}

// Simplex 3D at offsets (x, y, z) from anchors (ai, aj, ak).
FS_FORCEINLINE float32v simplex3(const Own& o, float32v x, float32v y, float32v z, int32v ai, int32v aj, int32v ak) {
    constexpr double kSkew3 = 1.0 / 3.0;
    constexpr double kReflectUnskew3 = -1.0 / 2.0;
    constexpr double kFalloffRadiusSquared = 0.6;

    float32v skewDelta = float32v(kSkew3) * (x + y + z);
    float32v xSkewed = x + skewDelta;
    float32v ySkewed = y + skewDelta;
    float32v zSkewed = z + skewDelta;
    float32v xSkewedBase = FS::Floor(xSkewed);
    float32v ySkewedBase = FS::Floor(ySkewed);
    float32v zSkewedBase = FS::Floor(zSkewed);
    float32v dxSkewed = xSkewed - xSkewedBase;
    float32v dySkewed = ySkewed - ySkewedBase;
    float32v dzSkewed = zSkewed - zSkewedBase;

    const int32v i = ai + FS::Convert<std::int32_t>(xSkewedBase);
    const int32v j = aj + FS::Convert<std::int32_t>(ySkewedBase);
    const int32v k = ak + FS::Convert<std::int32_t>(zSkewedBase);

    mask32v xGreaterEqualY = dxSkewed >= dySkewed;
    mask32v yGreaterEqualZ = dySkewed >= dzSkewed;
    mask32v xGreaterEqualZ = dxSkewed >= dzSkewed;

    float32v unskewDelta = float32v(kReflectUnskew3) * (dxSkewed + dySkewed + dzSkewed);
    float32v dx0 = dxSkewed + unskewDelta;
    float32v dy0 = dySkewed + unskewDelta;
    float32v dz0 = dzSkewed + unskewDelta;

    mask32v maskX1 = xGreaterEqualY & xGreaterEqualZ;
    mask32v maskY1 = FS::BitwiseAndNot(yGreaterEqualZ, xGreaterEqualY);
    mask32v maskZ1 = xGreaterEqualZ | yGreaterEqualZ;  // inverted
    mask32v nMaskX2 = xGreaterEqualY | xGreaterEqualZ;  // inverted
    mask32v nMaskY2 = FS::BitwiseAndNot(xGreaterEqualY, yGreaterEqualZ);
    mask32v nMaskZ2 = xGreaterEqualZ & yGreaterEqualZ;

    float32v dx3 = dx0 - float32v(kReflectUnskew3 * 3 + 1);
    float32v dy3 = dy0 - float32v(kReflectUnskew3 * 3 + 1);
    float32v dz3 = dz0 - float32v(kReflectUnskew3 * 3 + 1);
    float32v dx1 = FS::MaskedSub(maskX1, dx3, float32v(1));
    float32v dy1 = FS::MaskedSub(maskY1, dy3, float32v(1));
    float32v dz1 = FS::InvMaskedSub(maskZ1, dz3, float32v(1));
    float32v dx2 = FS::MaskedIncrement(~nMaskX2, dx0);
    float32v dy2 = FS::MaskedIncrement(nMaskY2, dy0);
    float32v dz2 = FS::MaskedIncrement(nMaskZ2, dz0);

    float32v falloff0 = FS::FNMulAdd(dz0, dz0, FS::FNMulAdd(dy0, dy0, FS::FNMulAdd(dx0, dx0, float32v(kFalloffRadiusSquared))));
    float32v falloff1 = FS::FNMulAdd(dz1, dz1, FS::FNMulAdd(dy1, dy1, FS::FNMulAdd(dx1, dx1, float32v(kFalloffRadiusSquared))));
    float32v falloff2 = FS::FNMulAdd(dz2, dz2, FS::FNMulAdd(dy2, dy2, FS::FNMulAdd(dx2, dx2, float32v(kFalloffRadiusSquared))));
    float32v falloff3 = falloff0 - (unskewDelta + float32v(3.0 / 4.0));
    falloff0 = FS::Max(falloff0, float32v(0));
    falloff1 = FS::Max(falloff1, float32v(0));
    falloff2 = FS::Max(falloff2, float32v(0));
    falloff3 = FS::Max(falloff3, float32v(0));
    falloff0 *= falloff0; falloff0 *= falloff0;
    falloff1 *= falloff1; falloff1 *= falloff1;
    falloff2 *= falloff2; falloff2 *= falloff2;
    falloff3 *= falloff3; falloff3 *= falloff3;

    // The corners, as FastNoise2's primed offsets, in indices.
    const int32v i1 = FS::MaskedIncrement(maskX1, i), j1 = FS::MaskedIncrement(maskY1, j), k1 = FS::InvMaskedAdd(maskZ1, k, int32v(1));
    const int32v i2 = FS::MaskedIncrement(nMaskX2, i), j2 = FS::InvMaskedAdd(nMaskY2, j, int32v(1)), k2 = FS::InvMaskedAdd(nMaskZ2, k, int32v(1));
    const int32v i3 = i + int32v(1), j3 = j + int32v(1), k3 = k + int32v(1);
    auto hash = [&](int32v ci, int32v cj, int32v ck) {
        return hashPrimes(seed3(o, ci, cj, ck), ci * int32v(Primes::X), cj * int32v(Primes::Y), ck * int32v(Primes::Z));
    };
    float32v g0 = gradientDotCommon(hash(i, j, k), dx0, dy0, dz0);
    float32v g1 = gradientDotCommon(hash(i1, j1, k1), dx1, dy1, dz1);
    float32v g2 = gradientDotCommon(hash(i2, j2, k2), dx2, dy2, dz2);
    float32v g3 = gradientDotCommon(hash(i3, j3, k3), dx3, dy3, dz3);

    float32v value = FS::FMulAdd(g3, falloff3, FS::FMulAdd(g2, falloff2, FS::FMulAdd(g1, falloff1, g0 * falloff0)));
    constexpr float kBounding = 0.030586399137973785400390625f;
    return value * float32v(1.0f / kBounding) + float32v(0.0f);
}

}  // namespace

template<FastSIMD::FeatureSet SIMD>
class FastSIMD::DispatchClass<noise::detail::Kernels, SIMD> final : public noise::detail::Kernels {
public:
    void simplex2(const Ownership& o, std::size_t n, const float* x, const float* y, const std::int32_t* ai, const std::int32_t* aj,
                  float* out) const final {
        run2<0>(o, n, x, y, ai, aj, out);
    }
    void superSimplex2(const Ownership& o, std::size_t n, const float* x, const float* y, const std::int32_t* ai, const std::int32_t* aj,
                       float* out) const final {
        run2<1>(o, n, x, y, ai, aj, out);
    }
    void simplex3(const Ownership& o, std::size_t n, const float* x, const float* y, const float* z, const std::int32_t* ai,
                  const std::int32_t* aj, const std::int32_t* ak, float* out) const final {
        const Own own(o);
        for (std::size_t at = 0; at < n; at += int32v::ElementCount) {
            const float32v xv = FS::Load<float32v>(x + at), yv = FS::Load<float32v>(y + at), zv = FS::Load<float32v>(z + at);
            const int32v iv = FS::Load<int32v>(ai + at), jv = FS::Load<int32v>(aj + at), kv = FS::Load<int32v>(ak + at);
            FS::Store(out + at, ::simplex3(own, xv, yv, zv, iv, jv, kv));
        }
    }

private:
    template<int Super>
    static void run2(const Ownership& o, std::size_t n, const float* x, const float* y, const std::int32_t* ai, const std::int32_t* aj,
                     float* out) {
        const Own own(o);
        for (std::size_t at = 0; at < n; at += int32v::ElementCount) {
            const float32v xv = FS::Load<float32v>(x + at), yv = FS::Load<float32v>(y + at);
            const int32v iv = FS::Load<int32v>(ai + at), jv = FS::Load<int32v>(aj + at);
            if constexpr (Super) FS::Store(out + at, ::superSimplex2(own, xv, yv, iv, jv));
            else FS::Store(out + at, ::simplex2(own, xv, yv, iv, jv));
        }
    }
};

template class FastSIMD::RegisterDispatchClass<noise::detail::Kernels>;
