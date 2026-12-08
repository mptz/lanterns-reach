// The Cartographer (cartographer.h; versions.md v0.2.11).

#include "cartographer/cartographer.h"

#include "cartographer/compose.h"
#include "cartographer/terrain.h"
#include "cartographer/terra_toy.h"
#include "cartographer/noise.h"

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

namespace cartographer {

namespace {

thread_local int tEntryDepth = 0;

// Request counts by kind and by node size, and timings by kind, registered
// once on the engine's registry (worldgen.request.*).
struct Metrics {
    std::array<telemetry::CounterId, 2> byKind;
    std::array<telemetry::HistogramId, 2> timeByKind;
    std::array<telemetry::CounterId, kRootLog2 - kChunkLog2 + 1> bySize;

    Metrics() {
        telemetry::Registry& r = telemetry::registry();
        for (NodeKind k : {NodeKind::Column, NodeKind::Cube}) {
            const auto i = static_cast<std::size_t>(k);
            const std::string base = std::string("worldgen.request.") + kindName(k);
            byKind[i] = r.counter(base.c_str(), "count");
            timeByKind[i] = r.histogram((base + "_us").c_str(), "us", telemetry::kMicrosecondsMax, 16);
        }
        for (int s = kChunkLog2; s <= kRootLog2; ++s) {
            const std::string name = "worldgen.request.size" + std::to_string(std::int64_t{1} << s);
            bySize[static_cast<std::size_t>(s - kChunkLog2)] = r.counter(name.c_str(), "count");
        }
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

// A node's content from its grids (bounds, and its top or its certainty and
// Brick).
NodeContent contentOf(const Request& request, const NodeBox& b, const std::vector<FieldGrid>& grids, bool& flagOnly, double rangesLo,
                      double rangesHi) {
    const TerrainInputs in{b, grids, rangesLo, rangesHi};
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
    {
        ZoneScopedN("content.classify");
        content.certainty = classify(in);
    }
    if (request.produce != Produce::Node && content.certainty != Certainty::Mixed) {
        flagOnly = true;  // the flag is its data
        return content;
    }
    // Bricks only where they are drawn: chunks (owner, 2026-12-03: full
    // detail first; coarse cube nodes' Bricks come with their meshes).
    if (b.log2Size == kChunkLog2 || request.coarseBricks) content.brick = buildBrick(in);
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
    const Grid landmass = sampleField(terra::Field::Landmass, {{lo[0], lo[1], 0}, {hi[0] - lo[0], hi[1] - lo[1], 0}}, s, keys);
    std::optional<Grid> caves;
    if (cubes) caves = sampleField(terra::Field::Caves, {lo, {hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]}}, s, keys, &landmass);
    // `ranges` over the same columns, for each box's local surface margin
    // (terra::localSurfaceMargin: no escarpment term away from belt edges).
    std::optional<Grid> ranges;
    if (terra::mountainsOn()) ranges = sampleField(terra::Field::Ranges, {{lo[0], lo[1], 0}, {hi[0] - lo[0], hi[1] - lo[1], 0}}, s, keys);

    std::vector<NodeData> out;
    const int n = static_cast<int>(outSize / s) + 1 + 2 * kApronSamples;
    for (const NodeBox& b : boxes) {
        std::vector<FieldGrid> grids;
        const std::array<int, 3> at2{static_cast<int>((b.min.x - kApronSamples * s - landmass.origin()[0]) / s),
                                     static_cast<int>((b.min.y - kApronSamples * s - landmass.origin()[1]) / s), 0};
        grids.push_back({kLandmass, landmass.block(at2, {n, n, 1})});
        if (cubes) {
            const std::array<int, 3> at3{at2[0], at2[1], static_cast<int>((b.min.z - kApronSamples * s - caves->origin()[2]) / s)};
            grids.push_back({kCaves, caves->block(at3, {n, n, n})});
        }
        double qLo = std::numeric_limits<double>::quiet_NaN(), qHi = qLo;
        if (ranges) {
            const Grid q = ranges->block(at2, {n, n, 1});
            const auto [mn, mx] = std::minmax_element(q.values().begin(), q.values().end());
            qLo = static_cast<double>(*mn);
            qHi = static_cast<double>(*mx);
        }
        bool flagOnly = false;
        NodeContent content = contentOf(request, b, grids, flagOnly, qLo, qHi);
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
        hashValue(h, n.certainty());
        hashValue(h, n.surface().low);
        hashValue(h, n.surface().high);
        for (const FieldGrid& f : n.fields()) {
            hashValue(h, f.field);
            hashGrid(h, f.grid);
        }
        if (const ColumnTop* t = n.top()) {
            hashGrid(h, t->top);
            for (const WorldgenMaterial m : t->material) hashValue(h, m.value);
            for (const WorldgenMaterial m : t->beneath) hashValue(h, m.value);
        }
        if (const auto* b = n.brick()) hashValue(h, b->fullDigest(worldgenDigestTerm));
        if (n.digest()) hashValue(h, *n.digest());
    }
    Cartographer::Fingerprint out{};
    blake3_hasher_finalize(&h, out.data(), out.size());
    return out;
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
    FATAL_UNLESS(inEntryScope(), "sampled regeneration outside a goal or function actor's turn");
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
    FATAL_UNLESS(inEntryScope(), "the Cartographer called outside a goal or function actor's turn (the entry guard)");
    const glm::dvec3 at(x, y, 0.0);
    NeedsKeys needs;
    // As a grid's sample (FieldSampler::addBand's additions), band by band;
    // the erosion fields first (in full), rounded to float as a grid stores
    // them; then each term of the far, mid and near bands scaled by its
    // band's factor as it is added.
    // One band's first `octaves` octaves added to v (FieldSampler::addBand's).
    auto addBand = [&](const terra::Band& b, int octaves, std::uint32_t id, double factor, double& v) {
        const Blend blend = blendAt(b.tier, KeyGrid::Column, at);
        for (int k = 0; k < blend.count; ++k) {
            const KeyId& region = blend.terms[static_cast<std::size_t>(k)].region;
            const RegionData* data = keys_.region(region);  // prepared when its key was given
            if (!data) {
                if (std::find(needs.keys.begin(), needs.keys.end(), region) == needs.keys.end()) needs.keys.push_back(region);
                continue;
            }
            v += factor * (b.amplitude * blend.terms[static_cast<std::size_t>(k)].weight * evaluate(data->fields[id].band, octaves, at));
        }
    };
    auto sum = [&](terra::Field field, std::uint32_t id, const terra::ErosionAt& erosion) {
        double v = 0.0;
        for (const terra::Band& b : terra::bands(field)) {
            const int octaves = terra::octavesSampled(b, terra::sampledInFull(field) ? 0.0 : minWavelength);
            if (octaves == 0) continue;
            const bool scaled = field == terra::Field::Landmass && b.tier != Tier::Continental;
            addBand(b, octaves, id, scaled ? terra::erosionGain(b.tier, erosion) : 1.0, v);
        }
        return v;
    };
    const auto field = [&](terra::Field f) { return static_cast<double>(static_cast<float>(sum(f, terra::fieldId(f), {}))); };
    const terra::ErosionAt erosion = terra::erosionAt(field(terra::Field::Erosion), field(terra::Field::ErosionDetail));
    // landmass, the mountains and the terrace control by the per-octave
    // engine, each octave blended over key regions first (as a grid's).
    terra::ShapeGrid state(1);
    state.setErosion(0, erosion);
    for (const terra::Step& step : terra::schedule()) {
        if (!terra::sampled(step, minWavelength)) continue;
        const std::uint32_t id = terra::fieldId(step.field);
        double n = 0.0;
        const Blend blend = blendAt(step.band.tier, KeyGrid::Column, at);
        for (int k = 0; k < blend.count; ++k) {
            const KeyId& region = blend.terms[static_cast<std::size_t>(k)].region;
            const RegionData* data = keys_.region(region);
            if (!data) {
                if (std::find(needs.keys.begin(), needs.keys.end(), region) == needs.keys.end()) needs.keys.push_back(region);
                continue;
            }
            n += blend.terms[static_cast<std::size_t>(k)].weight * evaluateOctave(data->fields[id].band, step.octave, at);
        }
        terra::shape(step, std::span<const double>(&n, 1), state);
    }
    double v = state.f[0];
    if (terra::mountainsOn()) v = terra::withMountains(v, field(terra::Field::Ranges), state.r[0], field(terra::Field::Massifs));
    if (!needs.keys.empty()) return needs;
    return terra::surface(static_cast<double>(static_cast<float>(v)));
}

std::variant<Result, NeedsKeys> Cartographer::generate(const Request& request) const {
    FATAL_UNLESS(inEntryScope(), "the Cartographer called outside a goal or function actor's turn (the entry guard)");
    FATAL_UNLESS(request.dimension == dimension_, "a request for another dimension");
    if (const char* why = invalidRequest(request)) fatal(why);
    ZoneScopedN("cartographer.generate");
    const auto start = std::chrono::steady_clock::now();

    const KeySet declared = requiredKeys(request);
    if (std::vector<KeyId> missing = keys_.missing(declared); !missing.empty()) return NeedsKeys{std::move(missing)};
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
    if (batchFull) (void)checkPending();  // after timing: checks are their own cost
    return result;
}

EntryScope::EntryScope() {
    telemetry::registry().attachThread();
    (void)metrics();  // registered before the first request records
    (void)regenerationMetrics();
    ++tEntryDepth;
}
EntryScope::~EntryScope() { --tEntryDepth; }
bool inEntryScope() { return tEntryDepth > 0; }

}  // namespace cartographer
