#pragma once
// The WorldQuery API (versions.md, v0.1.x shared rules;
// core/opaque-chunk-queries). Everything that reads or edits the world —
// targeting, tools, preview, rendering, lighting — goes through this small
// semantic interface. There is deliberately NO bulk cell access: the world
// answers rays itself, meshes itself and reports its own light emitters.
// `probe` is a single-cell read for bounded, edit-local use only (pick-block,
// placement checks, a tool's small footprint) — never looped over a region.
//
// v0.2.1 implements it with one 64³ chunk (chunk_world.h).

#include <cstdint>
#include <optional>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "blocks.h"
#include "chunk_coord.h"
#include "coords.h"

struct RayHit {
    CellPos cell;          // the solid cell hit
    glm::ivec3 normal{0};  // outward normal of the face entered; (0,0,0) if the ray started inside `cell`
    WorldPos point;        // where the ray meets that face (the origin, if it started inside)
    StateId state;
    double distance = 0.0;
};

struct Edit {
    CellPos cell;
    StateId state;  // kAirState removes
    bool operator==(const Edit&) const = default;
};
struct EditSet {
    std::vector<Edit> edits;
    bool operator==(const EditSet&) const = default;
};

struct ApplyResult {
    std::size_t changed = 0;          // cells whose state actually changed
    std::vector<CellPos> rejected;    // edits outside the world (ignored)
};

// A chunk's mesh (world/chunk-meshing): packed quads (packed_quad.h),
// positions relative to the mesh origin, which the renderer rebases through
// coords.h like everything else (mesh origins lie on the integer lattice).
// Opaque faces go to the G-buffer; translucent faces (render/transparency)
// to a separate array drawn by the OIT passes. Each translucent cell emits
// its own faces, wound outward, wherever its neighbour isn't the same group
// (block type): air, opaque, another tint, or outside the world.
// Cutout faces (world/chunk-meshing, v0.2.5) are drawn in the G-buffer like
// opaque ones, by a second draw that alpha-tests, so they have an array of
// their own and the opaque draw keeps early depth testing.
struct WorldMesh {
    WorldPos origin;
    // Its cells are 2^cellLog2 units (v0.2.12: terrain nodes meshed at their
    // spacing); quads' positions and extents are in its cells. 0 for chunks.
    int cellLog2 = 0;
    std::vector<std::uint64_t> quads;
    std::vector<std::uint64_t> translucentQuads;
    std::vector<std::uint64_t> cutoutQuads;
    // A far surface's arrays (surface_mesh.h; versions.md v0.2.15 step c):
    // x and y in cells, heights in eighths of a unit above the origin's z.
    std::vector<std::uint32_t> surfaceAppearances;
    std::vector<std::uint64_t> surfaceVertices;
    std::vector<std::uint16_t> surfaceIndices;
    // Voxel AO's masks (render/voxel-ao; v0.2.45, voxel_ao.h): per opaque
    // quad, each of its cells' 8 cells around the one it faces, packed
    // little-endian into 64-bit words. Empty: no AO on this mesh.
    std::vector<std::uint64_t> ao;
    bool empty() const {
        return quads.empty() && translucentQuads.empty() && cutoutQuads.empty() && surfaceIndices.empty();
    }
};

// A mesh's geometry's exact extent, in units from its origin (v0.2.16: the
// culling boxes): every quad's corners and every surface vertex, as the
// shaders place them (shaders/quad.glsl quadCorner, shaders/surface.glsl).
// Empty (lo > hi) for a mesh with neither.
struct MeshBounds {
    glm::vec3 lo{1.0f}, hi{-1.0f};
    bool empty() const { return lo.x > hi.x; }
    bool operator==(const MeshBounds&) const = default;
};
MeshBounds meshBounds(const WorldMesh& mesh);

struct Emitter {
    CellPos cell;
    glm::vec3 emissive{0.0f};  // linear: an opaque block's emissive, or a translucent block's emission
};

class WorldQuery {
public:
    virtual ~WorldQuery() = default;

    // First solid cell along the ray within maxDistance. `dir` need not be
    // normalized (distances are in units of |dir|·t, i.e. world units after
    // normalization inside).
    virtual std::optional<RayHit> raycast(const WorldPos& origin, const glm::dvec3& dir, double maxDistance) const = 0;
    // Single-cell semantic probe. Cells outside the world read as air.
    virtual StateId probe(const CellPos& cell) const = 0;
    // Whether an edit of `cell` would be accepted (apply rejects the rest).
    // Tools use it so their planned edit sets — what preview shows — never
    // contain an edit that apply would drop. Always true for an unbounded
    // world.
    virtual bool editable(const CellPos& cell) const = 0;
    // Applies every edit that lands inside the world and rejects (reports,
    // ignores) the rest. Rejected edits change nothing, including the
    // generation.
    virtual ApplyResult apply(const EditSet& edits) = 0;

    // Meshing is chunk-granular: the chunks edited since they were last
    // meshed, and the mesh of one chunk (positions relative to its minimum
    // corner, which is the mesh origin). Building a chunk's mesh clears its
    // dirtiness. Everything outside a chunk is treated as air.
    virtual std::vector<ChunkId> dirtyChunks() const = 0;
    virtual WorldMesh buildMesh(const ChunkId& chunk) = 0;
    virtual std::vector<Emitter> emitters() const = 0;

    // Monotonic edit counter: changes whenever apply() changes a cell, so
    // derived views (mesh, lights) know when to rebuild.
    virtual std::uint64_t generation() const = 0;
};
