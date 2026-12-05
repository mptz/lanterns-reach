// The keys and their regions' data (key_cache.h).

#include "cartographer/key_cache.h"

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
            d.octaves[o.index] = prepareToyOctave(d.params, o.index, o.wavelength, id.grid);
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

const ToyOctave& FieldSampler::prepared(const KeyId& region, std::uint32_t octave, double wavelength) {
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
    others_.push_back({region, octave, wavelength, prepareToyOctave(f.params, octave, wavelength, grid_)});
    return others_.back().prepared;
}

}  // namespace cartographer
