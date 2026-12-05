#pragma once
// Sample grids and node data (world/octave-pyramid; versions.md v0.2.11
// step d). A grid holds one field's composed samples at a spacing, on the
// world lattice of that spacing (sample positions are multiples of it), with
// an apron of samples outside its node's box for the interpolation kernel.
// Node data is a node's grids, const once made (world/octave-pyramid: node
// grids are const in the type system; vectors, never plain pointers).

#include <array>
#include <cstdint>
#include <vector>

#include <memory>
#include <optional>

#include "brick.h"
#include "cartographer/request.h"
#include "cartographer/seed_keys.h"
#include "cartographer/worldgen_material.h"

namespace cartographer {

// The apron: samples beyond the box on each side, the reach of the 4-point
// Dubuc–Deslauriers kernel (world/octave-pyramid).
inline constexpr int kApronSamples = 2;

class Grid {
public:
    // `origin` is the world position of sample (0, 0, 0); n[2] is 1 for 2D.
    Grid(std::array<std::int64_t, 3> origin, std::int64_t spacing, std::array<int, 3> n, std::vector<float> values);

    const std::array<std::int64_t, 3>& origin() const { return origin_; }
    std::int64_t spacing() const { return spacing_; }
    const std::array<int, 3>& size() const { return n_; }
    bool is3D() const { return n_[2] > 1; }
    float at(int i, int j, int k = 0) const {
        return values_[static_cast<std::size_t>(i) +
                       static_cast<std::size_t>(n_[0]) * (static_cast<std::size_t>(j) + static_cast<std::size_t>(n_[1]) * static_cast<std::size_t>(k))];
    }
    const std::vector<float>& values() const { return values_; }
    // The world position of sample (i, j, k).
    std::array<std::int64_t, 3> position(int i, int j, int k = 0) const {
        return {origin_[0] + i * spacing_, origin_[1] + j * spacing_, origin_[2] + k * spacing_};
    }
    // The block of this grid starting at sample `start` with n samples a side.
    Grid block(std::array<int, 3> start, std::array<int, 3> n) const;
    bool operator==(const Grid&) const = default;

private:
    std::array<std::int64_t, 3> origin_;
    std::int64_t spacing_;
    std::array<int, 3> n_;
    std::vector<float> values_;  // x fastest, then y, then z
};

// The samples per axis of a node's grid below the roots: N = 64, plus the
// far edge, plus the apron on both sides.
inline constexpr int kNodeGridSamples = kGridSamples + 1 + 2 * kApronSamples;

struct FieldGrid {
    std::uint32_t field;
    Grid grid;
};

// What bounds say of a cube node's box (terrain.h): nothing, or the same at
// every cell at full detail.
enum class Certainty : std::uint8_t { Mixed, Air, Water, Solid };
const char* certaintyName(Certainty c);

// The surface's bounds over a node's footprint at full detail: the lowest and
// highest it can be, and the widest ramp above it. A planner asks for cube
// nodes over [low − the crust's reach, high + ramp] (world/surveyor).
struct SurfaceBounds {
    double low = 0.0, high = 0.0, ramp = 0.0;
};

// A column node's top, per sample of its 2D grids: on land the top face's
// height at the node's spacing s (s · round(surface / s)) and the top's
// material, decided by `surface` itself, not the rounded top (land is land
// however coarse the block); at sea (surface below sea level) the water's
// top at sea level, its material water by depth band (v0.2.14 step f;
// owner, 2026-12-05: the 2D's sea is opaque water, so the floor under it
// isn't drawn).
struct ColumnTop {
    Grid top;
    std::vector<WorldgenMaterial> material;  // per sample, as the grids
    // The material of the cell under the top one, at the node's spacing (a
    // block's sides below its top: dirt or stone), per sample.
    std::vector<WorldgenMaterial> beneath;
};

// What a node holds besides its composed fields (step e).
struct NodeContent {
    Certainty certainty = Certainty::Mixed;
    SurfaceBounds surface;
    std::optional<ColumnTop> top;                     // column nodes and roots
    std::unique_ptr<Brick<WorldgenMaterial>> brick;   // cube nodes: 64³ cells at their spacing
    std::optional<std::uint64_t> digest;              // chunk-sized leaves: the Brick's content digest
    std::vector<std::int32_t> chunkTops;               // column nodes and mixed cube nodes up to kChunkTopsMaxLog2: see chunkTops (terrain.h)
};

// Nodes up to this size carry their chunk columns' top chunks (a 2^10 node
// has 16² of them; the octree's roots are 2^10, so no 3D node is larger).
inline constexpr int kChunkTopsMaxLog2 = 10;

// A node's composed fields and content. A root holds its own grids (the 2D
// fields at a spacing of 1,024, the regional 3D field at 4,096); a node below
// holds every 2D field at its spacing on its footprint, and a cube node the
// 3D noise on its box too. A certainly air, water or solid child of a
// sibling set holds no grids and no Brick: its flag is its data.
class NodeData {
public:
    NodeData(NodeBox box, std::vector<FieldGrid> fields, NodeContent content = {})
        : box_(box), fields_(std::move(fields)), content_(std::move(content)) {}
    NodeData(NodeData&&) = default;
    NodeData& operator=(NodeData&&) = default;
    NodeData(const NodeData&) = delete;
    NodeData& operator=(const NodeData&) = delete;

    const NodeBox& box() const { return box_; }
    const std::vector<FieldGrid>& fields() const { return fields_; }
    const Grid* field(std::uint32_t id) const {
        for (const FieldGrid& f : fields_)
            if (f.field == id) return &f.grid;
        return nullptr;
    }
    Certainty certainty() const { return content_.certainty; }
    const SurfaceBounds& surface() const { return content_.surface; }
    const ColumnTop* top() const { return content_.top ? &*content_.top : nullptr; }
    const Brick<WorldgenMaterial>* brick() const { return content_.brick.get(); }
    const std::vector<std::int32_t>& chunkTops() const { return content_.chunkTops; }
    std::optional<std::uint64_t> digest() const { return content_.digest; }
    std::size_t bytes() const;

private:
    NodeBox box_;
    std::vector<FieldGrid> fields_;
    NodeContent content_;
};

}  // namespace cartographer
