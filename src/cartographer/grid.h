#pragma once
// Sample grids and node data (world/octave-pyramid; versions.md v0.2.11
// step d). A grid holds one field's samples at a spacing, on the world
// lattice of that spacing (sample positions are multiples of it), with an
// apron of samples outside its node's box (meshing reads neighbours there:
// normals, and a block's sides).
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

// The apron: samples beyond the box on each side. The 3D grids' (the caves)
// is kApronSamples; the 2D grids' (landmass, the surface fields, the stone
// line) wider, kApron2D (v0.2.42), so a cell's search for a steep face beside
// it reaches the soil's depth (4 units at full detail) and still stops short
// of the 2D apron's outermost samples, whose slopes are one-sided. A 3D
// column index i is 2D index i + kApronOffset.
inline constexpr int kApronSamples = 2;
inline constexpr int kApron2D = 5;
inline constexpr int kApronOffset = kApron2D - kApronSamples;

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
inline constexpr int kNodeGridSamples = kGridSamples + 1 + 2 * kApronSamples;  // 3D
inline constexpr int kNodeGrid2DSamples = kGridSamples + 1 + 2 * kApron2D;

struct FieldGrid {
    std::uint32_t field;
    Grid grid;
};

// Derived fields (v0.2.42 b; design/crust.md, worldgen/surface-fields): computed from the
// sampled fields, not noise, carried in a node's fields with them (so the
// fingerprint and sampled regeneration cover them). Ids past every noise
// field's (terra::kFieldIdCount).
// The surface fields: `surface`'s gradient (∂h/∂x, ∂h/∂y, unitless) per 2D
// sample, by central differences over the node's grid (the apron holds its
// cells' neighbours), one-sided at the grid's own edges.
inline constexpr std::uint32_t kSurfaceSlopeX = 0x100, kSurfaceSlopeY = 0x101;
// Openness (v0.2.42 g3): `erosion`'s E/σ per 2D sample as `landmass`'s pass
// left it (rugged ground high), where the crust may thin (O2).
inline constexpr std::uint32_t kOpenness = 0x102;
// The geology's 2D inputs on its lattice (v0.2.43; design/geology.md,
// geology/rock-selection): the mountain belts' weight (from the trigger) and
// the cover's base elevation (units), at the lattice's columns, spacing and
// origin as the 3D geology fields'. v0.2.44 a: the volcanic tier's base
// elevation (units) and how much of its province is rift (0 to 1).
inline constexpr std::uint32_t kGeoBelt = 0x103, kGeoBase = 0x104, kGeoVolcanic = 0x105, kGeoRift = 0x106;

// What bounds say of a cube node's box (terrain.h): nothing, or the same at
// every cell at full detail.
enum class Content : std::uint8_t { Mixed, Air, Water, Solid };
const char* contentName(Content c);

// The surface's range over a node's footprint as sampled: exact (the
// voxels' columns) at spacing 1, else what its level saw (v0.2.15 step i:
// no bounds from the generator's formulas).
struct SurfaceBounds {
    double low = 0.0, high = 0.0;
    bool exact = false;
};
// A cube node's classification: uniform (air, water, solid) by its own
// cells, relative to its level; `certain` where that holds at full detail
// too (chunks; air above the declared ceiling). Only a certain node has
// nothing below it to make.
struct Classification {
    Content content = Content::Mixed;
    bool certain = false;
};
// A guess at what each of a cube node's 8 children holds (v0.2.16 b6; in
// outputBoxes' order, x fastest, then y, then z), from the surface over the
// child's columns: air or water where every cell lies above the surface (by
// height: water below sea level), buried where every cell lies below it
// (rock, or caves: not known), else mixed.

// A column node's top, per sample of its 2D grids: on land the top face's
// height at the node's spacing s (s · round(surface / s)) and the top's
// material, decided by `surface` itself, not the rounded top (land is land
// however coarse the block); at sea (surface below sea level) the water's
// top at sea level, its material water by depth band (v0.2.14 step f: the
// 2D's sea is opaque water, so the floor under it isn't drawn).
// A run of one material down a column's side, below its top cell: through
// the `end`-th cell below it (from the previous run's end; the last run's
// kRunOpen, to the bottom).
struct SideRun {
    WorldgenMaterial material;
    std::uint16_t end = 0;
};
inline constexpr int kBeneathRuns = 6;  // per sample: below the top cell (scree, soil, subsoil, gravel, stone, and one spare)
inline constexpr std::uint16_t kRunOpen = 0xFFFF;
struct ColumnTop {
    Grid top;
    std::vector<WorldgenMaterial> material;  // per sample, as the grids
    // The materials down a block's sides below its top cell, at the node's
    // spacing (v0.2.42 g1: the layers' profile, in cells; before, one
    // material), kBeneathRuns per sample (sample k's at k · kBeneathRuns;
    // runs past the last repeat it).
    std::vector<SideRun> beneath;
    // The surface itself, unrounded, per sample (the sea's: sea level): what
    // a far surface's triangles are made from (versions.md v0.2.15 step c).
    std::vector<float> surface;
    // That drawn surface's gradient per sample (∂/∂x, ∂/∂y; the sea flat), the
    // 2D's normals (v0.2.42 b: from worldgen, not its meshers): as the
    // surface fields (kSurfaceSlopeX), over `surface` (fillSlope, terrain.h).
    std::vector<float> slopeX, slopeY;
};

// What a node holds besides its sampled fields (step e).
struct NodeContent {
    Content content = Content::Mixed;
    bool certain = false;  // the certainty holds at full detail
    SurfaceBounds surface;
    std::optional<ColumnTop> top;                     // column nodes and roots
    std::unique_ptr<Brick<WorldgenMaterial>> brick;   // cube nodes: 64³ cells at their spacing
    std::optional<std::uint64_t> digest;              // chunk-sized leaves: the Brick's content digest
    // Cave walls' normals (v0.2.42 e, design/crust.md, worldgen/terrain-normals):
    // per solid cell below the safe band beside a cell that isn't (caves
    // carve only there), the density's gradient turned outward, −∇(bias +
    // caves) by central differences over the samples and their apron. Every
    // other face of the node is the height field's, its column's normal
    // from the surface fields. For the mesher, in the turn that made them.
    struct CaveNormal {
        std::uint32_t cell;  // brickCellIndex
        float x, y, z;
    };
    std::vector<CaveNormal> caveNormals;
};

// A node's sampled fields and content. A root holds its 2D field at a
// spacing of 1,024; a node below holds the 2D field at its spacing on its
// footprint, and a cube node the 3D noise on its box too. A uniform (air,
// water) child of a sibling set holds no grids and no Brick: its flag is its
// data. A certain solid chunk keeps its Brick (octree step 6e): it is meshed
// like any node.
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
    Content content() const { return content_.content; }
    bool certain() const { return content_.certain; }
    const SurfaceBounds& surface() const { return content_.surface; }
    const ColumnTop* top() const { return content_.top ? &*content_.top : nullptr; }
    const Brick<WorldgenMaterial>* brick() const { return content_.brick.get(); }
    std::optional<std::uint64_t> digest() const { return content_.digest; }
    const std::vector<NodeContent::CaveNormal>& caveNormals() const { return content_.caveNormals; }
    std::size_t bytes() const;

private:
    NodeBox box_;
    std::vector<FieldGrid> fields_;
    NodeContent content_;
};

}  // namespace cartographer
