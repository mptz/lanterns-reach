// Sampling (compose.h) and grids (grid.h).

#include "cartographer/compose.h"
#include "cartographer/key_cache.h"

#include <utility>

#include "cartographer/terra_toy.h"
#include "fatal.h"
#include "profiling.h"

namespace cartographer {

// --- grids -----------------------------------------------------------------

Grid::Grid(std::array<std::int64_t, 3> origin, std::int64_t spacing, std::array<int, 3> n, std::vector<float> values)
    : origin_(origin), spacing_(spacing), n_(n), values_(std::move(values)) {
    FATAL_UNLESS(spacing_ >= 1 && n_[0] >= 1 && n_[1] >= 1 && n_[2] >= 1, "a grid with no samples");
    FATAL_UNLESS(values_.empty() || values_.size() == static_cast<std::size_t>(n_[0]) * static_cast<std::size_t>(n_[1]) *
                                                             static_cast<std::size_t>(n_[2]),
                 "a grid's values don't match its size");
}

Grid Grid::block(std::array<int, 3> start, std::array<int, 3> n) const {
    for (std::size_t a = 0; a < 3; ++a)
        FATAL_UNLESS(start[a] >= 0 && n[a] >= 1 && start[a] + n[a] <= n_[a], "a grid block outside its grid");
    std::vector<float> v;
    v.reserve(static_cast<std::size_t>(n[0]) * static_cast<std::size_t>(n[1]) * static_cast<std::size_t>(n[2]));
    for (int k = 0; k < n[2]; ++k)
        for (int j = 0; j < n[1]; ++j)
            for (int i = 0; i < n[0]; ++i) v.push_back(at(start[0] + i, start[1] + j, start[2] + k));
    return Grid(position(start[0], start[1], start[2]), spacing_, n, std::move(v));
}

std::size_t NodeData::bytes() const {
    std::size_t b = sizeof(*this);
    for (const FieldGrid& f : fields_) b += sizeof(f) + f.grid.values().size() * sizeof(float);
    if (content_.top)
        b += (content_.top->top.values().size() + content_.top->surface.size()) * sizeof(float) +
             (content_.top->material.size() + content_.top->beneath.size()) * sizeof(WorldgenMaterial);
    if (content_.brick) b += content_.brick->indexBytes() + content_.brick->paletteBytes();
    return b;
}

// --- sampling --------------------------------------------------------------

Grid emptyGrid(const Region& r, std::int64_t spacing, bool threeD) {
    std::array<std::int64_t, 3> origin{};
    std::array<int, 3> n{1, 1, 1};
    for (int a = 0; a < (threeD ? 3 : 2); ++a) {
        const auto ua = static_cast<std::size_t>(a);
        FATAL_UNLESS(r.min[ua] % spacing == 0 && r.size[ua] % spacing == 0, "a region off its grid's lattice");
        origin[ua] = r.min[ua] - kApronSamples * spacing;
        n[ua] = static_cast<int>(r.size[ua] / spacing) + 1 + 2 * kApronSamples;
    }
    return Grid(origin, spacing, n, {});
}

Grid sampleField(terra::Field field, const Region& region, std::int64_t spacing, const KeyView& keys, const Grid* landmass) {
    ZoneScopedN("cartographer.sampleField");
    const bool threeD = terra::is3D(field);
    const Grid g = emptyGrid(region, spacing, threeD);
    const auto& n = g.size();
    const std::size_t count = static_cast<std::size_t>(n[0]) * static_cast<std::size_t>(n[1]) * static_cast<std::size_t>(n[2]);
    std::vector<double> v(count, 0.0);  // every sample's sum starts from +0.0 (the probe's too)
    FieldSampler sampler(keys, field);
    // The grid's coordinates per axis (z 0 in 2D).
    std::array<std::vector<double>, 3> axes;
    for (std::size_t a = 0; a < 3; ++a)
        for (int t = 0; t < n[a]; ++t)
            axes[a].push_back(a == 2 && !threeD ? 0.0 : static_cast<double>(g.origin()[a] + t * spacing));
    // Caves: per column, the samples below `surface` (z ascending, so they lead).
    std::vector<int> zCount;
    if (field == terra::Field::Caves) {
        FATAL_UNLESS(landmass && landmass->spacing() == spacing && landmass->origin()[0] == g.origin()[0] &&
                         landmass->origin()[1] == g.origin()[1] && landmass->size()[0] == n[0] && landmass->size()[1] == n[1],
                     "caves sampled without the surface over their columns");
        zCount.resize(static_cast<std::size_t>(n[0]) * static_cast<std::size_t>(n[1]));
        for (int j = 0; j < n[1]; ++j)
            for (int i = 0; i < n[0]; ++i) {
                const double s = terra::surface(static_cast<double>(landmass->at(i, j)));
                int c = 0;
                while (c < n[2] && axes[2][static_cast<std::size_t>(c)] < s) ++c;
                zCount[static_cast<std::size_t>(i + n[0] * j)] = c;
            }
    }
    const double finest = terra::finestSampled(spacing);
    // landmass's far, mid and near bands, scaled per column by the erosion
    // fields (terra::erosionGain), each term as it is added (as
    // estimateSurface): the percentiles once a column, the factors once a
    // band and column.
    std::vector<terra::ErosionAt> erosion;
    std::vector<double> factor;
    if (field == terra::Field::Landmass) {
        TracyCZoneN(fields, "sample.erosionFields", 1);
        const Grid g0 = sampleField(terra::Field::Erosion, region, spacing, keys);
        const Grid g1 = sampleField(terra::Field::ErosionDetail, region, spacing, keys);
        TracyCZoneEnd(fields);
        ZoneScopedN("sample.erosionPercentiles");
        erosion.reserve(count);
        for (int j = 0; j < n[1]; ++j)
            for (int i = 0; i < n[0]; ++i) erosion.push_back(terra::erosionAt(static_cast<double>(g0.at(i, j)), static_cast<double>(g1.at(i, j))));
        factor.resize(count);
    }
    for (const terra::Band& b : terra::bands(field)) {
        const int octaves = terra::octavesSampled(b, terra::sampledInFull(field) ? 0.0 : finest);
        if (octaves == 0) continue;
        const bool scaled = !erosion.empty() && b.tier != Tier::Continental;
        if (scaled) {
            ZoneScopedN("sample.erosionFactors");
            const terra::ErosionCurve curve = terra::erosionCurve(b.tier);
            for (std::size_t s = 0; s < count; ++s) factor[s] = terra::erosionGain(curve, erosion[s]);
        }
        ZoneScopedN("sample.band");
        sampler.addBand(b, octaves, axes, v, zCount, scaled ? std::span<const double>(factor) : std::span<const double>());
    }
    // The mountain ranges over the base (terra::withMountains), from
    // `ranges` (in full) and `mountains` (its octaves this spacing samples),
    // as estimateSurface.
    if (field == terra::Field::Landmass && terra::mountainsOn()) {
        TracyCZoneN(fields, "sample.mountainFields", 1);
        const Grid q = sampleField(terra::Field::Ranges, region, spacing, keys);
        const Grid m = sampleField(terra::Field::Mountains, region, spacing, keys);
        const Grid pv = sampleField(terra::Field::Massifs, region, spacing, keys);
        TracyCZoneEnd(fields);
        ZoneScopedN("sample.mountains");
        std::size_t s = 0;
        for (int j = 0; j < n[1]; ++j)
            for (int i = 0; i < n[0]; ++i, ++s) v[s] = terra::withMountains(v[s], static_cast<double>(q.at(i, j)), static_cast<double>(m.at(i, j)),
                                                                        static_cast<double>(pv.at(i, j)));
    }
    // The terraces (terra::withTerraces): each band of `terraces` summed on
    // its own and quantised (terra::terraceBand), then by the smooth max
    // with `strata`'s offset, as estimateSurface.
    if (field == terra::Field::Landmass && terra::terracesOn()) {
        TracyCZoneN(fields, "sample.terraceFields", 1);
        std::vector<double> t(count, 0.0), band(count);
        FieldSampler ts(keys, terra::Field::Terraces);
        for (const terra::Band& b : terra::bands(terra::Field::Terraces)) {
            const int octaves = terra::octavesSampled(b, finest);
            if (octaves == 0) continue;
            std::fill(band.begin(), band.end(), 0.0);
            ts.addBand(b, octaves, axes, band);
            for (std::size_t s = 0; s < count; ++s) t[s] += terra::terraceBand(b.tier, band[s], erosion[s]);
        }
        const Grid st = sampleField(terra::Field::Strata, region, spacing, keys);
        TracyCZoneEnd(fields);
        ZoneScopedN("sample.terraces");
        std::size_t s = 0;
        for (int j = 0; j < n[1]; ++j)
            for (int i = 0; i < n[0]; ++i, ++s) v[s] = terra::withTerraces(v[s], t[s], static_cast<double>(st.at(i, j)));
    }
    std::vector<float> out;
    out.reserve(count);
    for (std::size_t s = 0; s < count; ++s) out.push_back(static_cast<float>(v[s]));
    return Grid(g.origin(), spacing, n, std::move(out));
}

}  // namespace cartographer
