// Composition (compose.h) and grids (grid.h).

#include "cartographer/compose.h"
#include "cartographer/key_cache.h"

#include <utility>

#include "cartographer/terra_toy.h"
#include "cartographer/toy_noise.h"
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
        b += (content_.top->top.values().size() + content_.top->water.values().size()) * sizeof(float) +
             (content_.top->material.size() + content_.top->beneath.size()) * sizeof(WorldgenMaterial);
    if (content_.brick) b += content_.brick->indexBytes() + content_.brick->paletteBytes();
    return b;
}

// --- composition -----------------------------------------------------------

namespace {

// One axis of the interpolation: for each output sample, its parent samples
// (one, copied, or four) and their weights.
struct AxisTerms {
    struct Terms {
        int first = 0;   // the first parent index
        int count = 1;   // 1 (on the parent's lattice) or 4 (halfway)
    };
    std::vector<Terms> terms;
};

constexpr double kDD[4] = {-1.0 / 16.0, 9.0 / 16.0, 9.0 / 16.0, -1.0 / 16.0};

AxisTerms axisTerms(std::int64_t origin, std::int64_t spacing, int n, std::int64_t parentOrigin,
                    std::int64_t parentSpacing, int parentN) {
    FATAL_UNLESS(parentSpacing == spacing || parentSpacing == 2 * spacing,
                 "interpolation from a grid neither the same nor twice the spacing");
    AxisTerms a;
    a.terms.resize(static_cast<std::size_t>(n));
    for (int t = 0; t < n; ++t) {
        const std::int64_t rel = origin + t * spacing - parentOrigin;
        FATAL_UNLESS(rel % spacing == 0, "a grid off its parent's lattice");
        AxisTerms::Terms& out = a.terms[static_cast<std::size_t>(t)];
        if (rel % parentSpacing == 0) {
            out = {static_cast<int>(rel / parentSpacing), 1};
        } else {
            out = {static_cast<int>((rel - spacing) / parentSpacing) - 1, 4};
        }
        FATAL_UNLESS(out.first >= 0 && out.first + out.count <= parentN,
                     "interpolation reaches past the parent's apron");
    }
    return a;
}

// sum = 0; sum += w_i · v_i, in index order (the same expression for every
// sample, in every grid).
template <class Get>
double combine(const AxisTerms::Terms& t, Get&& get) {
    double sum = 0.0;
    if (t.count == 1) {
        sum += 1.0 * get(t.first);
    } else {
        for (int i = 0; i < 4; ++i) sum += kDD[i] * get(t.first + i);
    }
    return sum;
}

}  // namespace

Region alignedOut(const Region& r, int log2, bool threeD) {
    const std::int64_t size = std::int64_t{1} << log2;
    Region out = r;
    for (int a = 0; a < (threeD ? 3 : 2); ++a) {
        const std::int64_t lo = r.min[static_cast<std::size_t>(a)] & ~(size - 1);
        const std::int64_t hi = r.min[static_cast<std::size_t>(a)] + r.size[static_cast<std::size_t>(a)];
        const std::int64_t hiUp = (hi + size - 1) & ~(size - 1);
        out.min[static_cast<std::size_t>(a)] = lo;
        out.size[static_cast<std::size_t>(a)] = hiUp - lo;
    }
    return out;
}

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

std::vector<double> interpolate(const Grid& parent, const Grid& g) {
    const auto& n = g.size();
    const auto& pn = parent.size();
    const bool threeD = g.is3D();
    FATAL_UNLESS(threeD == parent.is3D(), "interpolating between 2D and 3D grids");
    const AxisTerms ax = axisTerms(g.origin()[0], g.spacing(), n[0], parent.origin()[0], parent.spacing(), pn[0]);
    const AxisTerms ay = axisTerms(g.origin()[1], g.spacing(), n[1], parent.origin()[1], parent.spacing(), pn[1]);
    const AxisTerms az = threeD ? axisTerms(g.origin()[2], g.spacing(), n[2], parent.origin()[2], parent.spacing(), pn[2])
                                : AxisTerms{{AxisTerms::Terms{0, 1}}};
    const auto sx = static_cast<std::size_t>(n[0]), sy = static_cast<std::size_t>(n[1]), sz = static_cast<std::size_t>(n[2]);
    const auto py = static_cast<std::size_t>(pn[1]), pz = static_cast<std::size_t>(pn[2]);
    // Along x: (out x, parent y, parent z).
    std::vector<double> a(sx * py * pz);
    for (std::size_t k = 0; k < pz; ++k)
        for (std::size_t j = 0; j < py; ++j)
            for (std::size_t i = 0; i < sx; ++i)
                a[i + sx * (j + py * k)] = combine(ax.terms[i], [&](int x) {
                    return static_cast<double>(parent.at(x, static_cast<int>(j), static_cast<int>(k)));
                });
    // Along y: (out x, out y, parent z).
    std::vector<double> b(sx * sy * pz);
    for (std::size_t k = 0; k < pz; ++k)
        for (std::size_t j = 0; j < sy; ++j)
            for (std::size_t i = 0; i < sx; ++i)
                b[i + sx * (j + sy * k)] =
                    combine(ay.terms[j], [&](int y) { return a[i + sx * (static_cast<std::size_t>(y) + py * k)]; });
    // Along z.
    std::vector<double> c(sx * sy * sz);
    for (std::size_t k = 0; k < sz; ++k)
        for (std::size_t j = 0; j < sy; ++j)
            for (std::size_t i = 0; i < sx; ++i)
                c[i + sx * (j + sy * k)] =
                    combine(az.terms[k], [&](int z) { return b[i + sx * (j + sy * static_cast<std::size_t>(z))]; });
    return c;
}

Grid composeLevel(std::uint32_t field, int binLog2, const Region& region, std::int64_t spacing, bool threeD,
                  const Grid* parent, const KeyView& keys) {
    ZoneScopedN("cartographer.composeLevel");
    const Grid g = emptyGrid(region, spacing, threeD);
    const auto& n = g.size();
    const std::size_t count = static_cast<std::size_t>(n[0]) * static_cast<std::size_t>(n[1]) * static_cast<std::size_t>(n[2]);
    std::vector<double> v = parent ? interpolate(*parent, g) : std::vector<double>(count, 0.0);
    const auto f = static_cast<terra::Field>(field);
    FieldSampler sampler(keys, field, terra::grid(f));
    for (const terra::Octave& o : terra::octaves(f)) {
        if (o.binLog2 != binLog2) continue;
        std::size_t s = 0;
        for (int k = 0; k < n[2]; ++k)
            for (int j = 0; j < n[1]; ++j)
                for (int i = 0; i < n[0]; ++i, ++s) {
                    const auto p = g.position(i, j, k);
                    const glm::dvec3 at(static_cast<double>(p[0]), static_cast<double>(p[1]),
                                        threeD ? static_cast<double>(p[2]) : 0.0);
                    v[s] += o.amplitude * sampler.octave(o.tier, o.index, o.wavelength, at);
                }
    }
    std::vector<float> out(count);
    for (std::size_t s = 0; s < count; ++s) out[s] = static_cast<float>(v[s]);
    return Grid(g.origin(), spacing, n, std::move(out));
}

}  // namespace cartographer
