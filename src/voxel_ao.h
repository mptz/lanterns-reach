#pragma once
// Voxel AO's masks (render/voxel-ao; v0.2.45): what a mesh carries for the
// G-buffer pass's corner AO (shaders/voxel_ao.glsl, which defines the
// layout): for each cell of each opaque quad, which of the 8 cells around
// the one its face looks into (in the face's plane) occlude. Made with the
// mesh from its cells, the quads untouched, so greedy meshing still merges
// by appearance alone; the fragment reads one byte, not the cells.

#include <cstdint>
#include <functional>
#include <vector>

#include <glm/vec3.hpp>

#include "world_query.h"

namespace voxel_ao {

// Sets `m.ao` from `occludes(cell)`, cells in the mesh's own (from its
// origin), read as far as one beyond its cells (a shell of one). Leaves it
// empty where no quad is occluded at all.
void setMasks(WorldMesh& m, const std::function<bool(glm::ivec3)>& occludes);

// A cell's cells around (bit (a + 1) + 3 (b + 1) for the cell at a·R + b·U
// from the one the face looks into; voxelAo's `around`), as the fragment
// reads them from its byte: 0 where the mesh has none. `quad` indexes m.quads; (a, b) the cell's place along its bit and
// row axes.
std::uint32_t mask(const WorldMesh& m, std::size_t quad, int a, int b);

}  // namespace voxel_ao
