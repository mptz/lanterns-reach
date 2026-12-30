#include "world_record.h"

#include <cstring>

#include "cartographer/terrain.h"
#include "hash.h"

namespace {
std::uint64_t bitsOf(double v) {
    std::uint64_t u;
    std::memcpy(&u, &v, sizeof u);
    return u;
}
std::uint64_t bitsOf(float v) {
    std::uint32_t u;
    std::memcpy(&u, &v, sizeof u);
    return u;
}
std::uint64_t digestOf(std::uint64_t h, const cartographer::Grid& g) {
    for (std::int64_t o : g.origin()) h = mix64(h ^ static_cast<std::uint64_t>(o));
    h = mix64(h ^ static_cast<std::uint64_t>(g.spacing()));
    for (int n : g.size()) h = mix64(h ^ static_cast<std::uint64_t>(n));
    for (float v : g.values()) h = mix64(h ^ bitsOf(v));
    return h;
}
}  // namespace

const char* firstDifference(const NodeDataDigest& a, const NodeDataDigest& b) {
    if (a.content != b.content || a.certain != b.certain) return "classification";
    if (a.surface != b.surface) return "surface";
    if (a.hasFields && b.hasFields && a.fields != b.fields) return "fields";
    if (a.hasBrick && b.hasBrick && a.brick != b.brick) return "brick";
    if (a.hasTop && b.hasTop && a.top != b.top) return "top";
    return nullptr;
}

NodeDataDigest digestOf(const cartographer::NodeData& d) {
    NodeDataDigest out;
    out.content = d.content();
    out.certain = d.certain();
    const cartographer::SurfaceBounds& s = d.surface();
    out.surface = mix64(mix64(mix64(bitsOf(s.low)) ^ bitsOf(s.high)) ^ (s.exact ? 1u : 0u));
    if (const auto* b = d.brick()) {
        out.hasBrick = true;
        out.brick = b->fullDigest(cartographer::worldgenDigestTerm);
    }
    if (!d.fields().empty()) {
        out.hasFields = true;
        std::uint64_t h = 0x9E3779B97F4A7C15ull;
        for (const cartographer::FieldGrid& f : d.fields()) h = digestOf(mix64(h ^ f.field), f.grid);
        out.fields = h;
    }
    if (const auto* t = d.top()) {
        out.hasTop = true;
        std::uint64_t h = digestOf(0x7F4A7C159E3779B9ull, t->top);
        for (const auto& m : t->material) h = mix64(h ^ cartographer::worldgenDigestTerm(m));
        for (const auto& r : t->beneath) h = mix64(mix64(h ^ cartographer::worldgenDigestTerm(r.material)) ^ r.end);
        for (float v : t->surface) h = mix64(h ^ bitsOf(v));
        out.top = h;
    }
    return out;
}
