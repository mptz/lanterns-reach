// The Cartographer (cartographer.h; versions.md v0.2.11).

#include "cartographer/cartographer.h"

#include "cartographer/compose.h"
#include "cartographer/terrain.h"
#include "cartographer/terra_toy.h"
#include "cartographer/toy_noise.h"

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

constexpr std::uint32_t kField2D[] = {terra::fieldId(terra::Field::Landmass), terra::fieldId(terra::Field::Uplift),
                                       terra::fieldId(terra::Field::Erosion), terra::fieldId(terra::Field::Detail),
                                       terra::fieldId(terra::Field::Overhang)};
constexpr std::uint32_t kCaves = terra::fieldId(terra::Field::Caves);
constexpr std::uint32_t kWeirdness = terra::fieldId(terra::Field::Weirdness);

NodeBox rootOf(const NodeBox& b) {
    const std::int64_t mask = ~((std::int64_t{1} << kRootLog2) - 1);
    return {NodeKind::Column, {b.min.x & mask, b.min.y & mask, 0}, kRootLog2};
}

Region footprint(const NodeBox& b) {
    const std::int64_t s = std::int64_t{1} << b.log2Size;
    return {{b.min.x, b.min.y, 0}, {s, s, 0}};
}

std::int64_t nodeSpacing(int log2) { return (std::int64_t{1} << log2) / kGridSamples; }
int spacingLog2(int nodeLog2) { return nodeLog2 - kGridLog2; }

// The regions a chain computes, from the output level (index 0) up to
// `topLog2`: each only what the level below reads, its region aligned out to
// its own spacing. The two-sample apron at each level then covers every
// parent sample the kernel reaches (axisTerms checks it), so a chain to one
// chunk computes about a sixth of each ancestor's grid, not all of it. The
// values are the same: every sample is the same function of its position.
std::vector<Region> chainRegions(const Region& out, int outLog2, int topLog2, bool threeD) {
    std::vector<Region> r{out};
    for (int l = outLog2 + 1; l <= topLog2; ++l) r.push_back(alignedOut(r.back(), spacingLog2(l), threeD));
    return r;
}

// A root's own grids: every octave binned to the roots, on each field's grid.
NodeData composeRoot(const NodeBox& root, const KeyView& keys) {
    std::vector<FieldGrid> grids;
    for (std::uint32_t f : kField2D)
        grids.push_back({f, composeLevel(f, kRootLog2, footprint(root), kRoot2DSpacing, false, nullptr, keys)});
    Region r3 = footprint(root);
    r3.min[2] = -kRegionalHalfHeight;
    r3.size[2] = 2 * kRegionalHalfHeight;
    grids.push_back({kWeirdness, composeLevel(kWeirdness, kRootLog2, r3, kRootRegionalSpacing, true, nullptr, keys)});
    const TerrainInputs in{root, grids};
    NodeContent content;
    content.surface = surfaceBounds(in);
    content.top = columnTop(in);
    return NodeData(root, std::move(grids), std::move(content));
}

// The chain from the root down to the request's output level, then the
// output boxes cut from the last level's grids.
std::vector<NodeData> composeChain(const Request& request, const NodeData& root, const NodeData* self,
                                   const KeyView& keys) {
    const std::vector<NodeBox> boxes = madeBoxes(request);
    const int outLog2 = boxes.front().log2Size;
    const bool cubes = boxes.front().kind == NodeKind::Cube;
    // The region the made boxes cover (all of the request's, without a mask).
    const std::int64_t outSize = std::int64_t{1} << outLog2;
    std::array<std::int64_t, 3> lo{boxes.front().min.x, boxes.front().min.y, boxes.front().min.z}, hi = lo;
    for (const NodeBox& b : boxes) {
        lo = {std::min(lo[0], b.min.x), std::min(lo[1], b.min.y), std::min(lo[2], b.min.z)};
        hi = {std::max(hi[0], b.min.x + outSize), std::max(hi[1], b.min.y + outSize), std::max(hi[2], b.min.z + outSize)};
    }
    const Region r2{{lo[0], lo[1], 0}, {hi[0] - lo[0], hi[1] - lo[1], 0}};

    // 2D: from the root's grids down, every level's ancestor footprint; or,
    // given the request's own node's data, from its grids (the same values:
    // its grid is what the chain computes at its level, reused).
    const NodeData& start = self ? *self : root;
    const int startLog2 = self ? self->box().log2Size : kRootLog2;
    std::vector<Grid> grids2;
    for (std::uint32_t f : kField2D) {
        const Grid* g = start.field(f);
        FATAL_UNLESS(g != nullptr, "ancestor data without a 2D field");
        grids2.push_back(*g);
    }
    const std::vector<Region> regions2 = chainRegions(r2, outLog2, startLog2 - 1, false);
    for (int l = startLog2 - 1; l >= outLog2; --l) {
        const Region& region = regions2[static_cast<std::size_t>(l - outLog2)];
        for (std::size_t i = 0; i < grids2.size(); ++i)
            grids2[i] = composeLevel(kField2D[i], l, region, nodeSpacing(l), false, &grids2[i], keys);
    }

    // 3D: the density noise from the cube ceiling down; or, given a cube
    // node's own data, from its grid, as in 2D (the same values, reused).
    std::optional<Grid> grid3;
    int top3Log2 = k3DChainTopLog2;
    if (cubes && self && self->box().kind == NodeKind::Cube) {
        const Grid* g = self->field(kCaves);
        FATAL_UNLESS(g != nullptr, "a cube node's own data without its density grid");
        grid3 = *g;
        top3Log2 = self->box().log2Size - 1;
    }
    if (cubes) {
        const Region r3{{lo[0], lo[1], lo[2]}, {hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]}};
        const std::vector<Region> regions3 = chainRegions(r3, outLog2, top3Log2, true);
        for (int l = top3Log2; l >= outLog2; --l) {
            const Region& region = regions3[static_cast<std::size_t>(l - outLog2)];
            grid3 = composeLevel(kCaves, l, region, nodeSpacing(l), true, grid3 ? &*grid3 : nullptr, keys);
        }
    }

    // Cut each output box's grids from the shared ones, then its content.
    std::vector<NodeData> out;
    const std::int64_t s = nodeSpacing(outLog2);
    for (const NodeBox& b : boxes) {
        std::vector<FieldGrid> grids;
        for (std::size_t i = 0; i < grids2.size(); ++i) {
            const Grid& g = grids2[i];
            const std::array<int, 3> at{static_cast<int>((b.min.x - kApronSamples * s - g.origin()[0]) / s),
                                        static_cast<int>((b.min.y - kApronSamples * s - g.origin()[1]) / s), 0};
            grids.push_back({kField2D[i], g.block(at, {kNodeGridSamples, kNodeGridSamples, 1})});
        }
        if (cubes) {
            const Grid& g = *grid3;
            const std::array<int, 3> at{static_cast<int>((b.min.x - kApronSamples * s - g.origin()[0]) / s),
                                        static_cast<int>((b.min.y - kApronSamples * s - g.origin()[1]) / s),
                                        static_cast<int>((b.min.z - kApronSamples * s - g.origin()[2]) / s)};
            grids.push_back({kCaves, g.block(at, {kNodeGridSamples, kNodeGridSamples, kNodeGridSamples})});
        }
        const TerrainInputs in{b, grids};
        NodeContent content;
        content.surface = surfaceBounds(in);
        if (!cubes) {
            content.top = columnTop(in);
            content.chunkTops = chunkTops(in);
        } else {
            content.certainty = classify(in);
            // Finer than its parent's: the Surveyor picks this node's
            // children by it.
            if (content.certainty == Certainty::Mixed) content.chunkTops = chunkTops(in);
            if (request.produce != Produce::Node && content.certainty != Certainty::Mixed) {
                out.emplace_back(b, std::vector<FieldGrid>{}, std::move(content));  // the flag is its data
                continue;
            }
            // Bricks only where they are drawn: chunks (owner, 2026-12-03:
            // full detail first; coarse cube nodes' Bricks come with their
            // meshes).
            if (b.log2Size == kChunkLog2 || request.coarseBricks) content.brick = buildBrick(in);
            if (b.log2Size == kChunkLog2) content.digest = content.brick->fullDigest(worldgenDigestTerm);
        }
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
        hashValue(h, n.surface().ramp);
        for (const FieldGrid& f : n.fields()) {
            hashValue(h, f.field);
            hashGrid(h, f.grid);
        }
        if (const ColumnTop* t = n.top()) {
            hashGrid(h, t->top);
            hashGrid(h, t->water);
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

std::vector<NodeData> Cartographer::compose(const Request& request, const NodeData* root, const NodeData* self,
                                            const KeyView& keys) const {
    std::vector<NodeData> nodes;
    if (root == nullptr) {
        nodes.push_back(composeRoot(request.box, keys));
    } else {
        nodes = composeChain(request, *root, self, keys);
    }
    return nodes;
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
        // A cold key cache: only the keys this request and its root declare,
        // given in reverse order.
        const NodeBox rootBox = rootOf(p.request.box);
        const Request rootRequest{p.request.dimension, rootBox};
        KeySet declared = requiredKeys(p.request);
        const KeySet rootDeclared = requiredKeys(rootRequest);
        KeyCache cold;
        for (auto it = declared.keys.rbegin(); it != declared.keys.rend(); ++it) cold.give(*it, *keys_.find(*it));
        for (auto it = rootDeclared.keys.rbegin(); it != rootDeclared.keys.rend(); ++it)
            if (const auto k = keys_.find(*it)) cold.give(*it, *k);
        const bool isRoot = p.request.produce == Produce::Node && p.request.box.log2Size == kRootLog2;
        std::vector<NodeData> again;
        if (isRoot) {
            again = compose(p.request, nullptr, nullptr, KeyView(cold, declared));
        } else {
            // From the root, never from a node's data: the check compares
            // reuse against the full chain.
            const std::vector<NodeData> root = compose(rootRequest, nullptr, nullptr, KeyView(cold, rootDeclared));
            again = compose(p.request, &root[0], nullptr, KeyView(cold, declared));
        }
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

std::variant<double, NeedsKeys> Cartographer::estimateSurface(double x, double y, double minWavelength,
                                                              ProbeCache& cache) const {
    FATAL_UNLESS(inEntryScope(), "the Cartographer called outside a goal or function actor's turn (the entry guard)");
    if (cache.prepared_.size() > ProbeCache::kMaxEntries) cache.prepared_.clear();
    const glm::dvec3 at(x, y, 0.0);
    NeedsKeys needs;
    // The blend over key regions depends only on the tier (2D fields: columns).
    std::array<Blend, kTierCount> blends;
    for (int t = 0; t < kTierCount; ++t) blends[static_cast<std::size_t>(t)] = blendAt(static_cast<Tier>(t), KeyGrid::Column, at);
    auto field = [&](terra::Field f) {
        const std::uint32_t id = terra::fieldId(f);
        const KeyGrid grid = terra::grid(f);
        double v = 0.0;
        for (const terra::Octave& o : terra::octaves(f)) {
            if (o.wavelength < minWavelength) continue;
            const Blend& b = blends[static_cast<std::size_t>(o.tier)];
            for (int k = 0; k < b.count; ++k) {
                const KeyId& region = b.terms[static_cast<std::size_t>(k)].region;
                const double weight = b.terms[static_cast<std::size_t>(k)].weight;
                const ProbeCache::Entry e{id, o.index, region};
                auto it = cache.prepared_.find(e);
                if (it == cache.prepared_.end()) {
                    const std::optional<Key> key = keys_.find(region);
                    if (!key) {
                        if (std::find(needs.keys.begin(), needs.keys.end(), region) == needs.keys.end()) needs.keys.push_back(region);
                        continue;
                    }
                    it = cache.prepared_.emplace(e, prepareToyOctave(fieldParams(*key, id, grid), o.index, o.wavelength, grid)).first;
                }
                v += weight * o.amplitude * evaluate(it->second, at);
            }
        }
        return v;
    };
    const double l = field(terra::Field::Landmass), u = field(terra::Field::Uplift), er = field(terra::Field::Erosion),
                 d = field(terra::Field::Detail);
    if (!needs.keys.empty()) return needs;
    return terra::surface(l, u, er, d);
}

std::variant<Result, NeedsKeys> Cartographer::generate(const Request& request, const NodeData* root,
                                                       const NodeData* self) const {
    FATAL_UNLESS(inEntryScope(), "the Cartographer called outside a goal or function actor's turn (the entry guard)");
    FATAL_UNLESS(request.dimension == dimension_, "a request for another dimension");
    if (const char* why = invalidRequest(request)) fatal(why);
    const bool isRoot = request.produce == Produce::Node && request.box.log2Size == kRootLog2;
    if (isRoot) {
        FATAL_UNLESS(root == nullptr, "a root's own request given root data");
    } else {
        FATAL_UNLESS(root != nullptr, "a request below a root without the root's data");
        FATAL_UNLESS(root->box() == rootOf(request.box), "a request given another root's data");
    }
    if (self) {
        FATAL_UNLESS(request.produce != Produce::Node && self->box() == request.box,
                     "a node's own data given to a request that isn't for its children");
        FATAL_UNLESS(!self->fields().empty(), "a node's own data without its grids");
    }
    ZoneScopedN("cartographer.generate");
    const auto start = std::chrono::steady_clock::now();

    const KeySet declared = requiredKeys(request);
    if (std::vector<KeyId> missing = keys_.missing(declared); !missing.empty()) return NeedsKeys{std::move(missing)};
    const KeyView keys(keys_, declared);  // generation's only access to keys

    std::vector<NodeData> nodes = compose(request, isRoot ? nullptr : root, self, keys);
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
