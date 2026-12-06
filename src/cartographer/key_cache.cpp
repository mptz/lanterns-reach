// The keys and their regions' data (key_cache.h).

#include "cartographer/key_cache.h"

#include <algorithm>

#include "fatal.h"

namespace cartographer {

RegionData deriveRegion(const KeyId& id, const Key& key) {
    RegionData r;
    r.key = key;
    for (int f = 0; f < terra::kFieldCount; ++f) {
        const auto field = static_cast<terra::Field>(f);
        if (terra::grid(field) != id.grid) continue;
        RegionData::Field& d = r.fields[static_cast<std::size_t>(f)];
        d.used = true;
        d.params = fieldParams(key, terra::fieldId(field), id.grid);  // the region's one BLAKE3 per field
        const auto octaves = terra::octaves(field);
        d.octaves.resize(octaves.size());
        d.prepared.assign(octaves.size(), 0);
        for (const terra::Octave& o : octaves) {
            if (o.tier != id.tier) continue;  // another tier's regions carry it
            d.octaves[o.index] = prepareOctave(d.params, id, o.index, o.wavelength, terra::noiseKind(field));
            d.prepared[o.index] = 1;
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

double FieldSampler::octave(Tier tier, std::uint32_t octave, double wavelength, const glm::dvec3& p) {
    double v = 0.0;
    forEachBlendTerm(tier, grid_, p, [&](const KeyId& region, double weight) {
        v += weight * evaluate(prepared(region, octave, wavelength), p);
    });
    return v;
}

void FieldSampler::addOctave(Tier tier, std::uint32_t octave, double wavelength, double amplitude,
                             const std::array<std::vector<double>, 3>& axes, std::span<double> v) {
    constexpr std::size_t kMaxTerms = 8;
    const std::size_t nx = axes[0].size(), ny = axes[1].size(), nz = axes[2].size();
    FATAL_UNLESS(nx * ny * nz == v.size() && (grid_ == KeyGrid::Cell || nz == 1), "an octave added to a grid of another size");
    // Per axis and coordinate, its blend (forEachBlendTerm's, per axis).
    std::array<std::vector<AxisBlend>, 3> blend;
    for (std::size_t a = 0; a < 3; ++a) {
        blend[a].resize(axes[a].size());
        for (std::size_t t = 0; t < axes[a].size(); ++t)
            blend[a][t] = a == 2 && grid_ == KeyGrid::Column ? AxisBlend{{0, 0}, {1.0, 0.0}, 1} : axisBlend(tier, axes[a][t]);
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
    weights_.resize(v.size() * kMaxTerms);
    values_.resize(v.size() * kMaxTerms);
    // Per region (a combination of axis indices): its points, each term's
    // weight and place in its point's blend order (x's term, then y's, then
    // z's, as forEachBlendTerm nests them).
    for (const auto& [rx, ux] : uses[0])
        for (const auto& [ry, uy] : uses[1])
            for (const auto& [rz, uz] : uses[2]) {
                slots_.clear();
                points_.clear();
                for (const Use& z : uz)
                    for (const Use& y : uy)
                        for (const Use& x : ux) {
                            const AxisBlend &bx = blend[0][x.coord], &by = blend[1][y.coord], &bz = blend[2][z.coord];
                            const std::size_t s = x.coord + nx * (y.coord + ny * z.coord);
                            const std::size_t term = (static_cast<std::size_t>(x.term) * static_cast<std::size_t>(by.count) + y.term) *
                                                         static_cast<std::size_t>(bz.count) + z.term;
                            const auto slot = static_cast<std::uint32_t>(s * kMaxTerms + term);
                            weights_[slot] = bx.weight[x.term] * by.weight[y.term] * bz.weight[z.term];
                            slots_.push_back(slot);
                            points_.emplace_back(axes[0][x.coord], axes[1][y.coord], axes[2][z.coord]);
                        }
                const KeyId region{tier, grid_, rx, ry, grid_ == KeyGrid::Cell ? rz : 0};
                out_.resize(points_.size());
                evaluate(prepared(region, octave, wavelength), points_, out_);
                for (std::size_t i = 0; i < slots_.size(); ++i) values_[slots_[i]] = out_[i];
            }
    // Per point, octave()'s sum: its terms in blend order from zero.
    for (std::size_t z = 0, s = 0; z < nz; ++z)
        for (std::size_t y = 0; y < ny; ++y)
            for (std::size_t x = 0; x < nx; ++x, ++s) {
                const auto count = static_cast<std::size_t>(blend[0][x].count * blend[1][y].count * blend[2][z].count);
                double o = 0.0;
                for (std::size_t k = 0; k < count; ++k) o += weights_[s * kMaxTerms + k] * static_cast<double>(values_[s * kMaxTerms + k]);
                v[s] += amplitude * o;
            }
}

const NoiseOctave& FieldSampler::prepared(const KeyId& region, std::uint32_t octave, double wavelength) {
    const RegionData* data = nullptr;
    if (last_ < seen_.size() && seen_[last_].region == region) data = seen_[last_].data;
    for (std::size_t i = 0; !data && i < seen_.size(); ++i)
        if (seen_[i].region == region) data = seen_[last_ = i].data;
    if (!data) {
        data = &keys_.region(region);
        seen_.push_back({region, data});
        last_ = seen_.size() - 1;
    }
    const RegionData::Field& f = data->fields[field_];
    FATAL_UNLESS(f.used, "a field sampled in a region of the other grid");
    // The generator's own octave: prepared with the region.
    const auto table = terra::octaves(static_cast<terra::Field>(field_));
    if (octave < table.size() && f.prepared[octave] && table[octave].wavelength == wavelength) return f.octaves[octave];
    for (const Other& o : others_)
        if (o.region == region && o.octave == octave && o.wavelength == wavelength) return o.prepared;
    others_.push_back({region, octave, wavelength, prepareOctave(f.params, region, octave, wavelength,
                                                                 terra::noiseKind(static_cast<terra::Field>(field_)))});
    return others_.back().prepared;
}

}  // namespace cartographer
