// The keys and their regions' data (key_cache.h).

#include "cartographer/key_cache.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "cartographer/scratch.h"
#include "profiling.h"
#include "fatal.h"

namespace cartographer {

RegionData deriveRegion(const KeyId& id, const Key& key) {
    RegionData r;
    r.key = key;
    for (const terra::Field field : terra::kFields) {
        if (terra::grid(field) != id.grid) continue;
        RegionData::Field& d = r.fields[terra::fieldId(field)];
        d.used = true;
        for (const terra::Band& b : terra::bands(field)) {
            if (b.tier != id.tier) continue;  // another tier's regions carry it
            for (int i = 0; i < b.count; ++i) {
                const std::uint32_t o = b.first + static_cast<std::uint32_t>(i);
                FATAL_UNLESS(o < kMaxFieldOctaves, "a field with more octaves than a region holds seeds for");
                d.seeds[o] = octaveSeed(key, terra::fieldId(field), id.grid, o);  // one BLAKE3 an octave
                d.has[o] = true;
            }
        }
    }
    return r;
}

void KeyCache::give(const KeyId& id, const Key& key) {
    {
        std::lock_guard lock(mutex_);
        if (const auto it = regions_.find(id); it != regions_.end()) {
            FATAL_UNLESS(it->second.key == key, "a key region given two different keys");
            return;
        }
    }
    RegionData data = deriveRegion(id, key);  // outside the lock: set up once, before it is seen
    std::lock_guard lock(mutex_);
    const auto [it, inserted] = regions_.try_emplace(id, std::move(data));
    FATAL_UNLESS(inserted || it->second.key == key, "a key region given two different keys");
}

std::optional<Key> KeyCache::find(const KeyId& id) const {
    const RegionData* r = region(id);
    if (!r) return std::nullopt;
    return r->key;
}

const RegionData* KeyCache::region(const KeyId& id) const {
    std::lock_guard lock(mutex_);
    const auto it = regions_.find(id);
    return it == regions_.end() ? nullptr : &it->second;
}

std::vector<KeyId> KeyCache::missing(const KeySet& declared) const {
    std::lock_guard lock(mutex_);
    std::vector<KeyId> out;
    for (const KeyId& k : declared.keys)
        if (!regions_.contains(k)) out.push_back(k);
    return out;
}

std::size_t KeyCache::size() const {
    std::lock_guard lock(mutex_);
    return regions_.size();
}

std::size_t KeyCache::bytes() const {
    std::lock_guard lock(mutex_);
    // Each entry a node holding the id and the region (and a pointer), plus
    // a bucket pointer each.
    return regions_.size() * (sizeof(KeyId) + sizeof(RegionData) + sizeof(void*)) + regions_.bucket_count() * sizeof(void*);
}

const RegionData& KeyView::region(const KeyId& id) const {
    const bool declared = declared_.contains(id);
    if (kAuditKeyLookups) FATAL_UNLESS(declared, "generation looked up a key outside requiredKeys (the key audit)");
    const RegionData* r = cache_.region(id);
    FATAL_UNLESS(r || declared, "generation needed a key outside requiredKeys: key release is wrong");
    FATAL_UNLESS(r, "generation needed a declared key that wasn't given (requests check first)");
    return *r;
}

namespace {

// An octave of a band: its kind and frequency (2^octave / top, exact: tops
// are powers of two).
noise::Octave octaveOf(terra::Field field, const terra::Band& b, int octave) {
    return {terra::noiseKind(field), std::ldexp(1.0 / b.top, octave)};
}
noise::Regions regionsOf(Tier t) { return {spacing(t), spec(t).offset}; }

}  // namespace

const RegionData& FieldSampler::region(const KeyId& id) {
    if (last_ < seen_.size() && seen_[last_].region == id) return *seen_[last_].data;
    for (std::size_t i = 0; i < seen_.size(); ++i)
        if (seen_[i].region == id) return *seen_[last_ = i].data;
    const RegionData* data = &keys_.region(id);
    seen_.push_back({id, data});
    last_ = seen_.size() - 1;
    return *data;
}

std::size_t FieldSampler::sample(const terra::Band& b, int octave, const std::array<std::vector<double>, 3>& axes,
                                 std::span<const int> zCount, std::span<float> out) {
    const std::uint32_t o = b.first + static_cast<std::uint32_t>(octave);
    const std::uint32_t id = terra::fieldId(field_);
    const noise::SeedOf seeds = [&](std::int64_t rx, std::int64_t ry, std::int64_t rz) {
        const RegionData::Field& f = region(KeyId{b.tier, grid_, rx, ry, grid_ == KeyGrid::Cell ? rz : 0}).fields[id];
        FATAL_UNLESS(f.used && f.has[o], "a field sampled in a region of the other grid, or of a tier it has no octave in");
        return f.seeds[o];
    };
    ZoneScopedN("sample.noise");
#ifdef TRACY_ENABLE
    {
        char text[40];
        const int len = std::snprintf(text, sizeof text, "%s %u", terra::fieldName(field_), o);
        ZoneText(text, static_cast<std::size_t>(len));
    }
#endif
    return noise::evaluate(octaveOf(field_, b, octave), regionsOf(b.tier), seeds, axes[0], axes[1], axes[2], zCount, out);
}

void FieldSampler::addOctave(const terra::Band& b, int octave, const glm::dvec3& p, double& v) {
    const std::array<std::vector<double>, 3> axes{std::vector<double>{p.x}, std::vector<double>{p.y},
                                                  std::vector<double>{grid_ == KeyGrid::Cell ? p.z : 0.0}};
    float n = 0.0f;
    (void)sample(b, octave, axes, {}, std::span<float>(&n, 1));
    v += static_cast<double>(n);
}

void FieldSampler::addOctave(const terra::Band& b, int octave, const std::array<std::vector<double>, 3>& axes, std::span<double> v) {
    FATAL_UNLESS(grid_ == KeyGrid::Column && axes[2].size() == 1, "an octave alone of a 3D field");
    FATAL_UNLESS(axes[0].size() * axes[1].size() == v.size(), "an octave added to a grid of another size");
    thread_local ScratchBuffer<float> outBuf;
    const std::span<float> out = outBuf.take(v.size());
    (void)sample(b, octave, axes, {}, out);
    for (std::size_t k = 0; k < out.size(); ++k) v[k] += static_cast<double>(out[k]);
}

void FieldSampler::addBand(const terra::Band& b, int octaves, const glm::dvec3& p, double& v, double factor) {
    // A grid of one point: the same additions as a grid's.
    const std::array<std::vector<double>, 3> axes{std::vector<double>{p.x}, std::vector<double>{p.y},
                                                  std::vector<double>{grid_ == KeyGrid::Cell ? p.z : 0.0}};
    FATAL_UNLESS(grid_ == KeyGrid::Column || factor == 1.0, "a factor for a 3D field");
    if (grid_ == KeyGrid::Column) addBand(b, octaves, axes, std::span<double>(&v, 1), {}, std::span<const double>(&factor, 1));
    else addBand(b, octaves, axes, std::span<double>(&v, 1));
}

void FieldSampler::addBand(const terra::Band& b, int octaves, const std::array<std::vector<double>, 3>& axes,
                           std::span<double> v, std::span<const int> zCount, std::span<const double> factor) {
    const std::size_t nx = axes[0].size(), ny = axes[1].size(), nz = axes[2].size();
    FATAL_UNLESS(nx * ny * nz == v.size() && (grid_ == KeyGrid::Cell || nz == 1), "a band added to a grid of another size");
    FATAL_UNLESS(zCount.empty() || zCount.size() == nx * ny, "a z count per column of another grid");
    FATAL_UNLESS(factor.empty() || (factor.size() == nx * ny && grid_ == KeyGrid::Column), "a factor per column of another grid, or of a 3D one");
    FATAL_UNLESS(octaves >= 1 && octaves <= b.count, "a band's octaves out of its range");
    // The points in the noise's packed order (z, then y, then x; each
    // column's first zCount), and each one's place in v.
    thread_local std::vector<std::uint32_t> place;
    place.clear();
    for (std::size_t k = 0; k < nz; ++k)
        for (std::size_t j = 0; j < ny; ++j)
            for (std::size_t i = 0; i < nx; ++i)
                if (zCount.empty() || static_cast<int>(k) < zCount[i + nx * j]) place.push_back(static_cast<std::uint32_t>(i + nx * (j + ny * k)));
    const std::size_t m = place.size();
    if (m == 0) return;
    // Per point its FBm's sum and the next octave's weight (FastNoise2's
    // fractals' order: the sum from the top octave down).
    thread_local std::vector<double> sum, weight;
    sum.assign(m, 0.0);
    weight.assign(m, 1.0);
    thread_local ScratchBuffer<float> outBuf;
    const std::span<float> out = outBuf.take(m);
    const bool ridged = terra::ridgedField(field_);
    const double weighting = ridged ? static_cast<double>(terra::ridgedWeighting(field_)) : 0.0;
    const double gain = static_cast<double>(b.gain);
    for (int o = 0; o < octaves; ++o) {
        const std::size_t got = sample(b, o, axes, zCount, out);
        FATAL_UNLESS(got == m, "the noise sampled another set of points than the band");
        for (std::size_t k = 0; k < m; ++k) {
            const double n = static_cast<double>(out[k]);
            if (ridged) {
                const double a = std::abs(n);
                sum[k] += (1.0 - 2.0 * a) * weight[k];
                weight[k] *= (1.0 + (1.0 - a - 1.0) * weighting) * gain;
            } else {
                sum[k] += n * weight[k];
                weight[k] *= gain;
            }
        }
    }
    for (std::size_t k = 0; k < m; ++k) {
        const std::uint32_t at = place[k];
        const double scale = factor.empty() ? 1.0 : factor[at % (nx * ny)];
        v[at] += scale * (b.amplitude * sum[k]);
    }
}

}  // namespace cartographer
