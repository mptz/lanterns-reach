// The Cartographer (cartographer.h; versions.md v0.2.11).

#include "cartographer/cartographer.h"

#include "cartographer/compose.h"
#include "cartographer/terrain.h"
#include "cartographer/terra.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

#include <blake3.h>

#include "fatal.h"
#include "log.h"
#include "profiling.h"
#include "telemetry.h"
#include "worker_marker.h"

namespace cartographer {

namespace {


// Request counts by kind and by node size, timings by kind and by size
// (v0.2.18 c), and requests answered "needs keys", registered once on the
// engine's registry (worldgen.request.*).
struct Metrics {
    std::array<telemetry::CounterId, 2> byKind;
    std::array<telemetry::StatId, 2> timeByKind;
    std::array<telemetry::CounterId, kRootLog2 - kChunkLog2 + 1> bySize;
    std::array<telemetry::StatId, kRootLog2 - kChunkLog2 + 1> timeBySize;
    telemetry::CounterId needsKeys;

    Metrics() {
        telemetry::Registry& r = telemetry::registry();
        for (NodeKind k : {NodeKind::Column, NodeKind::Cube}) {
            const auto i = static_cast<std::size_t>(k);
            const std::string base = std::string("worldgen.request.") + kindName(k);
            byKind[i] = r.counter(base.c_str(), "count");
            timeByKind[i] = r.stat((base + "_us").c_str(), "us");
        }
        for (int s = kChunkLog2; s <= kRootLog2; ++s) {
            const std::string name = "worldgen.request.size" + std::to_string(std::int64_t{1} << s);
            bySize[static_cast<std::size_t>(s - kChunkLog2)] = r.counter(name.c_str(), "count");
            timeBySize[static_cast<std::size_t>(s - kChunkLog2)] = r.stat((name + "_us").c_str(), "us");
        }
        needsKeys = r.counter("worldgen.request.needs_keys", "count");
    }
};

const Metrics& metrics() {
    static const Metrics m;
    return m;
}

struct RegenerationMetrics {
    telemetry::CounterId checks, mismatches;
    RegenerationMetrics() {
        telemetry::Registry& r = telemetry::registry();
        checks = r.counter("worldgen.regeneration.checks", "count");
        mismatches = r.counter("worldgen.regeneration.mismatches", "count");
    }
};
const RegenerationMetrics& regenerationMetrics() {
    static const RegenerationMetrics m;
    return m;
}

#ifdef NDEBUG
constexpr bool kMismatchFatal = false;
constexpr std::uint32_t kDefaultInterval = 0;
#else
constexpr bool kMismatchFatal = true;
constexpr std::uint32_t kDefaultInterval = kDebugRegenerationInterval;
#endif

std::uint64_t splitmix(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

void hashBytes(blake3_hasher& h, const void* p, std::size_t n) { blake3_hasher_update(&h, p, n); }
template <class T>
void hashValue(blake3_hasher& h, const T& v) {
    hashBytes(h, &v, sizeof v);
}
void hashGrid(blake3_hasher& h, const Grid& g) {
    hashValue(h, g.origin());
    hashValue(h, g.spacing());
    hashValue(h, g.size());
    hashBytes(h, g.values().data(), g.values().size() * sizeof(float));
}

}  // namespace

const char* kindName(NodeKind k) {
    switch (k) {
        case NodeKind::Column: return "column";
        case NodeKind::Cube: return "cube";
    }
    return "?";
}

const char* invalidBox(const NodeBox& b) {
    if (b.log2Size < kChunkLog2 || b.log2Size > kRootLog2) return "node size outside 2^6 to 2^17 units";
    if (b.kind == NodeKind::Cube && b.log2Size > kCubeCeilingLog2) return "cube node above the 2^13 ceiling";
    const std::int64_t mask = (std::int64_t{1} << b.log2Size) - 1;
    if ((b.min.x & mask) != 0 || (b.min.y & mask) != 0) return "node box not aligned to its size";
    if (b.kind == NodeKind::Cube && (b.min.z & mask) != 0) return "node box not aligned to its size";
    if (b.kind == NodeKind::Column && b.min.z != 0) return "a column node's z is not 0";
    return nullptr;
}

const char* invalidRequest(const Request& r) {
    if (const char* why = invalidBox(r.box)) return why;
    if (r.produce == Produce::Node) {
        if (r.childMask != 0) return "a Node request with a child mask";
        return nullptr;
    }
    if (const auto n = outputBoxes(r).size(); n < 32 && (r.childMask >> n) != 0) return "a child mask naming a box the request doesn't have";
    if (r.box.log2Size <= kChunkLog2) return "children of a chunk-sized leaf";
    return nullptr;
}

std::vector<NodeBox> madeBoxes(const Request& r) {
    std::vector<NodeBox> all = outputBoxes(r);
    if (r.childMask == 0) return all;
    std::vector<NodeBox> out;
    for (std::size_t k = 0; k < all.size(); ++k)
        if ((r.childMask >> k) & 1u) out.push_back(all[k]);
    return out;
}

std::vector<NodeBox> outputBoxes(const Request& r) {
    if (r.produce == Produce::Node) return {r.box};
    const int c = r.box.log2Size - 1;
    const std::int64_t s = std::int64_t{1} << c;
    std::vector<NodeBox> out;
    std::int64_t z0 = r.box.min.z, z1 = r.box.min.z + 1;  // a column's column children: z is 0
    std::int64_t dz = 1;
    const NodeKind kind = r.box.kind;
    if (kind == NodeKind::Cube) {  // a cube's eight
        z1 = r.box.min.z + 2 * s;
        dz = s;
    }
    for (std::int64_t z = z0; z < z1; z += dz)
        for (std::int64_t y = r.box.min.y; y < r.box.min.y + 2 * s; y += s)
            for (std::int64_t x = r.box.min.x; x < r.box.min.x + 2 * s; x += s)
                out.push_back({kind, {x, y, kind == NodeKind::Cube ? z : 0}, c});
    return out;
}

namespace {

constexpr std::uint32_t kLandmass = terra::fieldId(terra::Field::Landmass);
constexpr std::uint32_t kCaves = terra::fieldId(terra::Field::Caves);

// The node's grid spacing: a root's own (kRoot2DSpacing), else its size / 64.
std::int64_t gridSpacing(const NodeBox& b) {
    return b.log2Size == kRootLog2 ? kRoot2DSpacing : (std::int64_t{1} << b.log2Size) / kGridSamples;
}

// A node's content from its grids (its sampled surface range, and its top
// or its classification and Brick).
NodeContent contentOf(const Request& request, const NodeBox& b, const std::vector<FieldGrid>& grids, bool& flagOnly) {
    const TerrainInputs in{b, grids};
    NodeContent content;
    {
        ZoneScopedN("content.bounds");
        content.surface = surfaceBounds(in);
    }
    flagOnly = false;
    if (b.kind == NodeKind::Column) {
        ZoneScopedN("content.columnTop");
        content.top = columnTop(in);
        return content;
    }
    // Bricks only where they are drawn: chunks (full
    // detail first; coarse cube nodes' Bricks come with their meshes). The
    // cells are kept only where a Brick may be made from them.
    const bool brick = b.log2Size == kChunkLog2 || request.coarseBricks;
    std::vector<WorldgenMaterial> cells;
    {
        ZoneScopedN("content.classify");
        Classification c;
        if (brick && request.produce == Produce::Node) {
            cells = cellMaterials(in);
            c = classify(in, cells);
        } else {
            c = classify(in);
            // A certain solid chunk keeps its Brick too (octree step 6e): it is
            // meshed like any node and its sub-cubes stand at probes until seen,
            // so nothing is sampled again to reveal it. The grids are sampled
            // already; this is one more pass over them for the cells.
            if (brick && (c.content == Content::Mixed || c.content == Content::Solid)) cells = cellMaterials(in);
        }
        content.content = c.content;
        content.certain = c.certain;
    }
    if (request.produce != Produce::Node && content.content != Content::Mixed && content.content != Content::Solid) {
        flagOnly = true;  // the flag is its data (air and water)
        return content;
    }
    if (brick) {
        content.brick = buildBrick(cells);
        content.caveNormals = caveNormals(in, cells);  // v0.2.42 e: the mesher's, in this turn
    }
    if (b.log2Size == kChunkLog2) content.digest = content.brick->fullDigest(worldgenDigestTerm);
    return content;
}

// The made boxes' fields, sampled once over the region they cover at their
// spacing, then each box's grids cut from them and its content.
std::vector<NodeData> composeNodes(const Request& request, const KeyView& keys) {
    const std::vector<NodeBox> boxes = madeBoxes(request);
    const int outLog2 = boxes.front().log2Size;
    const bool cubes = boxes.front().kind == NodeKind::Cube;
    const std::int64_t s = gridSpacing(boxes.front());
    const std::int64_t outSize = std::int64_t{1} << outLog2;
    std::array<std::int64_t, 3> lo{boxes.front().min.x, boxes.front().min.y, boxes.front().min.z}, hi = lo;
    for (const NodeBox& b : boxes) {
        lo = {std::min(lo[0], b.min.x), std::min(lo[1], b.min.y), std::min(lo[2], b.min.z)};
        hi = {std::max(hi[0], b.min.x + outSize), std::max(hi[1], b.min.y + outSize), std::max(hi[2], b.min.z + outSize)};
    }
    Grid openness({0, 0, 0}, 1, {1, 1, 1}, {0.0f});  // v0.2.42 g3: erosion's E/σ, from the landmass pass (filled by it)
    const Grid landmass =
        sampleField(terra::Field::Landmass, {{lo[0], lo[1], 0}, {hi[0] - lo[0], hi[1] - lo[1], 0}}, s, keys, nullptr, nullptr, &openness);
    const Grid stoneLine = sampleField(terra::Field::StoneLine, {{lo[0], lo[1], 0}, {hi[0] - lo[0], hi[1] - lo[1], 0}}, s, keys);  // v0.2.42 c
    // Geology (v0.2.43; design/geology.md, geology/rock-selection): the
    // trigger (the mountain belts) and the cover's base on the 2D grids; the
    // slow 3D fields on their own world-aligned lattice, over the boxes (in
    // z, a cube's box, or every height the columns' surfaces reach), each
    // node taking its part.
    const std::int64_t l = terra::latticeSpacing(s);
    auto floorTo = [l](double v) { return static_cast<std::int64_t>(std::floor(v / static_cast<double>(l))) * l; };
    auto ceilTo = [l](double v) { return static_cast<std::int64_t>(std::ceil(v / static_cast<double>(l))) * l; };
    // A 2D grid's surface range over the samples [i0, i0 + n) × [j0, j0 + n).
    auto surfaceRange = [&](int i0, int j0, int ni, int nj) {
        double zlo = std::numeric_limits<double>::infinity(), zhi = -zlo;
        for (int j = j0; j < j0 + nj; ++j)
            for (int i = i0; i < i0 + ni; ++i) {
                const double h = terra::surface(static_cast<double>(landmass.at(i, j)));
                zlo = std::min(zlo, h);
                zhi = std::max(zhi, h);
            }
        return std::pair{zlo, zhi};
    };
    std::int64_t zLo = lo[2], zHi = hi[2];
    if (!cubes) {
        const auto [a, b] = surfaceRange(0, 0, landmass.size()[0], landmass.size()[1]);
        zLo = floorTo(a);
        zHi = ceilTo(b);
    }
    const Region latticeRegion{{floorTo(static_cast<double>(lo[0])), floorTo(static_cast<double>(lo[1])), zLo},
                               {ceilTo(static_cast<double>(hi[0])) - floorTo(static_cast<double>(lo[0])),
                                ceilTo(static_cast<double>(hi[1])) - floorTo(static_cast<double>(lo[1])), zHi - zLo}};
    const Grid geoSetting = sampleField(terra::Field::GeoSetting, latticeRegion, l, keys);
    const Grid geoComposition = sampleField(terra::Field::GeoComposition, latticeRegion, l, keys);
    // v0.2.44 c: the specific rocks' field, for cube nodes at 1× and 2× only.
    const bool members = cubes && s <= terra::kMemberSpacing;
    std::optional<Grid> geoVariety;
    if (members) geoVariety = sampleField(terra::Field::Variety, latticeRegion, l, keys);
    // The 2D inputs at the lattice's columns: the belts' weight and the
    // cover's base, from the trigger and the base's noise.
    const Region latticeColumns{latticeRegion.min, {latticeRegion.size[0], latticeRegion.size[1], 0}};
    const Grid trigger = sampleField(terra::Field::Trigger, latticeColumns, l, keys);
    const Grid baseNoise = sampleField(terra::Field::CoverBase, latticeColumns, l, keys);
    const Grid volcanicNoise = sampleField(terra::Field::Volcanic, latticeColumns, l, keys);  // v0.2.44 a
    std::vector<float> beltValues(trigger.values().size()), baseValues(trigger.values().size()), volcanicValues(trigger.values().size()),
        riftValues(trigger.values().size());
    for (std::size_t k = 0; k < beltValues.size(); ++k) {
        const double belt = terra::beltWeight(static_cast<double>(trigger.values()[k]));
        beltValues[k] = static_cast<float>(belt);
        baseValues[k] = static_cast<float>(terra::coverBaseAt(static_cast<double>(baseNoise.values()[k]), belt));
        const terra::VolcanicProvince v = terra::volcanicAt(static_cast<double>(volcanicNoise.values()[k]), belt);
        volcanicValues[k] = static_cast<float>(v.base);
        riftValues[k] = static_cast<float>(v.rift);
    }
    const Grid geoBelt(trigger.origin(), l, trigger.size(), std::move(beltValues));
    const Grid geoBase(trigger.origin(), l, trigger.size(), std::move(baseValues));
    const Grid geoVolcanic(trigger.origin(), l, trigger.size(), std::move(volcanicValues));
    const Grid geoRift(trigger.origin(), l, trigger.size(), std::move(riftValues));
    std::optional<Grid> caves;
    if (cubes) caves = sampleField(terra::Field::Caves, {lo, {hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]}}, s, keys, &landmass, &openness);

    std::vector<NodeData> out;
    const int n = static_cast<int>(outSize / s) + 1 + 2 * kApronSamples;  // 3D
    const int n2 = static_cast<int>(outSize / s) + 1 + 2 * kApron2D;      // 2D (v0.2.42: wider)
    for (const NodeBox& b : boxes) {
        std::vector<FieldGrid> grids;
        const std::array<int, 3> at2{static_cast<int>((b.min.x - kApron2D * s - landmass.origin()[0]) / s),
                                     static_cast<int>((b.min.y - kApron2D * s - landmass.origin()[1]) / s), 0};
        grids.push_back({kLandmass, landmass.block(at2, {n2, n2, 1})});
        for (FieldGrid& f : surfaceFields(grids.back().grid)) grids.push_back(std::move(f));  // v0.2.42 b
        grids.push_back({terra::fieldId(terra::Field::StoneLine), stoneLine.block(at2, {n2, n2, 1})});
        grids.push_back({kOpenness, openness.block(at2, {n2, n2, 1})});  // v0.2.42 g3
        {
            // The node's part of the lattice: its box aligned outward (in z
            // for a column node, its own surfaces' range) and the apron.
            std::int64_t z0 = b.min.z, z1 = b.min.z + outSize;
            if (!cubes) {
                const auto [a, c] = surfaceRange(at2[0], at2[1], n2, n2);
                z0 = floorTo(a);
                z1 = ceilTo(c);
            }
            const std::int64_t x0 = floorTo(static_cast<double>(b.min.x)), y0 = floorTo(static_cast<double>(b.min.y));
            const std::int64_t x1 = ceilTo(static_cast<double>(b.min.x + outSize)), y1 = ceilTo(static_cast<double>(b.min.y + outSize));
            const auto& g = geoSetting;
            const std::array<int, 3> atL{static_cast<int>((x0 - kApronSamples * l - g.origin()[0]) / l),
                                         static_cast<int>((y0 - kApronSamples * l - g.origin()[1]) / l),
                                         static_cast<int>((z0 - kApronSamples * l - g.origin()[2]) / l)};
            const std::array<int, 3> nL{static_cast<int>((x1 - x0) / l) + 1 + 2 * kApronSamples, static_cast<int>((y1 - y0) / l) + 1 + 2 * kApronSamples,
                                        static_cast<int>((z1 - z0) / l) + 1 + 2 * kApronSamples};
            grids.push_back({terra::fieldId(terra::Field::GeoSetting), geoSetting.block(atL, nL)});
            grids.push_back({terra::fieldId(terra::Field::GeoComposition), geoComposition.block(atL, nL)});
            if (members) grids.push_back({terra::fieldId(terra::Field::Variety), geoVariety->block(atL, nL)});
            // The 2D grids' own origin (their apron the 2D's, wider): the
            // same columns as the 3D lattice's block.
            const std::array<int, 3> at2L{static_cast<int>((x0 - kApronSamples * l - geoBelt.origin()[0]) / l),
                                          static_cast<int>((y0 - kApronSamples * l - geoBelt.origin()[1]) / l), 0};
            grids.push_back({kGeoBelt, geoBelt.block(at2L, {nL[0], nL[1], 1})});
            grids.push_back({kGeoBase, geoBase.block(at2L, {nL[0], nL[1], 1})});
            grids.push_back({kGeoVolcanic, geoVolcanic.block(at2L, {nL[0], nL[1], 1})});
            grids.push_back({kGeoRift, geoRift.block(at2L, {nL[0], nL[1], 1})});
        }
        if (cubes) {
            const std::array<int, 3> at3{static_cast<int>((b.min.x - kApronSamples * s - caves->origin()[0]) / s),
                                         static_cast<int>((b.min.y - kApronSamples * s - caves->origin()[1]) / s),
                                         static_cast<int>((b.min.z - kApronSamples * s - caves->origin()[2]) / s)};
            grids.push_back({kCaves, caves->block(at3, {n, n, n})});
        }
        bool flagOnly = false;
        NodeContent content = contentOf(request, b, grids, flagOnly);
        if (flagOnly) grids.clear();
        out.emplace_back(b, std::move(grids), std::move(content));
    }
    return out;
}

}  // namespace

Cartographer::Cartographer(Dimension dimension) : dimension_(dimension), regenerateEvery_(kDefaultInterval) {}

Cartographer::Fingerprint fingerprint(const std::vector<NodeData>& nodes) {
    blake3_hasher h;
    blake3_hasher_init(&h);
    for (const NodeData& n : nodes) {
        hashValue(h, n.box().kind);
        hashValue(h, n.box().min.x);
        hashValue(h, n.box().min.y);
        hashValue(h, n.box().min.z);
        hashValue(h, n.box().log2Size);
        hashValue(h, n.content());
        hashValue(h, n.certain());
        hashValue(h, n.surface().low);
        hashValue(h, n.surface().high);
        hashValue(h, n.surface().exact);
        for (const FieldGrid& f : n.fields()) {
            hashValue(h, f.field);
            hashGrid(h, f.grid);
        }
        if (const ColumnTop* t = n.top()) {
            hashGrid(h, t->top);
            for (const WorldgenMaterial m : t->material) hashValue(h, m.value);
            for (const SideRun& r : t->beneath) {
                hashValue(h, r.material.value);
                hashValue(h, r.end);
            }
            for (const float v : t->slopeX) hashValue(h, v);
            for (const float v : t->slopeY) hashValue(h, v);
        }
        if (const auto* b = n.brick()) hashValue(h, b->fullDigest(worldgenDigestTerm));
        if (n.digest()) hashValue(h, *n.digest());
    }
    Cartographer::Fingerprint out{};
    blake3_hasher_finalize(&h, out.data(), out.size());
    return out;
}

// The calling thread attached to the telemetry registry, and the metrics
// registered before the first request records (what the entry scope did
// until v0.2.23 d; cheap after the first call on a thread).
static void attachThread() {
    telemetry::registry().attachThread();
    (void)metrics();
    (void)regenerationMetrics();
}

std::vector<NodeData> Cartographer::compose(const Request& request, const KeyView& keys) const {
    return composeNodes(request, keys);
}

std::size_t Cartographer::checkPending() const {
    std::vector<Pending> batch;
    {
        const std::lock_guard lock(checkMutex_);
        batch.swap(pending_);
    }
    if (batch.empty()) return 0;
    FATAL_UNLESS(worker::inTurn(), "sampled regeneration outside a goal or function actor's turn");
    attachThread();
    ZoneScopedN("cartographer.regenerate");
    // A shuffled order, a different one each batch.
    std::uint64_t seed = splitmix(checksRun_ + 0x5eed);
    for (std::size_t i = batch.size(); i > 1; --i) {
        seed = splitmix(seed);
        std::swap(batch[i - 1], batch[static_cast<std::size_t>(seed % i)]);
    }
    const RegenerationMetrics& m = regenerationMetrics();
    telemetry::Registry& reg = telemetry::registry();
    for (const Pending& p : batch) {
        // A cold key cache: only the keys this request declares, given in
        // reverse order.
        const KeySet declared = requiredKeys(p.request);
        KeyCache cold;
        for (auto it = declared.keys.rbegin(); it != declared.keys.rend(); ++it) cold.give(*it, *keys_.find(*it));
        const std::vector<NodeData> again = compose(p.request, KeyView(cold, declared));
        reg.add(m.checks);
        ++checksRun_;
        if (fingerprint(again) != p.fingerprint) {
            reg.add(m.mismatches);
            LOG_ERROR(Worldgen, "sampled regeneration: a %s request of size 2^%d at (%lld, %lld, %lld) gave different data",
                      kindName(p.request.box.kind), p.request.box.log2Size, static_cast<long long>(p.request.box.min.x),
                      static_cast<long long>(p.request.box.min.y), static_cast<long long>(p.request.box.min.z));
            if (kMismatchFatal) fatal("sampled regeneration: generation is not a pure function of keys and specification");
        }
    }
    return batch.size();
}

void CartographerTestAccess::corruptPending(const Cartographer& c) {
    const std::lock_guard lock(c.checkMutex_);
    for (auto& p : c.pending_) p.fingerprint[0] ^= 1;
}
std::size_t CartographerTestAccess::pending(const Cartographer& c) {
    const std::lock_guard lock(c.checkMutex_);
    return c.pending_.size();
}

std::variant<double, NeedsKeys> Cartographer::estimateSurface(double x, double y, double minWavelength) const {
    FATAL_UNLESS(worker::mayEstimateHeight(), "a height estimate outside a turn and outside TerrainSource::heightAt (the worker marker)");
    attachThread();
    const glm::dvec3 at(x, y, 0.0);
    // The regions the point's fields may read, all given first.
    const KeySet keys = probeKeys(x, y, minWavelength);
    if (std::vector<KeyId> missing = keys_.missing(keys); !missing.empty()) return NeedsKeys{std::move(missing)};
    const KeyView view(keys_, keys);
    // As a grid's sample (sampleField): the narrow-band fields (in full)
    // band by band, rounded to float as a grid stores them; the rest by the
    // per-octave engine. FieldSampler's point methods make a grid's
    // additions, so the probe is exact.
    const auto field = [&](terra::Field f) {
        FieldSampler sampler(view, f);
        double v = 0.0;
        for (const terra::Band& b : terra::bands(f)) {
            const int octaves = terra::octavesSampled(b, terra::sampledInFull(f) ? 0.0 : minWavelength);
            if (octaves > 0) sampler.addBand(b, octaves, at, v);
        }
        return static_cast<double>(static_cast<float>(v));
    };
    FieldSampler landmass(view, terra::Field::Landmass), mountains(view, terra::Field::Mountains), control(view, terra::Field::Terraces),
        erosion(view, terra::Field::Erosion), landStyle(view, terra::Field::LandStyle), ridgeStyle(view, terra::Field::RidgeStyle);
    terra::ShapeGrid state(1);
    for (const terra::Step& step : terra::schedule()) {
        if (!terra::sampled(step, minWavelength)) continue;
        FieldSampler& from = step.field == terra::Field::Landmass    ? landmass
                             : step.field == terra::Field::Mountains ? mountains
                             : step.field == terra::Field::Erosion   ? erosion
                             : step.field == terra::Field::LandStyle ? landStyle
                             : step.field == terra::Field::RidgeStyle ? ridgeStyle
                                                                      : control;
        double n = 0.0;
        from.addOctave(step.band, step.octave, at, n);
        terra::shape(step, std::span<const double>(&n, 1), state);
    }
    terra::finish(state);
    double v = state.f[0];
    if (terra::mountainsOn()) v = terra::withMountains(v, state.r[0], field(terra::Field::Trigger), state.l[0]);
    return terra::surface(static_cast<double>(static_cast<float>(v)));
}

std::variant<Result, NeedsKeys> Cartographer::generate(const Request& request) const {
    FATAL_UNLESS(worker::inTurn(), "the Cartographer called outside a goal or function actor's turn (the worker marker)");
    attachThread();
    FATAL_UNLESS(request.dimension == dimension_, "a request for another dimension");
    if (const char* why = invalidRequest(request)) fatal(why);
    ZoneScopedN("cartographer.generate");
    const auto start = std::chrono::steady_clock::now();

    const KeySet declared = requiredKeys(request);
    if (std::vector<KeyId> missing = keys_.missing(declared); !missing.empty()) {
        telemetry::registry().add(metrics().needsKeys);
        return NeedsKeys{std::move(missing)};
    }
    const KeyView keys(keys_, declared);  // generation's only access to keys

    std::vector<NodeData> nodes = compose(request, keys);
    bool batchFull = false;
    if (regenerateEvery_ != 0) {
        const std::lock_guard lock(checkMutex_);
        if (++requests_ % regenerateEvery_ == 0) {
            pending_.push_back({request, fingerprint(nodes)});
            batchFull = pending_.size() >= kRegenerationBatch;
        }
    }
    Result result(request, std::move(nodes));

    const Metrics& m = metrics();
    telemetry::Registry& r = telemetry::registry();
    const auto k = static_cast<std::size_t>(request.box.kind);
    r.add(m.byKind[k]);
    r.add(m.bySize[static_cast<std::size_t>(request.box.log2Size - kChunkLog2)]);
    const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
    r.record(m.timeByKind[k], telemetry::microseconds(took.count()));
    r.record(m.timeBySize[static_cast<std::size_t>(request.box.log2Size - kChunkLog2)], telemetry::microseconds(took.count()));
    if (batchFull) (void)checkPending();  // after timing: checks are their own cost
    return result;
}


}  // namespace cartographer
