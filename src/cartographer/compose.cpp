// Sampling (compose.h) and grids (grid.h).

#include "cartographer/compose.h"
#include "cartographer/key_cache.h"

#include <cmath>
#include <numbers>
#include <utility>

#include "cartographer/terra_toy.h"
#include "cartographer/terrain.h"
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
             content_.top->material.size() * sizeof(WorldgenMaterial) + content_.top->beneath.size() * sizeof(SideRun);
    if (content_.brick) b += content_.brick->indexBytes() + content_.brick->paletteBytes();
    return b;
}

// --- sampling --------------------------------------------------------------

Grid emptyGrid(const Region& r, std::int64_t spacing, bool threeD) {
    std::array<std::int64_t, 3> origin{};
    std::array<int, 3> n{1, 1, 1};
    const int apron = threeD ? kApronSamples : kApron2D;  // v0.2.42: the 2D's wider
    for (int a = 0; a < (threeD ? 3 : 2); ++a) {
        const auto ua = static_cast<std::size_t>(a);
        FATAL_UNLESS(r.min[ua] % spacing == 0 && r.size[ua] % spacing == 0, "a region off its grid's lattice");
        origin[ua] = r.min[ua] - apron * spacing;
        n[ua] = static_cast<int>(r.size[ua] / spacing) + 1 + 2 * apron;
    }
    return Grid(origin, spacing, n, {});
}

Grid sampleField(terra::Field field, const Region& region, std::int64_t spacing, const KeyView& keys, const Grid* landmass,
                 const Grid* openness, Grid* opennessOut) {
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
    // Caves: per column, the samples where they can cut (z ascending, so they
    // lead): below `surface` by at least the safe depth along the normal
    // (v0.2.42 a, c: (surface − z) · cos θ, the depth the bias reads; the
    // column's slope by the same gradient as the node's surface fields, so
    // the same values at every sample a node uses). Above that the caves
    // can't cut whatever they are, so those samples are left at 0 (solid by
    // the bias alone) and never sampled.
    std::vector<int> zCount;
    if (field == terra::Field::Caves) {
        // `landmass` the 2D grid over the same box (its apron the wider,
        // kApron2D): the gradient over all of it, as the node's surface
        // fields take it, so a column near the 3D apron's edge gets the same
        // central slope there, not a one-sided one (v0.2.42).
        FATAL_UNLESS(landmass && landmass->spacing() == spacing, "caves sampled without the surface over their columns");
        FATAL_UNLESS(openness && openness->spacing() == spacing && openness->origin() == landmass->origin() && openness->size() == landmass->size(),
                     "caves sampled without the openness over their columns");
        const auto& m = landmass->size();
        const auto ox = (g.origin()[0] - landmass->origin()[0]) / spacing, oy = (g.origin()[1] - landmass->origin()[1]) / spacing;
        FATAL_UNLESS(ox >= 0 && oy >= 0 && (g.origin()[0] - landmass->origin()[0]) % spacing == 0 &&
                         (g.origin()[1] - landmass->origin()[1]) % spacing == 0 && ox + n[0] <= m[0] && oy + n[1] <= m[1],
                     "caves sampled without the surface over their columns");
        const int o0 = static_cast<int>(ox), o1 = static_cast<int>(oy);
        const double safe = terra::safeDepth();
        std::vector<float> heights(landmass->values().size()), dx, dy;
        for (std::size_t k = 0; k < heights.size(); ++k) heights[k] = static_cast<float>(terra::surface(static_cast<double>(landmass->values()[k])));
        gradient(heights, m[0], m[1], static_cast<double>(spacing), dx, dy);
        zCount.resize(static_cast<std::size_t>(n[0]) * static_cast<std::size_t>(n[1]));
        for (int j = 0; j < n[1]; ++j)
            for (int i = 0; i < n[0]; ++i) {
                const double s = terra::surface(static_cast<double>(landmass->at(i + o0, j + o1)));
                const std::size_t at = static_cast<std::size_t>(i + o0 + m[0] * (j + o1));
                const double cos = terra::columnSoil(s, static_cast<double>(dx[at]), static_cast<double>(dy[at]), 0.0).cos;
                // v0.2.42 g3: the crust's profile is read at e ÷ f, with e ≤
                // d⊥ and f no less than the column's least factor, so the
                // caves can cut only where d⊥ ≥ least · safe (the safe band
                // per column).
                const double band = safe * (1.0 - terra::crustOpening(static_cast<double>(openness->at(i + o0, j + o1)), s));
                int c = 0;
                // Sampled to d⊥ == band inclusive: there the strength is at the
                // bound and the caves at −bound would cut, so it can't be skipped.
                while (c < n[2] && axes[2][static_cast<std::size_t>(c)] < s && (s - axes[2][static_cast<std::size_t>(c)]) * cos >= band) ++c;
                zCount[static_cast<std::size_t>(i + n[0] * j)] = c;
            }
    }
    const double finest = terra::finestSampled(spacing);
    if (field != terra::Field::Landmass) {
        for (const terra::Band& b : terra::bands(field)) {
            const int octaves = terra::octavesSampled(b, terra::sampledInFull(field) ? 0.0 : finest);
            if (octaves == 0) continue;
            ZoneScopedN("sample.band");
            sampler.addBand(b, octaves, axes, v, zCount);
        }
    } else {
        // landmass, the mountains, the terrace control and erosion by the
        // per-octave engine (terra::schedule, terra::shape), each octave
        // blended over key regions first, as estimateSurface.
        terra::ShapeGrid state(count);
        double sigmaE = 0.0;  // E's spread as far as this grid samples it
        std::vector<double> noise(count);
        FieldSampler mountains(keys, terra::Field::Mountains), control(keys, terra::Field::Terraces), erosion(keys, terra::Field::Erosion);
        FieldSampler landStyle(keys, terra::Field::LandStyle), ridgeStyle(keys, terra::Field::RidgeStyle);
        for (const terra::Step& step : terra::schedule()) {
            if (!terra::sampled(step, finest)) continue;
            if (step.field == terra::Field::Erosion) sigmaE = step.sigmaE;
            FieldSampler& from = step.field == terra::Field::Landmass    ? sampler
                                 : step.field == terra::Field::Mountains ? mountains
                                 : step.field == terra::Field::Erosion   ? erosion
                                 : step.field == terra::Field::LandStyle ? landStyle
                                 : step.field == terra::Field::RidgeStyle ? ridgeStyle
                                                                          : control;
            std::fill(noise.begin(), noise.end(), 0.0);
            {
                ZoneScopedN("sample.octave");
                from.addOctave(step.band, step.octave, axes, noise);
            }
            ZoneScopedN("sample.shape");
            terra::shape(step, noise, state);
        }
        terra::finish(state);
        for (std::size_t s = 0; s < count; ++s) v[s] = state.f[s];
        if (opennessOut) {
            std::vector<float> e(count);
            for (std::size_t s = 0; s < count; ++s) e[s] = static_cast<float>(sigmaE > 0.0 ? state.e[s] / sigmaE : 0.0);
            *opennessOut = Grid(g.origin(), spacing, n, std::move(e));
        }
        // The mountains over the base (terra::withMountains), from `trigger`
        // (in full), M and L, as estimateSurface.
        if (terra::mountainsOn()) {
            TracyCZoneN(fields, "sample.mountainFields", 1);
            const Grid pv = sampleField(terra::Field::Trigger, region, spacing, keys);
            TracyCZoneEnd(fields);
            ZoneScopedN("sample.mountains");
            std::size_t s = 0;
            for (int j = 0; j < n[1]; ++j)
                for (int i = 0; i < n[0]; ++i, ++s)
                    v[s] = terra::withMountains(v[s], state.r[s], static_cast<double>(pv.at(i, j)), state.l[s]);
        }
    }
    std::vector<float> out;
    out.reserve(count);
    for (std::size_t s = 0; s < count; ++s) out.push_back(static_cast<float>(v[s]));
    return Grid(g.origin(), spacing, n, std::move(out));
}

}  // namespace cartographer
