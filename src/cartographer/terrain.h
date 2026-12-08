#pragma once
// Terra's terrain from sampled fields (versions.md v0.2.11 step e; v0.2.15
// step f): the density at a sample, bounds and classification, a column
// node's topmost-solid height field, and Bricks at a cube node's spacing.
//
//   solid where z < surface and bias(surface − z) + caves > 0
//
// `surface` comes from the node's 2D grid at the sample's column; `caves` is
// the node's 3D noise, sampled only below `surface` (v0.2.15 step g: caves
// only carve), and column nodes have none (owner, 2026-11-29). A cell of a Brick at spacing
// s takes the sample at its minimum corner, so cells at every spacing share
// positions.

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>


#include "brick.h"
#include "cartographer/grid.h"
#include "cartographer/worldgen_material.h"

namespace cartographer {

// The digest's per-entry term for worldgen materials (data/content-digest's
// H; the Cartographer's own, compared by sampled regeneration).
std::uint64_t worldgenDigestTerm(const WorldgenMaterial& m);

// A node's sampled grids, before its data is made (internal to the
// Cartographer; public for tests).
struct TerrainInputs {
    const NodeBox& box;
    const std::vector<FieldGrid>& fields;  // its 2D fields, and 3D noise for a cube node
    const Grid* field(std::uint32_t id) const;
};
// `surface` at a sample of the node's 2D grids.
double surfaceAt(const TerrainInputs& in, int i, int j);
// The density at a sample of a cube node's 3D grid: bias + caves below
// `surface`, and −crust above it (air; the caves field isn't read there).
double densityAt(const TerrainInputs& in, int i, int j, int k);
// The surface's bounds over the node's footprint at full detail: its
// samples' range widened by the octaves its spacing omits and by the
// sampled octaves' change between samples (kNoiseSlope).
SurfaceBounds surfaceBounds(const TerrainInputs& in);
// How far `surface` may still move, anywhere, below a node of size 2^log2:
// the octaves its spacing omits (from the octave table alone, no noise: the
// Surveyor's early stop, v0.2.15 step d).
double surfaceStillToCome(int log2);
// How far `surface` at full detail anywhere within `reach` (horizontally) of
// a point may be from the planning probe there (Terrain::heightAt: the
// octaves down to 16, a 4-unit spacing's): the octaves it omits and the
// rest's change over `reach` (kNoiseSlope). From the octave table alone, so
// a plan using it is a pure function of the viewpoint (v0.2.15 step g).
double probeReach(double reach);
// A cube node's certainty: certainly air above sea level or in a cavern
// deeper than the crust under the surface (where water doesn't reach);
// water where certainly air, below sea level and above the surface
// everywhere; solid (chunks only); or mixed. Between samples, the omitted octaves and the
// sampled ones' slope (kNoiseSlope, measured, not proven) widen the bounds:
// acceptance 5 checks them against full detail.
Certainty classify(const TerrainInputs& in);
ColumnTop columnTop(const TerrainInputs& in);
// The node's Brick at its spacing: 64³ cells, each from the sample at its
// minimum corner; materials by the topmost-solid rule (terra_toy.h).
std::unique_ptr<Brick<WorldgenMaterial>> buildBrick(const TerrainInputs& in);

}  // namespace cartographer
