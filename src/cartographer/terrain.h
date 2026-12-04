#pragma once
// Terra's terrain from composed fields (versions.md v0.2.11 step e): the
// density at a sample, bounds and classification, a column node's
// topmost-solid height field, and Bricks at a cube node's spacing.
//
//   density = bias(surface − z, profile(overhang share)) + caves
//
// `surface` comes from the node's composed 2D fields at the sample's column;
// the overhang share is per column, from the node's composed 2D `overhang`
// (the design's ramp width w(x, y)); `caves` is the node's composed
// 3D noise, zero for column nodes (owner, 2026-11-29: column nodes see the 2D
// fields and the bias alone). A cell of a Brick at spacing s takes the
// sample at its minimum corner, so cells at every spacing share positions.

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <glm/vec3.hpp>

#include "brick.h"
#include "cartographer/grid.h"
#include "cartographer/worldgen_material.h"

namespace cartographer {

// The regional `weirdness` anywhere, from a root's grid by direct tricubic
// (Catmull–Rom, which is the 4-point kernel's weights at the midpoint)
// interpolation: one formula at any point, so it is the same however reached.
double weirdnessAt(const Grid& rootWeirdness, const glm::dvec3& p);

// The digest's per-entry term for worldgen materials (data/content-digest's
// H; the Cartographer's own, compared by sampled regeneration).
std::uint64_t worldgenDigestTerm(const WorldgenMaterial& m);

// A node's composed grids, before its data is made (internal to the
// Cartographer; public for tests).
struct TerrainInputs {
    const NodeBox& box;
    const std::vector<FieldGrid>& fields;  // its 2D fields, and 3D noise for a cube node
    const Grid* field(std::uint32_t id) const;
};
// `surface` at a sample of the node's 2D grids.
double surfaceAt(const TerrainInputs& in, int i, int j);
// The overhang share of a column.
double overhangShareAt(const TerrainInputs& in, int i, int j);
// The density at a sample of a cube node's 3D grid.
double densityAt(const TerrainInputs& in, int i, int j, int k);
SurfaceBounds surfaceBounds(const TerrainInputs& in);
// A cube node's certainty: certainly air above sea level or in a cavern;
// water where certainly air, below sea level and above the surface
// everywhere; solid; or mixed. Bounds between samples are a margin (an
// eighth of the samples' spread, for the cubic kernel's overshoot), not a
// proof: acceptance 5 checks them against full detail.
Certainty classify(const TerrainInputs& in);
ColumnTop columnTop(const TerrainInputs& in);
// A column or mixed cube node's top chunk per 64-unit chunk column of its
// footprint (row-major, x fastest; empty above kChunkTopsMaxLog2): z / 64 of the highest chunk the terrain
// may reach (the surface plus its overhang ramp and this node's margin for
// the octaves still to come), so every chunk above it is certainly air
// (owner, 2026-12-03: one chunk per column first, the rest filled in
// progressively). From this node's own grid: coarser nodes give higher,
// safe estimates.
std::vector<std::int32_t> chunkTops(const TerrainInputs& in);
// The node's Brick at its spacing: 64³ cells, each from the sample at its
// minimum corner; materials by the topmost-solid rule (terra_toy.h).
std::unique_ptr<Brick<WorldgenMaterial>> buildBrick(const TerrainInputs& in);

}  // namespace cartographer
