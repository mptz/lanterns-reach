#include "terrain_node_mesh.h"

#include <chrono>
#include <memory>
#include <optional>

#include "bitmask_mesh.h"
#include "cartographer/terrain.h"
#include "far_tolerance.h"
#include "fatal.h"
#include "packed_quad.h"
#include "slope_normal.h"
#include "surface_mesh.h"
#include "terrain_mesh.h"

namespace {
double msSince(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}
}  // namespace

NodeMeshes meshTerrainNode(const cartographer::NodeData& d, bool atRungSize, const NodeMeshInputs& in) {
    NodeMeshes out;
    if (const cartographer::ColumnTop* top = d.top()) {
        // Roots aren't meshed: their grids are the roots' own (128² at
        // 1,024 units), and within the view radius every root splits,
        // so none is ever drawn.
        if (d.box().log2Size == cartographer::kRootLog2) return out;
        const auto t0 = std::chrono::steady_clock::now();
        // Blocks, then far surfaces from SurveyorRules::blockSpacingMax
        // (v0.2.15; owner, 2026-12-05: from the handover, 1,024).
        if (top->top.spacing() > in.rules.blockSpacingMax)
            out.slabs.push_back(meshColumnSurface(
                d.box(), *top, in.translation, in.states,
                far_tolerance::forNode(d.box().log2Size, in.rules.levelRule(), in.rules.farPixels, in.rules.blockSpacingMax), true));
        else out.slabs = meshColumnNode(d.box(), *top, in.translation, in.states);
        out.columnMs = msSince(t0);
        out.kind = NodeMeshes::Kind::Slabs;
        return out;
    }
    // A 3D chunk: its Brick translated and meshed as a chunk is.
    // (v0.2.14 step b) A coarse leaf's Brick too, at its cell size; an
    // inner node given a Brick by its sibling set's request isn't drawn.
    const auto* brick = d.brick();
    if (!brick || d.box().kind != cartographer::NodeKind::Cube) return out;
    if (d.box().log2Size != cartographer::kChunkLog2 && !atRungSize) return out;  // a draw node, or a downgrade's replacement
    const auto t0 = std::chrono::steady_clock::now();
    const MeshContext context{in.registry, in.states};
    // The fine Brick's occupancy field (octree step 5b): the fine mesh's
    // slope normals, and the coarse mesh's and the caps' from it too, so
    // both sides of a seam light a slope alike.
    std::optional<slope::Field> fineField;
    auto meshBrick = [&](const Brick<cartographer::WorldgenMaterial>& from, int cellLog2, bool coarse) {
        const std::unique_ptr<Brick<StateId>> states = in.translation.translate(from.clone());
        WorldMesh m;
        m.origin = {static_cast<double>(d.box().min.x), static_cast<double>(d.box().min.y), static_cast<double>(d.box().min.z)};
        m.cellLog2 = cellLog2;
        if (const auto* uniform = dynamic_cast<const UniformBrick<StateId>*>(states.get())) {
            if (uniform->state() != kAirState) bitmaskMeshUniform(uniform->state(), context, true, m);
        } else if (const auto* palette = dynamic_cast<const PaletteBrick<StateId>*>(states.get())) {
            // A coarse Brick's faces carry its slope normals (v0.2.15 step d2),
            // a coarse mesh's from the fine Brick's field.
            if (!coarse) fineField.emplace(*palette, in.states);
            std::vector<std::uint8_t> normals;
            if (quad::slopeNormals(m.cellLog2))
                normals = !coarse ? slope::ofBrick(*fineField) : fineField ? slope::ofCoarse(*fineField, *palette, in.states) : slope::ofBrick(*palette, in.states);
            // A coarse Brick's cells are its low 32³ (sub_cubes::downsample): the mesher reads that corner alone.
            bitmaskMeshPalette(*palette, context, true, m, normals.empty() ? nullptr : normals.data(), coarse ? kChunkSize / 2 : kChunkSize);
        }
        return m;
    };
    WorldMesh m = meshBrick(*brick, d.box().log2Size - cartographer::kChunkLog2, false);
    // A coarse mesh's bits 33–40 are slope normals: no frames in it.
    if (quad::slopeNormals(m.cellLog2))
        for (std::uint64_t raw : m.translucentQuads)
            FATAL_UNLESS(quad::normalCode(quad::unpack(raw)) == 0, "a coarse mesh with connected frames (its bits are slope normals)");
    out.chunkMs = msSince(t0);
    out.chunkMeshed = true;
    out.chunkQuads = m.quads.size() + m.translucentQuads.size() + m.cutoutQuads.size();
    if (m.quads.empty() && m.translucentQuads.empty() && m.cutoutQuads.empty()) return out;  // nothing to draw
    // A uniform Brick (a water box): one item, no sub-cubes
    // (design/terrain-states.md: water boxes stay one item). A certain solid
    // chunk has sub-cubes like any node (octree step 6e), at probes.
    if (d.content() != cartographer::Content::Solid && dynamic_cast<const UniformBrick<cartographer::WorldgenMaterial>*>(brick)) {
        out.kind = NodeMeshes::Kind::WaterBox;
        out.slabs.push_back(std::move(m));
        return out;
    }
    // Its sub-cubes (design/terrain-states.md; octree steps 4 and 5): each
    // octant's fine mesh (the node's, split at the octant boundaries) and
    // coarse one (the Brick downsampled, at twice the cell size), each with
    // its seam caps, made together.
    const auto t1 = std::chrono::steady_clock::now();  // the sub-cubes' meshing (Stats::subCubeMs)
    const std::vector<cartographer::WorldgenMaterial> coarseCells = sub_cubes::downsample(*brick);
    const auto appearance = [&](cartographer::WorldgenMaterial mat, int face) {
        return in.states.appearance(in.translation.state(mat), static_cast<orient::Face>(face));
    };
    sub_cubes::CapNormal fineNormal, coarseNormal;
    if (fineField) {
        if (quad::slopeNormals(m.cellLog2)) fineNormal = [&](glm::ivec3 c) { return fineField->code(c); };
        coarseNormal = [&](glm::ivec3 c) { return fineField->blockCode(c); };
    }
    sub_cubes::addFineCaps(m, *brick, coarseCells, appearance, fineNormal);
    out.fine = sub_cubes::splitByOctant(m);
    const std::unique_ptr<Brick<cartographer::WorldgenMaterial>> coarseBrick = cartographer::buildBrick(coarseCells, kChunkSize / 2);
    WorldMesh coarseWhole = meshBrick(*coarseBrick, m.cellLog2 + 1, true);
    sub_cubes::addCaps(coarseWhole, *brick, coarseCells, appearance, coarseNormal);
    out.coarse = sub_cubes::splitByOctant(coarseWhole, 16);
    out.subCubeMs = msSince(t1);
    out.kind = NodeMeshes::Kind::SubCubes;
    return out;
}
