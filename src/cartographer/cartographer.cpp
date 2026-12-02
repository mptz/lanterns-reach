// The Cartographer (cartographer.h; versions.md v0.2.11).

#include "cartographer/cartographer.h"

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

Cartographer::Cartographer(Dimension dimension) : dimension_(dimension) {}

std::variant<Result, NeedsKeys> Cartographer::generate(const Request& request) const {
    FATAL_UNLESS(inEntryScope(), "the Cartographer called outside a goal or function actor's turn (the entry guard)");
    FATAL_UNLESS(request.dimension == dimension_, "a request for another dimension");
    if (const char* why = invalidBox(request.box)) fatal(why);
    ZoneScopedN("cartographer.generate");
    const auto start = std::chrono::steady_clock::now();

    const KeySet declared = requiredKeys(request);
    if (std::vector<KeyId> missing = keys_.missing(declared); !missing.empty()) return NeedsKeys{std::move(missing)};
    const KeyView keys(keys_, declared);  // generation's only access to keys (steps c to e)
    (void)keys;

    Result result(request);  // content: steps d and e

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
