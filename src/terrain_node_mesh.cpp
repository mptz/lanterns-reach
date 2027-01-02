#include "terrain_node_mesh.h"

#include <chrono>
#include <memory>
#include <optional>

#include "bitmask_mesh.h"
#include "cartographer/terra.h"
#include "cartographer/terrain.h"
#include "far_tolerance.h"
#include "fatal.h"
#include "packed_quad.h"
#include "slope_normal.h"
#include "surface_mesh.h"
#include "terrain_mesh.h"
#include "voxel_ao.h"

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
        // (v0.2.15: from the handover, 1,024).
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
    // The slope normals, all from worldgen (v0.2.42 e, design/crust.md
    // "Normals from worldgen"): per fine cell its column's height-field normal (the surface
    // fields' gradient), or for a cave wall the density's gradient
    // (NodeData::caveNormals); per coarse cell the mean of its 2×2×2 fine
    // cells' (the 2×2 columns' where no cave wall is among them), so both
    // sides of a seam light a slope alike.
    const cartographer::Grid* slopeX = d.field(cartographer::kSurfaceSlopeX);
    const cartographer::Grid* slopeY = d.field(cartographer::kSurfaceSlopeY);
    FATAL_UNLESS(slopeX && slopeY, "a cube node meshed without its surface fields");
    constexpr int a = cartographer::kApron2D;  // the 2D grids' apron
    auto columnNormal = [&](int i, int j) {
        return glm::dvec3(-static_cast<double>(slopeX->at(i + a, j + a)), -static_cast<double>(slopeY->at(i + a, j + a)), 1.0);
    };
    std::vector<std::uint8_t> fineCodes(kBrickCells);
    for (int j = 0; j < kChunkSize; ++j)
        for (int i = 0; i < kChunkSize; ++i) {
            const auto code = static_cast<std::uint8_t>(slope::encode(columnNormal(i, j)));
            for (int k = 0; k < kChunkSize; ++k) fineCodes[brickCellIndex(i, j, k)] = code;
        }
    for (const auto& cn : d.caveNormals())
        fineCodes[cn.cell] = static_cast<std::uint8_t>(slope::encode({static_cast<double>(cn.x), static_cast<double>(cn.y), static_cast<double>(cn.z)}));
    // Water is the flat sea's surface, not the floor's slope under it: only in
    // columns below sea level (the crust keeps water out of caves elsewhere).
    const auto up = static_cast<std::uint8_t>(slope::encode({0.0, 0.0, 1.0}));
    std::vector<std::uint8_t> sea(static_cast<std::size_t>(kChunkSize * kChunkSize), 0);
    if (const auto* wb = d.brick())
        for (int j = 0; j < kChunkSize; ++j)
            for (int i = 0; i < kChunkSize; ++i) {
                if (cartographer::surfaceAt({d.box(), d.fields()}, i + a, j + a) >= cartographer::terra::kSeaLevel) continue;
                sea[static_cast<std::size_t>(i + kChunkSize * j)] = 1;
                for (int k = 0; k < kChunkSize; ++k)
                    if (cartographer::terra::isWater(wb->at(static_cast<std::uint32_t>(brickCellIndex(i, j, k))))) fineCodes[brickCellIndex(i, j, k)] = up;
            }
    // A coarse cell's (x, y, z < 32) code, in a Brick's layout.
    std::vector<std::uint8_t> coarseCodes;
    auto makeCoarse = [&] {
        coarseCodes.assign(kBrickCells, 0);
        constexpr int h = kChunkSize / 2;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < h; ++x) {
                const glm::dvec3 sum = columnNormal(2 * x, 2 * y) + columnNormal(2 * x + 1, 2 * y) + columnNormal(2 * x, 2 * y + 1) +
                                       columnNormal(2 * x + 1, 2 * y + 1);
                const auto code = static_cast<std::uint8_t>(slope::encode(sum));
                for (int z = 0; z < h; ++z) coarseCodes[brickCellIndex(x, y, z)] = code;
            }
        auto mean8 = [&](int x, int y, int z) {  // a coarse cell's fine cells' mean
            slope::Average mean;
            for (int dz = 0; dz < 2; ++dz)
                for (int dy = 0; dy < 2; ++dy)
                    for (int dx = 0; dx < 2; ++dx) mean.add(fineCodes[brickCellIndex(2 * x + dx, 2 * y + dy, 2 * z + dz)]);
            coarseCodes[brickCellIndex(x, y, z)] = static_cast<std::uint8_t>(mean.code());
        };
        for (const auto& cn : d.caveNormals())  // a coarse cell holding a cave wall
            mean8(static_cast<int>(cn.cell % kChunkSize) / 2, static_cast<int>(cn.cell / kChunkSize % kChunkSize) / 2,
                  static_cast<int>(cn.cell / (kChunkSize * kChunkSize)) / 2);
        for (int y = 0; y < h; ++y)  // and a coarse column over the sea (its water flat)
            for (int x = 0; x < h; ++x)
                if (sea[static_cast<std::size_t>(2 * x + kChunkSize * 2 * y)] || sea[static_cast<std::size_t>(2 * x + 1 + kChunkSize * 2 * y)] ||
                    sea[static_cast<std::size_t>(2 * x + kChunkSize * (2 * y + 1))] || sea[static_cast<std::size_t>(2 * x + 1 + kChunkSize * (2 * y + 1))])
                    for (int z = 0; z < h; ++z) mean8(x, y, z);
    };
    auto meshBrick = [&](const Brick<cartographer::WorldgenMaterial>& from, int cellLog2, bool coarse) {
        const std::unique_ptr<Brick<StateId>> states = in.translation.translate(from.clone());
        WorldMesh m;
        m.origin = {static_cast<double>(d.box().min.x), static_cast<double>(d.box().min.y), static_cast<double>(d.box().min.z)};
        m.cellLog2 = cellLog2;
        if (const auto* uniform = dynamic_cast<const UniformBrick<StateId>*>(states.get())) {
            if (uniform->state() != kAirState) bitmaskMeshUniform(uniform->state(), context, true, m);
        } else if (const auto* palette = dynamic_cast<const PaletteBrick<StateId>*>(states.get())) {
            // A coarse Brick's faces carry its slope normals (v0.2.15 step d2).
            const std::uint8_t* normals = nullptr;
            if (quad::slopeNormals(m.cellLog2)) {
                if (coarse && coarseCodes.empty()) makeCoarse();
                normals = coarse ? coarseCodes.data() : fineCodes.data();
            }
            // A coarse Brick's cells are its low 32³ (sub_cubes::downsample): the mesher reads that corner alone.
            bitmaskMeshPalette(*palette, context, true, m, normals, coarse ? kChunkSize / 2 : kChunkSize);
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
    if (coarseCodes.empty()) makeCoarse();
    if (quad::slopeNormals(m.cellLog2))
        fineNormal = [&](glm::ivec3 c) { return static_cast<std::uint32_t>(fineCodes[brickCellIndex(c.x, c.y, c.z)]); };
    coarseNormal = [&](glm::ivec3 c) { return static_cast<std::uint32_t>(coarseCodes[brickCellIndex(c.x, c.y, c.z)]); };
    sub_cubes::addFineCaps(m, *brick, coarseCells, appearance, fineNormal);
    out.fine = sub_cubes::splitByOctant(m);
    // Voxel AO's masks (render/voxel-ao; v0.2.45): at 1× and 2× each fine
    // sub-cube's, from the node's own cells (its Brick) and those across its
    // faces from the Cartographer (shellSolidity: the neighbour's own rule,
    // so borders agree with no neighbour's data).
    if (m.cellLog2 <= 1) {
        const std::vector<std::uint8_t> shell = cartographer::shellSolidity({d.box(), d.fields()});
        auto solid = [&](glm::ivec3 c) {
            if (c.x >= 0 && c.y >= 0 && c.z >= 0 && c.x < kChunkSize && c.y < kChunkSize && c.z < kChunkSize) {
                const cartographer::WorldgenMaterial w = brick->at(static_cast<std::uint32_t>(brickCellIndex(c.x, c.y, c.z)));
                return w != cartographer::kWorldgenAir && !cartographer::terra::isWater(w);
            }
            if (c.x < -1 || c.y < -1 || c.z < -1 || c.x > kChunkSize || c.y > kChunkSize || c.z > kChunkSize) return false;
            constexpr int s = kChunkSize + 2;
            return shell[static_cast<std::size_t>((c.x + 1) + s * ((c.y + 1) + s * (c.z + 1)))] != 0;
        };
        for (WorldMesh& f : out.fine)
            if (!f.quads.empty()) voxel_ao::setMasks(f, solid);
    }
    const std::unique_ptr<Brick<cartographer::WorldgenMaterial>> coarseBrick = cartographer::buildBrick(coarseCells, kChunkSize / 2);
    WorldMesh coarseWhole = meshBrick(*coarseBrick, m.cellLog2 + 1, true);
    sub_cubes::addCaps(coarseWhole, *brick, coarseCells, appearance, coarseNormal);
    out.coarse = sub_cubes::splitByOctant(coarseWhole, 16);
    out.subCubeMs = msSince(t1);
    out.kind = NodeMeshes::Kind::SubCubes;
    return out;
}
