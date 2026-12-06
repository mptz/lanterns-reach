// The keys and their regions' data (key_cache.h).

#include "cartographer/key_cache.h"

#include <algorithm>

#include "cartographer/scratch.h"
#include "fatal.h"

namespace cartographer {

RegionData deriveRegion(const KeyId& id, const Key& key) {
    RegionData r;
    r.key = key;
    for (const terra::Field field : terra::kFields) {
        if (terra::grid(field) != id.grid) continue;
        RegionData::Field& d = r.fields[terra::fieldId(field)];
        d.used = true;
        d.params = fieldParams(key, terra::fieldId(field), id.grid);  // the region's one BLAKE3 per field
        for (const terra::Band& b : terra::bands(field)) {
            if (b.tier != id.tier) continue;  // another tier's regions carry it
            d.band = prepareField(d.params, id, b.top, terra::noiseKind(field), b.gain);
            d.prepared = true;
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

const RegionData& KeyView::region(const KeyId& id) const {
    const bool declared = declared_.contains(id);
    if (kAuditKeyLookups) FATAL_UNLESS(declared, "generation looked up a key outside requiredKeys (the key audit)");
    const RegionData* r = cache_.region(id);
    FATAL_UNLESS(r || declared, "generation needed a key outside requiredKeys: key release is wrong");
    FATAL_UNLESS(r, "generation needed a declared key that wasn't given (requests check first)");
    return *r;
}

double FieldSampler::band(const terra::Band& b, int octaves, const glm::dvec3& p) {
    double v = 0.0;
    forEachBlendTerm(b.tier, grid_, p, [&](const KeyId& region, double weight) {
        v += weight * evaluate(prepared(region), octaves, p);
    });
    return b.amplitude * v;
}

void FieldSampler::addBand(const terra::Band& b, int octaves, const std::array<std::vector<double>, 3>& axes,
                           std::span<double> v) {
    const Tier tier = b.tier;
    // Scratch kept per thread: the noise's values for a region's points.
    thread_local ScratchBuffer<float> outBuf;
    const std::size_t nx = axes[0].size(), ny = axes[1].size(), nz = axes[2].size();
    FATAL_UNLESS(nx * ny * nz == v.size() && (grid_ == KeyGrid::Cell || nz == 1), "an octave added to a grid of another size");
    // Per axis and coordinate, its blend (forEachBlendTerm's, per axis).
    std::array<std::vector<AxisBlend>, 3> blend;
    for (std::size_t a = 0; a < 3; ++a) {
        blend[a].resize(axes[a].size());
        for (std::size_t t = 0; t < axes[a].size(); ++t)
            blend[a][t] = a == 2 && grid_ == KeyGrid::Column ? AxisBlend{{0, 0}, {1.0, 0.0}, 1} : axisBlend(tier, axes[a][t]);
    }
    // Most grids lie inside one region: every point's blend is that region
    // alone, weight 1, so its sum is the value itself (0 + 1 × value, the
    // same bits as below), with no per-term bookkeeping.
    bool one = true;
    for (std::size_t a = 0; a < 3 && one; ++a)
        for (const AxisBlend& ab : blend[a]) one = one && ab.count == 1 && ab.index[0] == blend[a][0].index[0];
    if (one) {
        const KeyId region{tier, grid_, blend[0][0].index[0], blend[1][0].index[0], grid_ == KeyGrid::Cell ? blend[2][0].index[0] : 0};
        const std::span<float> out = outBuf.take(v.size());
        evaluate(prepared(region), octaves, axes[0], axes[1], axes[2], out);
        for (std::size_t s = 0; s < v.size(); ++s) {
            double o = 0.0;
            o += 1.0 * static_cast<double>(out[s]);
            v[s] += b.amplitude * o;
        }
        return;
    }
    // Per axis, the region indices its coordinates blend, and per index the
    // coordinates that use it, with their term's place.
    struct Use {
        std::uint32_t coord;
        std::uint8_t term;
    };
    std::array<std::vector<std::pair<std::int64_t, std::vector<Use>>>, 3> uses;
    for (std::size_t a = 0; a < 3; ++a)
        for (std::size_t t = 0; t < blend[a].size(); ++t)
            for (int k = 0; k < blend[a][t].count; ++k) {
                const std::int64_t r = blend[a][t].index[k];
                auto it = std::find_if(uses[a].begin(), uses[a].end(), [r](const auto& u) { return u.first == r; });
                if (it == uses[a].end()) it = uses[a].insert(uses[a].end(), {r, {}});
                it->second.push_back({static_cast<std::uint32_t>(t), static_cast<std::uint8_t>(k)});
            }
    // Regions in ascending order on each axis, x's outermost: the order of
    // every point's blend terms (blendAt), so each point's sum takes its
    // terms in its own order as the regions are visited, with nothing kept
    // per term.
    for (std::size_t a = 0; a < 3; ++a)
        std::sort(uses[a].begin(), uses[a].end(), [](const auto& l, const auto& r) { return l.first < r.first; });
    std::vector<double> o(v.size(), 0.0);  // each point's blend, from +0.0
    std::array<std::vector<double>, 3> coords;
    for (const auto& [rx, ux] : uses[0])
        for (const auto& [ry, uy] : uses[1])
            for (const auto& [rz, uz] : uses[2]) {
                for (std::size_t a = 0; a < 3; ++a) coords[a].clear();
                for (const Use& x : ux) coords[0].push_back(axes[0][x.coord]);
                for (const Use& y : uy) coords[1].push_back(axes[1][y.coord]);
                for (const Use& z : uz) coords[2].push_back(axes[2][z.coord]);
                const KeyId region{tier, grid_, rx, ry, grid_ == KeyGrid::Cell ? rz : 0};
                const std::span<float> out = outBuf.take(ux.size() * uy.size() * uz.size());
                evaluate(prepared(region), octaves, coords[0], coords[1], coords[2], out);
                std::size_t at = 0;
                for (const Use& z : uz)
                    for (const Use& y : uy)
                        for (const Use& x : ux) {
                            const double w = blend[0][x.coord].weight[x.term] * blend[1][y.coord].weight[y.term] *
                                             blend[2][z.coord].weight[z.term];
                            o[x.coord + nx * (y.coord + ny * z.coord)] += w * static_cast<double>(out[at++]);
                        }
            }
    for (std::size_t s = 0; s < v.size(); ++s) v[s] += b.amplitude * o[s];
}

const NoiseField& FieldSampler::prepared(const KeyId& region) {
    const RegionData* data = nullptr;
    if (last_ < seen_.size() && seen_[last_].region == region) data = seen_[last_].data;
    for (std::size_t i = 0; !data && i < seen_.size(); ++i)
        if (seen_[i].region == region) data = seen_[last_ = i].data;
    if (!data) {
        data = &keys_.region(region);
        seen_.push_back({region, data});
        last_ = seen_.size() - 1;
    }
    const RegionData::Field& f = data->fields[terra::fieldId(field_)];
    FATAL_UNLESS(f.used && f.prepared, "a field sampled in a region of the other grid, or of a tier it has no band in");
    return f.band;
}

}  // namespace cartographer
