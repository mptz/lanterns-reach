// beacon --dump-terrain (terrain_dump.h).

#include "terrain_dump.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <variant>
#include <vector>

#include "cartographer/cartographer.h"
#include "cartographer/terra_toy.h"
#include "cartographer/terrain.h"
#include "log.h"
#include "png_write.h"

namespace {

using namespace cartographer;
namespace terra = cartographer::terra;

struct Rgb {
    double r, g, b;
};
Rgb mix(Rgb a, Rgb b, double t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }

// Elevation colours (units, about feet): sea floors by depth, land from
// lowland green to snow.
Rgb heightColour(double h) {
    if (h <= terra::kSeaLevel) {
        const double d = std::clamp(-h / 600.0, 0.0, 1.0);
        return mix({70, 140, 210}, {15, 35, 90}, d);
    }
    struct Stop {
        double h;
        Rgb c;
    };
    static constexpr Stop kStops[] = {{0, {80, 150, 70}},     {200, {120, 165, 80}}, {500, {165, 150, 95}},
                                      {900, {140, 115, 90}},  {1300, {150, 150, 150}}, {1700, {245, 245, 250}}};
    for (std::size_t i = 1; i < std::size(kStops); ++i)
        if (h <= kStops[i].h) return mix(kStops[i - 1].c, kStops[i].c, (h - kStops[i - 1].h) / (kStops[i].h - kStops[i - 1].h));
    return kStops[std::size(kStops) - 1].c;
}

Rgb materialColour(WorldgenMaterial m) {
    if (m == terra::kGrass) return {90, 160, 60};
    if (m == terra::kDirt) return {130, 95, 60};
    if (m == terra::kStone) return {125, 125, 128};
    if (m == terra::kGravel) return {160, 150, 135};
    if (m == terra::kWater) return {55, 100, 200};
    return {205, 225, 250};  // air
}

class Image {
public:
    Image(int w, int h) : w_(w), h_(h), rgb_(static_cast<std::size_t>(w * h) * 3, 0) {}
    void set(int x, int y, Rgb c) {
        const auto i = static_cast<std::size_t>(x + w_ * y) * 3;
        rgb_[i] = static_cast<std::uint8_t>(std::clamp(c.r, 0.0, 255.0));
        rgb_[i + 1] = static_cast<std::uint8_t>(std::clamp(c.g, 0.0, 255.0));
        rgb_[i + 2] = static_cast<std::uint8_t>(std::clamp(c.b, 0.0, 255.0));
    }
    // Nearest-neighbour enlargement, so samples stay visible as squares.
    Image scaled(int k) const {
        Image o(w_ * k, h_ * k);
        for (int y = 0; y < o.h_; ++y)
            for (int x = 0; x < o.w_; ++x) {
                const auto s = static_cast<std::size_t>(x / k + w_ * (y / k)) * 3, d = static_cast<std::size_t>(x + o.w_ * y) * 3;
                std::copy_n(&rgb_[s], 3, &o.rgb_[d]);
            }
        return o;
    }
    bool write(const std::string& path) const {
        const bool ok = writePngRgb(path, static_cast<std::uint32_t>(w_), static_cast<std::uint32_t>(h_), rgb_);
        if (!ok) LOG_ERROR(Worldgen, "dump-terrain: cannot write %s", path.c_str());
        return ok;
    }

private:
    int w_, h_;
    std::vector<std::uint8_t> rgb_;
};

class Session {
public:
    explicit Session(const std::string& seed) : deriver_(*WorldSeed::fromString(seed), Dimension::Terra) {
        cart_.setRegenerationInterval(0);  // the tool's timings shouldn't include checks
    }

    const NodeData& root(const NodeBox& anyBox) {
        const std::int64_t mask = ~((std::int64_t{1} << kRootLog2) - 1);
        const NodeBox r{NodeKind::Column, {anyBox.min.x & mask, anyBox.min.y & mask, 0}, kRootLog2};
        const auto key = std::make_pair(r.min.x, r.min.y);
        auto it = roots_.find(key);
        if (it == roots_.end()) it = roots_.emplace(key, run({Dimension::Terra, r}, nullptr)).first;
        return it->second.nodes()[0];
    }
    Result node(const NodeBox& b) { return run({Dimension::Terra, b}, &root(b)); }
    double milliseconds() const { return ms_; }
    std::size_t requests() const { return requests_; }

private:
    Result run(const Request& q, const NodeData* rootData) {
        for (const KeyId& k : requiredKeys(q).keys) cart_.giveKey(k, deriver_.derive(k));
        const auto t0 = std::chrono::steady_clock::now();
        auto out = cart_.generate(q, rootData);
        ms_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        ++requests_;
        return std::get<Result>(std::move(out));
    }

    Cartographer cart_;
    KeyDeriver deriver_;
    std::map<std::pair<std::int64_t, std::int64_t>, Result> roots_;
    double ms_ = 0.0;
    std::size_t requests_ = 0;
};

const Grid& weirdnessOf(const NodeData& root) { return *root.field(terra::fieldId(terra::Field::Weirdness)); }

// Column tops over a square of nodes: `count`² column nodes of size 2^log2
// from `min`, each sample one pixel (their 64² interiors), shaded.
struct HeightMap {
    int n = 0;
    std::vector<double> h, weird;
};
HeightMap columnTops(Session& s, std::int64_t x0, std::int64_t y0, int log2, int count) {
    HeightMap m;
    m.n = count * kGridSamples;
    m.h.resize(static_cast<std::size_t>(m.n * m.n));
    m.weird.resize(m.h.size());
    const std::int64_t size = std::int64_t{1} << log2;
    for (int by = 0; by < count; ++by)
        for (int bx = 0; bx < count; ++bx) {
            const NodeBox b{NodeKind::Column, {x0 + bx * size, y0 + by * size, 0}, log2};
            const Result r = s.node(b);
            const NodeData& d = r.nodes()[0];
            const TerrainInputs in{d.box(), d.fields(), weirdnessOf(s.root(b))};
            for (int j = 0; j < kGridSamples; ++j)
                for (int i = 0; i < kGridSamples; ++i) {
                    const auto at = static_cast<std::size_t>(bx * kGridSamples + i + m.n * (by * kGridSamples + j));
                    m.h[at] = static_cast<double>(d.top()->top.at(i + kApronSamples, j + kApronSamples));
                    m.weird[at] = weirdShareAt(in, i + kApronSamples, j + kApronSamples);
                }
        }
    return m;
}

// North up: image row 0 is the largest y.
Image shade(const std::vector<double>& h, const std::vector<double>& weird, int n, double spacing) {
    Image img(n, n);
    auto at = [&](int i, int j) { return h[static_cast<std::size_t>(std::clamp(i, 0, n - 1) + n * std::clamp(j, 0, n - 1))]; };
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
            const double v = at(i, j);
            Rgb c = heightColour(v);
            if (v > terra::kSeaLevel) {
                // Light from the north-west.
                const double dx = (at(i + 1, j) - at(i - 1, j)) / (2 * spacing), dy = (at(i, j + 1) - at(i, j - 1)) / (2 * spacing);
                const double lit = std::clamp(0.8 + 0.6 * (-dx + dy) / std::sqrt(1.0 + dx * dx + dy * dy), 0.35, 1.25);
                c = {c.r * lit, c.g * lit, c.b * lit};
            }
            c = mix(c, {220, 60, 200}, 0.4 * weird[static_cast<std::size_t>(i + n * j)]);
            img.set(i, n - 1 - j, c);
        }
    return img;
}

struct SliceStats {
    int solid = 0, cells = 0;
};

// A vertical x–z slice at y through cube nodes of size 2^log2, `count` wide
// and `count` high, the lowest at z0. Each cell one pixel (top row highest).
SliceStats slice(Session& s, std::int64_t x0, std::int64_t y, std::int64_t z0, int log2, int count, const std::string& path,
                 const std::string* densityPath) {
    const std::int64_t size = std::int64_t{1} << log2, cell = size / kGridSamples;
    const int n = count * kGridSamples;
    Image img(n, n), dens(n, n);
    SliceStats st;
    const std::int64_t ny = ((y % size) + size) % size / cell;  // the slice's row within its nodes
    for (int bz = 0; bz < count; ++bz)
        for (int bx = 0; bx < count; ++bx) {
            const NodeBox b{NodeKind::Cube, {x0 + bx * size, y - ((y % size) + size) % size, z0 + bz * size}, log2};
            const Result r = s.node(b);
            const NodeData& d = r.nodes()[0];
            const TerrainInputs in{d.box(), d.fields(), weirdnessOf(s.root(b))};
            for (int k = 0; k < kGridSamples; ++k)
                for (int i = 0; i < kGridSamples; ++i) {
                    const WorldgenMaterial m = d.brick()->at(static_cast<std::uint32_t>(brickCellIndex(i, static_cast<int>(ny), k)));
                    const int px = bx * kGridSamples + i, py = n - 1 - (bz * kGridSamples + k);
                    img.set(px, py, materialColour(m));
                    st.cells++;
                    st.solid += (m != kWorldgenAir && m != terra::kWater) ? 1 : 0;
                    if (densityPath) {
                        const double v = std::clamp(densityAt(in, i + kApronSamples, static_cast<int>(ny) + kApronSamples, k + kApronSamples) / 2.0, -1.0, 1.0);
                        dens.set(px, py, v > 0 ? mix({250, 245, 235}, {190, 60, 30}, v) : mix({235, 245, 250}, {30, 70, 190}, -v));
                    }
                }
        }
    img.scaled(512 / n > 0 ? 512 / n : 1).write(path);
    if (densityPath) dens.scaled(512 / n > 0 ? 512 / n : 1).write(*densityPath);
    return st;
}

std::int64_t floorTo(double v, std::int64_t step) { return static_cast<std::int64_t>(std::floor(v / static_cast<double>(step))) * step; }

}  // namespace

int runTerrainDump(const TerrainDumpOptions& o) {
    if (!WorldSeed::fromString(o.seed)) {
        LOG_ERROR(Worldgen, "dump-terrain: the seed must be ASCII (normalisation is undecided)");
        return 2;
    }
    std::error_code ec;
    std::filesystem::create_directories(o.dir, ec);
    if (ec) {
        LOG_ERROR(Worldgen, "dump-terrain: cannot create %s", o.dir.c_str());
        return 1;
    }
    const auto start = std::chrono::steady_clock::now();
    const EntryScope turn;
    Session s(o.seed);
    std::ostringstream summary;
    summary << "seed: " << o.seed << "\nviewpoint column: (" << o.x << ", " << o.y << ")\n";

    // The bin table.
    {
        std::ofstream bins(o.dir + "/bins.txt");
        bins << "field      octave   wavelength   amplitude   bin (node size)  tier\n";
        for (int f = 0; f < terra::kFieldCount; ++f)
            for (const auto& oc : terra::octaves(static_cast<terra::Field>(f))) {
                char line[160];
                std::snprintf(line, sizeof line, "%-10s %6u %12.1f %11.4f %16lld  %s\n", terra::fieldName(static_cast<terra::Field>(f)),
                              oc.index, oc.wavelength, oc.amplitude, static_cast<long long>(std::int64_t{1} << oc.binLog2),
                              tierName(oc.tier));
                bins << line;
            }
    }

    // The whole root, from its own grids.
    const NodeBox viewColumn{NodeKind::Column, {o.x & ~std::int64_t{63}, o.y & ~std::int64_t{63}, 0}, kChunkLog2};
    const NodeData& root = s.root(viewColumn);
    {
        const ColumnTop& t = *root.top();
        const int n = static_cast<int>((std::int64_t{1} << kRootLog2) / kRoot2DSpacing);
        std::vector<double> h(static_cast<std::size_t>(n * n)), weird(h.size());
        const TerrainInputs in{root.box(), root.fields(), weirdnessOf(root)};
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                h[static_cast<std::size_t>(i + n * j)] = static_cast<double>(t.top.at(i + kApronSamples, j + kApronSamples));
                weird[static_cast<std::size_t>(i + n * j)] = weirdShareAt(in, i + kApronSamples, j + kApronSamples);
            }
        shade(h, weird, n, static_cast<double>(kRoot2DSpacing)).scaled(4).write(o.dir + "/root.png");
        summary << "root.png: the root at (" << root.box().min.x << ", " << root.box().min.y << "), 1024 units a pixel\n";
    }

    // The weirdest column of the root (weird regions cover a few percent of
    // the world, so the overviews may hold none), from its own grid.
    double weirdest = -1.0;
    std::int64_t wx = o.x, wy = o.y;
    {
        const TerrainInputs in{root.box(), root.fields(), weirdnessOf(root)};
        const Grid& g = root.top()->top;
        for (int j = kApronSamples; j < g.size()[1] - kApronSamples - 1; ++j)
            for (int i = kApronSamples; i < g.size()[0] - kApronSamples - 1; ++i) {
                const double w = weirdShareAt(in, i, j);
                if (w > weirdest && static_cast<double>(g.at(i, j)) > terra::kSeaLevel) {
                    weirdest = w;
                    wx = g.position(i, j)[0];
                    wy = g.position(i, j)[1];
                }
            }
    }
    // Overviews around the viewpoint.
    for (const int log2 : {12, 10}) {
        const std::int64_t size = std::int64_t{1} << log2, span = 8 * size;
        const std::int64_t x0 = std::clamp(floorTo(static_cast<double>(o.x), size) - 4 * size, root.box().min.x, root.box().min.x + (std::int64_t{1} << kRootLog2) - span);
        const std::int64_t y0 = std::clamp(floorTo(static_cast<double>(o.y), size) - 4 * size, root.box().min.y, root.box().min.y + (std::int64_t{1} << kRootLog2) - span);
        const HeightMap m = columnTops(s, x0, y0, log2, 8);
        const double spacing = static_cast<double>(size / kGridSamples);
        shade(m.h, m.weird, m.n, spacing).write(o.dir + "/overview-" + std::to_string(span) + ".png");
        double land = 0, lo = 1e300, hi = -1e300, weirdShare = 0;
        for (std::size_t i = 0; i < m.h.size(); ++i) {
            land += m.h[i] > terra::kSeaLevel ? 1 : 0;
            lo = std::min(lo, m.h[i]);
            hi = std::max(hi, m.h[i]);
            weirdShare += m.weird[i] > 0 ? 1 : 0;
        }
        char line[256];
        std::snprintf(line, sizeof line,
                      "overview-%lld.png: from (%lld, %lld), %.0f units a pixel; land %.0f%%, weird %.0f%%, heights %.0f to %.0f\n",
                      static_cast<long long>(span), static_cast<long long>(x0), static_cast<long long>(y0), spacing,
                      100.0 * land / static_cast<double>(m.h.size()), 100.0 * weirdShare / static_cast<double>(m.h.size()), lo, hi);
        summary << line;
    }

    // The pyramid level by level: the column node of each size at the viewpoint.
    double viewHeight = 0.0;
    for (int log2 = kRootLog2 - 1; log2 >= kChunkLog2; --log2) {
        const std::int64_t size = std::int64_t{1} << log2;
        const HeightMap m = columnTops(s, floorTo(static_cast<double>(o.x), size), floorTo(static_cast<double>(o.y), size), log2, 1);
        shade(m.h, m.weird, m.n, static_cast<double>(size / kGridSamples)).scaled(8).write(o.dir + "/level-" + std::to_string(size) + ".png");
        if (log2 == kChunkLog2) viewHeight = m.h[static_cast<std::size_t>((o.x & 63) + 64 * (o.y & 63))];
    }
    summary << "level-<size>.png: the column node of each size containing the viewpoint (64² samples)\n";
    summary << "surface height at the viewpoint: " << viewHeight << "\n";

    // Slices through the viewpoint, and through the weirdest spot.
    auto slices = [&](std::int64_t x, std::int64_t y, double h, const std::string& prefix, bool density) {
        for (const int log2 : {6, 8, 10}) {
            const std::int64_t size = std::int64_t{1} << log2, cell = size / kGridSamples;
            const std::int64_t x0 = floorTo(static_cast<double>(x), size) - 2 * size;
            const std::int64_t z0 = floorTo(h, size) - 2 * size;
            const std::string path = o.dir + "/" + prefix + "slice-" + std::to_string(cell) + ".png";
            const std::string dpath = o.dir + "/" + prefix + "density-" + std::to_string(cell) + ".png";
            const SliceStats st = slice(s, x0, y, z0, log2, 4, path, density && log2 == kChunkLog2 ? &dpath : nullptr);
            char line[256];
            std::snprintf(line, sizeof line, "%sslice-%lld.png: x from %lld, y = %lld, z from %lld, %lld units a cell; %.0f%% solid\n",
                          prefix.c_str(), static_cast<long long>(cell), static_cast<long long>(x0), static_cast<long long>(y),
                          static_cast<long long>(z0), static_cast<long long>(cell), 100.0 * st.solid / std::max(st.cells, 1));
            summary << line;
        }
    };
    slices(o.x, o.y, viewHeight, "", true);
    {
        const HeightMap m = columnTops(s, wx & ~std::int64_t{63}, wy & ~std::int64_t{63}, kChunkLog2, 1);
        const double h = m.h[static_cast<std::size_t>((wx & 63) + 64 * (wy & 63))];
        summary << "weirdest land column of the root: (" << wx << ", " << wy << "), weird share " << weirdest << ", height " << h << "\n";
        slices(wx, wy, h, "weird-", false);
    }

    const double total = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    char line[160];
    std::snprintf(line, sizeof line, "%zu requests, %.2f s in the Cartographer, %.2f s in all\n", s.requests(), s.milliseconds() / 1000.0, total);
    summary << line;
    std::ofstream(o.dir + "/summary.txt") << summary.str();
    LOG_INFO(Worldgen, "dump-terrain: wrote %s (%zu requests, %.1f s)", o.dir.c_str(), s.requests(), total);
    return 0;
}
