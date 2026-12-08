// The keys and their regions' data (key_cache.h).

#include "cartographer/key_cache.h"

#include <algorithm>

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
        d.params = fieldParams(key, terra::fieldId(field), id.grid);  // the region's one BLAKE3 per field
        for (const terra::Band& b : terra::bands(field)) {
            if (b.tier != id.tier) continue;  // another tier's regions carry it
            d.band = prepareField(d.params, id, b.top, terra::noiseKind(field), b.gain, terra::ridgedField(field),
                                  terra::ridgedWeighting(field));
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

void FieldSampler::addBand(const terra::Band& b, int octaves, const glm::dvec3& p, double& v, double factor) {
    forEachBlendTerm(b.tier, grid_, p, [&](const KeyId& region, double weight) {
        v += factor * (b.amplitude * weight * evaluate(prepared(region), octaves, p));
    });
}

void FieldSampler::addOctave(const terra::Band& b, int octave, const glm::dvec3& p, double& v) {
    forEachBlendTerm(b.tier, grid_, p, [&](const KeyId& region, double weight) {
        v += weight * evaluateOctave(prepared(region), octave, p);
    });
}

void FieldSampler::addBand(const terra::Band& b, int octaves, const std::array<std::vector<double>, 3>& axes,
                           std::span<double> v, std::span<const int> zCount, std::span<const double> factor) {
    add(b.tier, b.amplitude, octaves, -1, axes, v, zCount, factor);
}

void FieldSampler::addOctave(const terra::Band& b, int octave, const std::array<std::vector<double>, 3>& axes, std::span<double> v) {
    FATAL_UNLESS(grid_ == KeyGrid::Column && axes[2].size() == 1, "an octave alone of a 3D field");
    const std::size_t nx = axes[0].size(), ny = axes[1].size();
    FATAL_UNLESS(nx * ny == v.size(), "an octave added to a grid of another size");
    const OctavePlan& plan = octavePlan(b.tier, axes);
    thread_local ScratchBuffer<float> outBuf;
    for (const OctavePlan::Part& part : plan.parts) {
        const std::span<float> out = outBuf.take(part.index.size());
        {
            ZoneScopedN("sample.noise");
            evaluateOctaveAt(prepared(part.region), octave, part.tx, part.ty, out);
        }
        // As addBand's terms with amplitude and factor 1: 1 × (1 × w × n)
        // is w × n, and with one region 1 × (1 × n) is n.
        if (part.weight.empty() && part.index.size() == v.size())
            for (std::size_t k = 0; k < out.size(); ++k) v[k] += static_cast<double>(out[k]);  // one region: every point, in order
        else if (part.weight.empty())
            for (std::size_t k = 0; k < out.size(); ++k) v[part.index[k]] += static_cast<double>(out[k]);
        else
            for (std::size_t k = 0; k < out.size(); ++k) v[part.index[k]] += part.weight[k] * static_cast<double>(out[k]);
    }
}

const FieldSampler::OctavePlan& FieldSampler::octavePlan(Tier tier, const std::array<std::vector<double>, 3>& axes) {
    for (const OctavePlan& p : plans_)
        if (p.tier == tier && p.xs == axes[0] && p.ys == axes[1]) return p;
    OctavePlan plan;
    plan.tier = tier;
    plan.xs = axes[0];
    plan.ys = axes[1];
    const std::size_t nx = axes[0].size(), ny = axes[1].size();
    std::array<std::vector<AxisBlend>, 2> blend;
    for (std::size_t a = 0; a < 2; ++a)
        for (const double c : axes[a]) blend[a].push_back(axisBlend(tier, c));
    bool one = true;
    for (std::size_t a = 0; a < 2 && one; ++a)
        for (const AxisBlend& ab : blend[a]) one = one && ab.count == 1 && ab.index[0] == blend[a][0].index[0];
    if (one) {
        OctavePlan::Part part;
        part.region = KeyId{tier, grid_, blend[0][0].index[0], blend[1][0].index[0], 0};
        part.tx.resize(nx * ny);
        part.ty.resize(nx * ny);
        octaveCoordinates(prepared(part.region), axes[0], axes[1], part.tx, part.ty);
        for (std::uint32_t k = 0; k < nx * ny; ++k) part.index.push_back(k);
        plan.parts.push_back(std::move(part));
    } else {
        // Per axis, the region indices its coordinates blend, ascending, x's
        // outermost (blendAt's order of a point's terms, as addBand).
        struct Use {
            std::uint32_t coord;
            std::uint8_t term;
        };
        std::array<std::vector<std::pair<std::int64_t, std::vector<Use>>>, 2> uses;
        for (std::size_t a = 0; a < 2; ++a) {
            for (std::size_t t = 0; t < blend[a].size(); ++t)
                for (int k = 0; k < blend[a][t].count; ++k) {
                    const std::int64_t r = blend[a][t].index[k];
                    auto it = std::find_if(uses[a].begin(), uses[a].end(), [r](const auto& u) { return u.first == r; });
                    if (it == uses[a].end()) it = uses[a].insert(uses[a].end(), {r, {}});
                    it->second.push_back({static_cast<std::uint32_t>(t), static_cast<std::uint8_t>(k)});
                }
            std::sort(uses[a].begin(), uses[a].end(), [](const auto& l, const auto& r) { return l.first < r.first; });
        }
        std::vector<double> xs, ys;
        for (const auto& [rx, ux] : uses[0])
            for (const auto& [ry, uy] : uses[1]) {
                OctavePlan::Part part;
                part.region = KeyId{tier, grid_, rx, ry, 0};
                xs.clear();
                ys.clear();
                for (const Use& x : ux) xs.push_back(axes[0][x.coord]);
                for (const Use& y : uy) ys.push_back(axes[1][y.coord]);
                part.tx.resize(xs.size() * ys.size());
                part.ty.resize(xs.size() * ys.size());
                octaveCoordinates(prepared(part.region), xs, ys, part.tx, part.ty);
                for (const Use& y : uy)
                    for (const Use& x : ux) {
                        part.index.push_back(static_cast<std::uint32_t>(x.coord + nx * y.coord));
                        // (wx × wy) × wz, wz 1 in 2D: as forEachBlendTerm's.
                        part.weight.push_back(blend[0][x.coord].weight[x.term] * blend[1][y.coord].weight[y.term] * 1.0);
                    }
                plan.parts.push_back(std::move(part));
            }
    }
    plans_.push_back(std::move(plan));
    return plans_.back();
}

void FieldSampler::add(Tier tier, double amplitude, int octaves, int single, const std::array<std::vector<double>, 3>& axes,
                       std::span<double> v, std::span<const int> zCount, std::span<const double> factor) {
    const terra::Band b{tier, 0, 0, 0.0, amplitude, 0.0f};  // only its tier and amplitude are read
    // The band's octaves, or the one octave alone.
    const auto noise = [&](const NoiseField& f, std::span<const double> xs, std::span<const double> ys, std::span<const double> zs,
                           std::span<const int> counts, std::span<float> out) {
        return single >= 0 ? evaluateOctave(f, single, xs, ys, zs, counts, out) : evaluate(f, octaves, xs, ys, zs, counts, out);
    };
    // Scratch kept per thread: the noise's values for a region's points.
    thread_local ScratchBuffer<float> outBuf;
    const std::size_t nx = axes[0].size(), ny = axes[1].size(), nz = axes[2].size();
    FATAL_UNLESS(nx * ny * nz == v.size() && (grid_ == KeyGrid::Cell || nz == 1), "an octave added to a grid of another size");
    FATAL_UNLESS(zCount.empty() || zCount.size() == nx * ny, "a z count per column of another grid");
    FATAL_UNLESS(factor.empty() || (factor.size() == nx * ny && grid_ == KeyGrid::Column), "a factor per column of another grid, or of a 3D one");
    // The column's factor (1 without).
    auto scale = [&](std::size_t i, std::size_t j) { return factor.empty() ? 1.0 : factor[i + nx * j]; };
    // Whether the point (i, j, k) is sampled: all, or the first zCount of its column.
    auto kept = [&](std::size_t i, std::size_t j, std::size_t k) {
        return zCount.empty() || static_cast<int>(k) < zCount[i + nx * j];
    };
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
        {
            ZoneScopedN("sample.noise");
            (void)noise(prepared(region), axes[0], axes[1], axes[2], zCount, out);
        }
        // Weight 1: amplitude × 1 × value, the same bits as below.
        std::size_t at = 0;
        for (std::size_t k = 0; k < nz; ++k)
            for (std::size_t j = 0; j < ny; ++j)
                for (std::size_t i = 0; i < nx; ++i)
                    if (kept(i, j, k)) v[i + nx * (j + ny * k)] += scale(i, j) * (b.amplitude * static_cast<double>(out[at++]));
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
    // terms in its own order as the regions are visited, added straight to
    // v with nothing kept per term or per point.
    for (std::size_t a = 0; a < 3; ++a)
        std::sort(uses[a].begin(), uses[a].end(), [](const auto& l, const auto& r) { return l.first < r.first; });
    std::array<std::vector<double>, 3> coords;
    std::vector<int> subCount;  // per column of a region's points, how many of its z are kept
    for (const auto& [rx, ux] : uses[0])
        for (const auto& [ry, uy] : uses[1])
            for (const auto& [rz, uz] : uses[2]) {
                for (std::size_t a = 0; a < 3; ++a) coords[a].clear();
                for (const Use& x : ux) coords[0].push_back(axes[0][x.coord]);
                for (const Use& y : uy) coords[1].push_back(axes[1][y.coord]);
                for (const Use& z : uz) coords[2].push_back(axes[2][z.coord]);
                subCount.clear();
                if (!zCount.empty())
                    for (const Use& y : uy)
                        for (const Use& x : ux) {
                            int c = 0;  // uz is in ascending coordinate order, so the kept ones lead
                            while (c < static_cast<int>(uz.size()) && kept(x.coord, y.coord, uz[static_cast<std::size_t>(c)].coord)) ++c;
                            subCount.push_back(c);
                        }
                const KeyId region{tier, grid_, rx, ry, grid_ == KeyGrid::Cell ? rz : 0};
                const std::span<float> out = outBuf.take(ux.size() * uy.size() * uz.size());
                {
                    ZoneScopedN("sample.noise");
                    (void)noise(prepared(region), coords[0], coords[1], coords[2], subCount, out);
                }
                std::size_t at = 0;
                for (const Use& z : uz)
                    for (const Use& y : uy)
                        for (const Use& x : ux) {
                            if (!kept(x.coord, y.coord, z.coord)) continue;
                            const double w = blend[0][x.coord].weight[x.term] * blend[1][y.coord].weight[y.term] *
                                             blend[2][z.coord].weight[z.term];
                            v[x.coord + nx * (y.coord + ny * z.coord)] += scale(x.coord, y.coord) * (b.amplitude * w * static_cast<double>(out[at++]));
                        }
            }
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
