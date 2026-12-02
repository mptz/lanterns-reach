// The Cartographer (cartographer.h; versions.md v0.2.11).

#include "cartographer/cartographer.h"

#include "cartographer/compose.h"
#include "cartographer/terrain.h"
#include "cartographer/terra_toy.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <string>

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
        if (r.childKind != NodeKind::Column || r.childZMin != 0 || r.childZMax != 0) return "a Node request with child fields set";
        return nullptr;
    }
    if (r.box.log2Size <= kChunkLog2) return "children of a chunk-sized leaf";
    const int childLog2 = r.box.log2Size - 1;
    if (r.box.kind == NodeKind::Cube && r.childKind != NodeKind::Cube) return "a cube node's children are cubes";
    if (r.childKind == NodeKind::Cube && childLog2 > kCubeCeilingLog2) return "cube children above the 2^13 ceiling";
    if (r.box.kind == NodeKind::Column && r.childKind == NodeKind::Cube) {
        const std::int64_t size = std::int64_t{1} << childLog2;
        if (r.childZMin >= r.childZMax) return "a column's cube children with no z range";
        if ((r.childZMin & (size - 1)) != 0 || (r.childZMax & (size - 1)) != 0) return "cube children's z range not aligned to their size";
        if ((r.childZMax - r.childZMin) / size > kMaxChildStack) return "cube children stacked more than kMaxChildStack high";
    } else if (r.childZMin != 0 || r.childZMax != 0) {
        return "a z range for children that aren't a column's cubes";
    }
    return nullptr;
}

std::vector<NodeBox> outputBoxes(const Request& r) {
    if (r.produce == Produce::Node) return {r.box};
    const int c = r.box.log2Size - 1;
    const std::int64_t s = std::int64_t{1} << c;
    std::vector<NodeBox> out;
    std::int64_t z0 = r.box.min.z, z1 = r.box.min.z + 1;  // a column's column children: z is 0
    std::int64_t dz = 1;
    if (r.childKind == NodeKind::Cube) {
        if (r.box.kind == NodeKind::Cube) {
            z0 = r.box.min.z;
            z1 = r.box.min.z + 2 * s;
        } else {
            z0 = r.childZMin;
            z1 = r.childZMax;
        }
        dz = s;
    }
    for (std::int64_t z = z0; z < z1; z += dz)
        for (std::int64_t y = r.box.min.y; y < r.box.min.y + 2 * s; y += s)
            for (std::int64_t x = r.box.min.x; x < r.box.min.x + 2 * s; x += s)
                out.push_back({r.childKind, {x, y, r.childKind == NodeKind::Cube ? z : 0}, c});
    return out;
}

namespace {

constexpr std::uint32_t kField2D[] = {terra::fieldId(terra::Field::Landmass), terra::fieldId(terra::Field::Uplift),
                                       terra::fieldId(terra::Field::Erosion), terra::fieldId(terra::Field::Detail)};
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
    const TerrainInputs in{root, grids, grids.back().grid};
    NodeContent content;
    content.surface = surfaceBounds(in);
    content.top = columnTop(in);
    return NodeData(root, std::move(grids), std::move(content));
}

// The chain from the root down to the request's output level, then the
// output boxes cut from the last level's grids.
std::vector<NodeData> composeChain(const Request& request, const NodeData& root, const KeyView& keys) {
    const std::vector<NodeBox> boxes = outputBoxes(request);
    const int outLog2 = boxes.front().log2Size;
    const bool cubes = boxes.front().kind == NodeKind::Cube;
    const Region r2 = footprint(request.box);

    // 2D: from the root's grids down, every level's ancestor footprint.
    std::vector<Grid> grids2;
    for (std::uint32_t f : kField2D) {
        const Grid* g = root.field(f);
        FATAL_UNLESS(g != nullptr, "root data without a 2D field");
        grids2.push_back(*g);
    }
    const std::vector<Region> regions2 = chainRegions(r2, outLog2, kRootLog2 - 1, false);
    for (int l = kRootLog2 - 1; l >= outLog2; --l) {
        const Region& region = regions2[static_cast<std::size_t>(l - outLog2)];
        for (std::size_t i = 0; i < grids2.size(); ++i)
            grids2[i] = composeLevel(kField2D[i], l, region, nodeSpacing(l), false, &grids2[i], keys);
    }

    // 3D: the density noise from the cube ceiling down.
    std::optional<Grid> grid3;
    if (cubes) {
        Region r3;
        if (request.box.kind == NodeKind::Cube) {
            const std::int64_t s = std::int64_t{1} << request.box.log2Size;
            r3 = {{request.box.min.x, request.box.min.y, request.box.min.z}, {s, s, s}};
        } else {
            r3 = r2;
            r3.min[2] = request.childZMin;
            r3.size[2] = request.childZMax - request.childZMin;
        }
        const std::vector<Region> regions3 = chainRegions(r3, outLog2, k3DChainTopLog2, true);
        for (int l = k3DChainTopLog2; l >= outLog2; --l) {
            const Region& region = regions3[static_cast<std::size_t>(l - outLog2)];
            grid3 = composeLevel(kCaves, l, region, nodeSpacing(l), true, grid3 ? &*grid3 : nullptr, keys);
        }
    }

    // Cut each output box's grids from the shared ones, then its content.
    const Grid* weirdness = root.field(kWeirdness);
    FATAL_UNLESS(weirdness != nullptr, "root data without its regional field");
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
        const TerrainInputs in{b, grids, *weirdness};
        NodeContent content;
        content.surface = surfaceBounds(in);
        if (!cubes) {
            content.top = columnTop(in);
        } else {
            content.certainty = classify(in);
            if (request.produce == Produce::Children && content.certainty != Certainty::Mixed) {
                out.emplace_back(b, std::vector<FieldGrid>{}, std::move(content));  // the flag is its data
                continue;
            }
            content.brick = buildBrick(in);
            if (b.log2Size == kChunkLog2) content.digest = content.brick->fullDigest(worldgenDigestTerm);
        }
        out.emplace_back(b, std::move(grids), std::move(content));
    }
    return out;
}

}  // namespace

Cartographer::Cartographer(Dimension dimension) : dimension_(dimension) {}

std::variant<Result, NeedsKeys> Cartographer::generate(const Request& request, const NodeData* root) const {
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
    ZoneScopedN("cartographer.generate");
    const auto start = std::chrono::steady_clock::now();

    const KeySet declared = requiredKeys(request);
    if (std::vector<KeyId> missing = keys_.missing(declared); !missing.empty()) return NeedsKeys{std::move(missing)};
    const KeyView keys(keys_, declared);  // generation's only access to keys

    std::vector<NodeData> nodes;
    if (isRoot) {
        nodes.push_back(composeRoot(request.box, keys));
    } else {
        nodes = composeChain(request, *root, keys);
    }
    Result result(request, std::move(nodes));

    const Metrics& m = metrics();
    telemetry::Registry& r = telemetry::registry();
    const auto k = static_cast<std::size_t>(request.box.kind);
    r.add(m.byKind[k]);
    r.add(m.bySize[static_cast<std::size_t>(request.box.log2Size - kChunkLog2)]);
    const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
    r.record(m.timeByKind[k], telemetry::microseconds(took.count()));
    return result;
}

EntryScope::EntryScope() {
    telemetry::registry().attachThread();
    (void)metrics();  // registered before the first request records
    ++tEntryDepth;
}
EntryScope::~EntryScope() { --tEntryDepth; }
bool inEntryScope() { return tEntryDepth > 0; }

}  // namespace cartographer
