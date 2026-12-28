#pragma once
// The terrain as the game shows it (versions.md v0.2.12, "Two trees"): the
// trees and the Surveyor for one viewpoint, every node meshed as it is made
// (the tree's visitor), and the meshes as render items for the app to
// upload. The renderer isn't seen here: the app moves the items into it.
//   - The Surveyor marks out again as the viewpoint moves (more than
//     kReplanDistance since it last did); the tree builds within a time
//     budget a frame.
//   - Evicted nodes' items are retired (an empty mesh, a newer version) and
//     their ids reused.
//   - What the quadtree draws follows what is on the GPU: a leaf is drawn once
//     its meshes are installed; a parent stays drawn until all its
//     children's are, then the swap happens in one frame. Merging is
//     immediate: the parent kept its mesh (world/surveyor).
//   - 3D: each made drawable leaf's Brick (a chunk's, or a coarse rung's
//     leaf's at its cell size; v0.2.14) meshed by the chunk mesher (cells
//     outside it read as air), drawn once installed while it is still a
//     drawable leaf. Water is static water in chunks and opaque water by
//     depth band in coarse leaves and the 2D (v0.2.14 step f). Open sea at full detail (a
//     node certain to be water) is a uniform box of static water.
//   - The 2D and the 3D (octree step 6a): every column node is drawn where
//     the plan wants it, the 3D too; the renderer draws the 3D first and
//     the 2D only where the 3D drew nothing (the stencil). Column nodes
//     beyond the view radius aren't drawn: the far edge is round.
//   - Retiring (the Surveyor marks intent, the tree
//     carries it out): a leaf whose detail is None isn't drawn, and the
//     tree releases it at the next update, before the plan
//     (Terrain::release, nothing held). Between rungs (v0.2.14 step d: no
//     holding until the replacement is drawn): an upgrade holds the old leaf's
//     meshes until its seen children are drawn (b4); a downgrade retires the
//     finer leaves, and the coarse leaf is made as one when a seen sample, a
//     probe or the sweep asks for it. The gap either leaves lies inside marked
//     3D, so those refill it.
//   - Requests come from three sources: the seen samples (seen_samples.h),
//     the probes, and the background sweep.
//   - No 2D below the surface's lowest point (versions.md v0.2.13 step b):
//     from a viewpoint below kLowest2DTop no column node is drawn, by that
//     global bound alone (no test of the terrain at the viewpoint: a cave can
//     look out at distant terrain).

#include <deque>
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <glm/mat4x4.hpp>

#include "blocks.h"
#include "cartographer/terra_toy.h"
#include "coords.h"
#include "seen_samples.h"
#include "state_table.h"
#include "sub_cubes.h"
#include "surveyor.h"
#include "terrain_mesh.h"
#include "terrain_node_mesh.h"
#include "terrain_tree.h"
#include "world_query.h"
#include "worldgen_translation.h"

class SurveyorDraw {
public:
    // The lowest top the 2D can draw (units): the lowest the surface can be
    // (terra::kSurfaceFloor, declared), less half the coarsest column spacing (a top
    // is rounded to its node's spacing; a root's is 2¹⁷ / 64).
    static double lowest2DTop();

    // Render items from `firstItem` up (the chunk world's are below it).
    // `rules`: the Surveyor's (tests: a smaller 3D sphere).
    // Beside the Surveyor it shows (attic/surveyor-overhaul.md stage 3a:
    // the frame and GPU side, owned by the app next to the Surveyor, not by
    // it); the Surveyor outlives it.
    SurveyorDraw(Surveyor& surveyor, const BlockRegistry& registry, std::uint32_t firstItem);
    SurveyorDraw(const SurveyorDraw&) = delete;
    SurveyorDraw& operator=(const SurveyorDraw&) = delete;

    // A mesh to upload: a node's slab, or an empty mesh retiring an item.
    struct Upload {
        std::uint32_t item;
        std::uint64_t version;
        WorldMesh mesh;
    };
    struct Stats {
        bool planned = false;  // the Surveyor marked out this call
        bool frontierScanned = false;  // the frontier probes were synced this call
        double frontierMs = 0;         // its time
        PlanStats plan;
        BuildStats build;
        double meshMs = 0;
        std::size_t items = 0, retired = 0;
        int released = 0;                                             // retiring nodes the tree released
        std::size_t chunks = 0, chunkQuads = 0;                       // 3D chunks meshed this call, and their quads
        double chunkMeshMs = 0;
        double subCubeMs = 0;  // (octree) of it after the fine mesh: the split, the downsample, the coarse mesh, the caps
    };
    // Each 3D chunk item's flag (1; 0 for the rest: Renderer::setChunkFlag), when
    // the tree or the items have changed since the last call; else nothing.
    std::vector<std::pair<std::uint32_t, std::uint8_t>> chunkFlags();
    // Each item's terrain kind as of the last chunkFlags call that changed
    // anything (octree step 6a; Renderer::setTerrainKind): kTerrain2D for a
    // column node's items, with kTerrainInReach where its footprint meets a
    // cube root's (the 3D's extent), 0 for the rest; then nothing until the
    // next change.
    static constexpr std::uint8_t kTerrain2D = 1, kTerrainInReach = 2, kTerrain2DProbe = 4;  // Renderer's
    std::vector<std::pair<std::uint32_t, std::uint8_t>> terrainKinds() { return std::exchange(kindsChanged_, {}); }
    // A node's items' terrain kind, as terrainKinds gives it.
    std::uint8_t terrainKind(TerrainNodeId id) const;

    // Marks out again if the viewpoint moved, or kRefineWait after a plan
    // that left refinement for later (`now`, seconds; none given, as tests
    // do: at the next update), then builds within `budgetMs` (the 3D within
    // `budget3DMs` of it too); returns the uploads this made.
    std::vector<Upload> update(const WorldPos& viewpoint, double budgetMs = std::numeric_limits<double>::infinity(),
                               double budget3DMs = std::numeric_limits<double>::infinity(),
                               std::optional<double> now = std::nullopt);
    // Which items' drawn state changed, given what is installed (the
    // renderer keeps each item's state); and, if asked, the nodes drawn.
    // (v0.2.16 step b3: kept, not worked out each frame. Only the items in
    // flight, with a version the renderer hasn't installed, are checked;
    // the draw state is worked out again only after an event that changes
    // it: an install, an item made or retired, a plan, a build or release
    // that changed the trees, the developer features, or the viewpoint
    // crossing the 2D's lowest top. Each node's installed and drawn go
    // back to the tree: Terrain::reportDraw.)
    using Installed = std::function<std::uint64_t(std::uint32_t item)>;
    // Whether each tree is drawn (the dev features "no 2D" and "no 3D"):
    // only what reaches the renderer changes; the trees, their reports and
    // what is made go on as if both were (the 3D hidden covers nothing, so
    // the 2D is drawn whole).
    void setShown(bool twoD, bool threeD) {
        if (twoD != shown2D_ || threeD != shown3D_) drawDirty_ = true;
        shown2D_ = twoD;
        shown3D_ = threeD;
    }
    std::vector<std::pair<std::uint32_t, bool>> drawFlags(const Installed& installed, std::vector<TerrainNodeId>* drawnNodes = nullptr);
    // The draw pass's published batch (attic/surveyor-overhaul.md stage
    // 5c): after the turn's uploads are staged, given what is installed, the
    // items whose drawn state changed (drawFlags), then the items' chunk
    // flags and terrain kinds where they changed (chunkFlags, terrainKinds).
    // The GPU side applies it as given and reports back by item (`installed`).
    struct DrawDelta {
        std::vector<std::pair<std::uint32_t, bool>> drawn;
        std::vector<std::pair<std::uint32_t, std::uint8_t>> chunkFlags, kinds;
    };
    DrawDelta drawPass(const Installed& installed, std::vector<TerrainNodeId>* drawnNodes = nullptr) {
        DrawDelta d;
        d.drawn = drawFlags(installed, drawnNodes);
        d.chunkFlags = chunkFlags();
        d.kinds = terrainKinds();
        return d;
    }
    // The draw state worked out in full, every item (tests: the kept state
    // must always equal it).
    std::vector<std::pair<std::uint32_t, bool>> drawFlagsFull(const Installed& installed,
                                                              std::vector<TerrainNodeId>* drawnNodes = nullptr) const;

    const Stats& stats() const { return stats_; }
    void setFixedRequestMs(std::optional<double> ms) { surveyor_.setFixedRequestMs(ms); }  // --fixed-clock (TerrainBuilder::setFixedRequestMs)
    // TerrainBuilder::takeMadeWaits, for the telemetry.
    std::vector<std::uint64_t> takeMadeWaits() { return surveyor_.takeMadeWaits(); }
    const Surveyor& surveyor() const { return surveyor_; }
    // Digests of the terrain (versions.md v0.2.21 g): the trees'
    // (Terrain::treesDigest) and the meshes' (each live node's meshes as
    // installed, in box order; needs setDigesting before anything is made).
    void setDigesting(bool on) { digesting_ = on; }
    std::uint64_t treesDigest() const { return terrain_.treesDigest(); }
    std::uint64_t meshDigest() const;
    // A node's meshes' digest, with digesting on (none: off, or no meshes).
    std::optional<std::uint64_t> meshDigestOf(TerrainNodeId id) const {
        const auto it = meshHashes_.find(id);
        if (it == meshHashes_.end() || meshless_.count(id)) return std::nullopt;
        return it->second;
    }
    // The draw's part of checking one tree in depth (v0.2.23 a): every
    // sub-cube mesh it holds (installed or held) within its node's box; no
    // items on a node of air.
    void checkMeshes(WorldReport& report) const;
    // Makes one drawable leaf now, with no budget, and returns the meshes
    // made (tests and timing tools; TerrainBuilder::makeLeaf).
    std::vector<Upload> makeLeaf(TerrainNodeId leaf) {
        stats_ = {};
        (void)surveyor_.makeLeaf(leaf, stats_.build);
        return std::exchange(made_, {});
    }
    // New rules (the rung radii, v0.2.14): marked out again at the next
    // update, as a move does.
    void setRules(const SurveyorRules& rules) {
        surveyor_.setRules(rules);
        surveyor_.replanSoon();
    }
    const Terrain& terrain() const { return terrain_; }
    // Where to stand at (x, y): the surface (TerrainSource::heightAt, all of
    // `landmass`'s octaves), or the sea's top over water. It and groundAlong
    // read nothing of the trees or the draw, only the Cartographer's
    // estimate (thread-safe, as workers' generation is), so the frame thread
    // asks them while the Surveyor's turn runs elsewhere (v0.2.32 c).
    double standingHeight(double x, double y) {
        return std::max(surveyor_.heightAt(x, y), cartographer::terra::kSeaLevel);
    }
    // Where a ray from `from` along `dir` first meets that standing surface
    // (the ground, or the sea's top), within the view radius (2¹⁷
    // across): J, to go where the crosshairs are.
    // Marched in steps of a quarter of the ray's height above the surface
    // (at least 2 units and 0.2% of the distance), then bisected; nothing
    // from at or below the surface, or a ray that leaves the view.
    // The surface is TerrainSource::heightAt's, so it stands in for the drawn
    // meshes (the 3D is not tested).
    std::optional<WorldPos> groundAlong(const WorldPos& from, const glm::dvec3& dir);
    // Nothing left to build for the last plan.
    bool settled() const { return surveyor_.settled(); }
    // For tests: a live node's render items, and each item's latest version.
    std::vector<std::uint32_t> itemsOf(TerrainNodeId id) const {
        const auto it = items_.find(id);
        return it == items_.end() ? std::vector<std::uint32_t>{} : it->second;
    }
    std::uint64_t latestVersion(std::uint32_t item) const {
        const auto it = versions_.find(item);
        return it == versions_.end() ? 0 : it->second;
    }

    // A 3D node's sub-cubes (design/terrain-states.md, "Sub-cubes";
    // sub_cubes.h): per octant, its fine and coarse meshes (held: the one
    // installed went to the renderer too), which its item holds (none,
    // coarse, fine: steps 5 and 5b), its item, its fine quads, when a seen
    // sample last landed on it (seconds), its timeout (0: the rules' first),
    // when its timeout last coarsened it (none: negative), and whether the
    // fine reach locks it coarse. A uniform Brick's node (a water box) has
    // none: one item.
    // Probe (octree step 6e): a small box in place of a mesh, until a seen sample
    // lands on the item, when its coarse mesh installs.
    enum class SubMesh : std::uint8_t { None, Coarse, Fine, Probe };
    struct SubCube {
        WorldMesh fine, coarse;
        SubMesh mesh = SubMesh::None;
        std::uint32_t item = 0;
        int quads = 0;
        double seenAt = -std::numeric_limits<double>::infinity();
        double timeout = 0.0;
        double coarsenedAt = -1.0;
        bool locked = false;
        // (Octree, unified nodes stage 3b) While held (an upgrade done, its
        // octant node unmade): the probe standing for the octant node's own
        // data, an item of its own (0 none), and whether a sample landed on it.
        std::uint32_t probeItem = 0;
        bool probeSeen = false;
    };
    using SubCubes = std::array<SubCube, sub_cubes::kOctants>;
    // A node's 8 sub-cubes as the view holds them (their state is keyed by the
    // octant nodes, Terrain::octantsOf): read-only, by octant index. Empty
    // (false) if the node has none.
    class SubCubeSet {
    public:
        SubCubeSet() = default;
        explicit operator bool() const { return p_[0] != nullptr; }
        const SubCubeSet* operator->() const { return this; }
        SubCubeSet operator*() const { return *this; }
        const SubCube& at(std::size_t o) const { return *p_.at(o); }
        const SubCube& operator[](std::size_t o) const { return *p_[o]; }
        class Iterator {
        public:
            const SubCube& operator*() const { return **at_; }
            Iterator& operator++() { return ++at_, *this; }
            bool operator!=(const Iterator& o) const { return at_ != o.at_; }

        private:
            friend class SubCubeSet;
            explicit Iterator(const SubCube* const* at) : at_(at) {}
            const SubCube* const* at_;
        };
        Iterator begin() const { return Iterator(p_.data()); }
        Iterator end() const { return Iterator(p_.data() + p_.size()); }

    private:
        friend class SurveyorDraw;
        std::array<const SubCube*, sub_cubes::kOctants> p_{};
    };
    SubCubeSet subCubes(TerrainNodeId id) const {
        SubCubeSet set;
        if (terrain_.node(id).box.kind != cartographer::NodeKind::Cube) return set;  // any node may be asked: a column node has none
        const CubeId cube = terrain_.cube(id);
        const auto octants = terrain_.cubes().octantsIfAny(cube);
        if (!octants || subCubeNodes_.count(cube) == 0) return set;
        for (std::size_t k = 0; k < sub_cubes::kOctants; ++k) set.p_[k] = &subCubes_.at((*octants)[k]);
        return set;
    }
    // The frame's signals, as messages (attic/surveyor-overhaul.md stage
    // 5b): queued, and handled in order at the start of the next update,
    // the Surveyor's turn, before anything else in it. A read-back's seen
    // samples (noteSamples, then requestFromSamples, at the `now` given);
    // the background sweep from a camera (Surveyor::sweep).
    struct SeenBatch {
        WorldPos camera;
        glm::mat4 invViewProj{1.0f};
        std::uint32_t width = 0, height = 0;
        std::vector<seen::Sample> samples;
        double now = 0.0;
    };
    void seen(SeenBatch batch) { inbox_.emplace_back(std::move(batch)); }
    void sweepFrom(const WorldPos& camera, double now) { inbox_.emplace_back(SweepFrom{camera, now}); }
    // What the last update handled of them (telemetry): a read-back's
    // samples, a sweep.
    bool samplesHandled() const { return samplesHandled_; }
    bool swept() const { return swept_; }
    // Pieces of the turn, for tests that drive one mechanism alone:
    // The seen samples of a read-back (seen_samples.h; octree plan steps 2, 4
    // and 5), at `now` (seconds): a sample on a sub-cube's item marks it seen
    // (its octant node, Terrain::reportSeen); a sample on a probe requests the
    // node it stands for (Why::Probe). Then every sub-cube's mesh is
    // brought to what it wants (step 5b: refreshSubCubes).
    void noteSamples(const std::vector<seen::Sample>& samples, double now);
    // The 3D the seen samples ask for (octree step 6a), the frame's
    // samples drawn from `camera` with `invViewProj` (clip → camera-relative)
    // at width × height pixels, as of `now`: each sample a world point (its
    // pixel's ray, its distance). One on the 2D in the reach requests the
    // node containing its point (Why::Sample2D); one on the 3D walks its ray
    // from the camera to just before its point (Terrain::firstAlong) and
    // requests the first unmade cell (Why::Sample3D: a 2D hill hidden by the
    // stencil in front of drawn 3D; with nothing to tell unmade air from
    // ground, air in front may be made first: a slow fix
    // for now), at most kSampleWalks a call, rotating. No sample carries a
    // guarantee; the stream does.
    void requestFromSamples(const WorldPos& camera, const glm::mat4& invViewProj, std::uint32_t width, std::uint32_t height,
                            const std::vector<seen::Sample>& samples, double now);
    static constexpr int kSampleWalks = 16;  // placeholder

    struct SampleStats {
        int twoD = 0, threeD = 0;  // samples seen on each, last call
        int walks = 0;             // 3D samples' walks
        int found2D = 0, found3D = 0;  // requests that took
        double milliseconds = 0;
    };
    const SampleStats& sampleStats() const { return sampleStats_; }
    // The sub-cubes' and probes' counts (telemetry): sub-cubes drawn coarse
    // and fine, and of them locked coarse by the fine reach; probes
    // standing; and since the start, switches to fine, coarsenings by
    // timeout, timeouts doubled, and probes seen; the bytes of quads the
    // view holds for sub-cubes (both meshes of each, and held nodes').
    struct SubCubeStats {
        int coarse = 0, fine = 0, locked = 0, probes = 0, subProbes = 0, held = 0;
        long switches = 0, coarsened = 0, backoffs = 0, probesSeen = 0;
        std::size_t bytes = 0;
    };
    SubCubeStats subCubeStats() const;

    // The terrain's memory, by tree and node size (v0.2.18 c; the F1 terrain
    // tab), worked out by walking what the view and the tree hold, when
    // asked. Per row: live nodes (octant nodes counted at their own size),
    // their records' bytes and their occupancy grids'; the CPU bytes of the
    // sub-cube meshes the view holds, fine and coarse, under the cube node
    // they draw (held nodes' too); the mesh pool's bytes for the node's render
    // items (`itemBytes`, Renderer::itemBytes) and the probes standing for it,
    // with their VRAM. Then the tree's slabs (every slot, live or free) and
    // the Cartographer's key cache.
    struct MemoryRow {
        cartographer::NodeKind kind = cartographer::NodeKind::Column;
        int log2Size = 0;
        int nodes = 0, probes = 0;
        std::size_t recordBytes = 0, occupancyBytes = 0, fineBytes = 0, coarseBytes = 0;
        std::uint64_t vram = 0;
    };
    struct Memory {
        std::vector<MemoryRow> rows;  // column nodes, then cube nodes, each by size, largest first
        std::size_t slabBytes = 0;
        std::size_t keyRegions = 0, keyBytes = 0;
    };
    Memory memory(const std::function<std::uint64_t(std::uint32_t item)>& itemBytes) const;
    // Holes (attic/surveyor-overhaul.md stage 1; invariant 19,
    // design/terrain-states.md): wanted draw leaves within the 3D's reach,
    // exposed (some neighbour across a face, anywhere on it, lets the viewer
    // see into them: made and not solid, or known empty), with nothing
    // covering them (not drawn, no
    // drawn ancestor, no installed probe, not known to have nothing to
    // draw). Counted at each drawFlags while counting is on (it walks every
    // leaf, as the probe mark does): now, by stratum (Terrain::stratumOf:
    // underground, surface, sky) and at Full detail (the chunk rung); and
    // since counting began, the largest count (in all and by stratum), the
    // sum over updates (leaf-updates, by stratum), the updates with any,
    // and the last one.
    struct Coverage {
        static constexpr std::size_t kStrata = 3;  // Terrain::Stratum's values
        int uncovered = 0, full = 0;
        std::array<int, kStrata> byStratum{};
        int max = 0;
        std::array<int, kStrata> maxByStratum{};
        long leafUpdates = 0, updatesWith = 0;
        std::array<long, kStrata> leafUpdatesByStratum{};
        std::uint64_t lastUpdate = 0;  // the update count at the last with any (0: none yet)
    };
    void setCountingUncovered(bool on) { countUncovered_ = on; }
    const Coverage& coverage() const { return coverage_; }

    // The Surveyor's turn as a batch (versions.md v0.2.32 a): the frame
    // thread and the turn talk only through a Mail and its Output, so the
    // turn can later move off the frame thread. Once a frame the frame thread
    // posts the viewpoint, the time, the renderer's installs since the last
    // mail, the last frame's signals and its settings; the turn handles them
    // in the order the frame used to (new rules, the signals, the update,
    // then the draw pass on what is installed) and returns everything the
    // frame applies or records, whole. The pieces (update, drawPass, seen,
    // sweepFrom) stay for tests that drive one mechanism alone.
    struct Mail {
        WorldPos viewpoint{};
        double budgetMs = std::numeric_limits<double>::infinity();
        double budget3DMs = std::numeric_limits<double>::infinity();
        std::optional<double> now;
        // What the renderer installed since the last mail (Renderer::takeInstalls).
        std::vector<std::pair<std::uint32_t, std::uint64_t>> installs;
        std::optional<SurveyorRules> rules;  // new rules (the tuning tab), applied first
        // The last frame's signals: a read-back's samples, then the sweep's camera.
        std::optional<SeenBatch> seen;
        std::optional<std::pair<WorldPos, double>> sweep;
        bool shown2D = true, shown3D = true;  // setShown, before the draw pass
        bool draw = true;                     // the draw pass after the update (none at startup)
        bool drawnNodes = false;              // the nodes drawn, wanted back (the nodes view)
        bool validate = false;                // Surveyor::validate after the draw pass
        long frame = 0;                       // the frame that posted it (the latest merged): the turn's lag
        // A later mail merged into this one, as mail waiting for a turn is
        // (v0.2.32 b): the later's viewpoint, time, budgets and settings;
        // the installs of both, in order; its rules and signals where it has
        // them (a read-back and a sweep are a stream: the latest stands for
        // those it replaces); validation if either asked.
        void merge(Mail&& later);
    };
    // What the frame records of a turn: what the update left (its stats, the
    // signals handled, the made waits, the results awaiting install, whether
    // settled), then what the draw pass left (whether settled, the wanted
    // set, made-by, sub-cubes, coverage, the goal source's counts, what
    // validation found).
    struct Report {
        Stats stats;
        double updateMs = 0;  // the update's time (of the turn's)
        double turnMs = 0;    // the whole turn's, where it ran (the frame's wait less it: the hand-over)
        long mailFrame = 0;   // the frame that posted its mail (Mail::frame)
        bool samplesHandled = false, swept = false;
        SampleStats samples;
        Surveyor::SweepStats sweep;
        std::vector<std::uint64_t> madeWaits;
        std::size_t awaitingInstall = 0;
        bool settledAfterUpdate = false, settled = false;
        std::size_t requestCount = 0;
        std::array<int, kWhyCount> madeBy{};
        SubCubeStats subCubes;
        std::optional<Coverage> coverage;  // counting uncovered only
        std::array<std::size_t, 5> goalsByState{};  // GoalSource::count by GoalState
        std::size_t goalsRunnable = 0;
        GoalSource::Totals goalTotals;
        std::optional<std::vector<std::string>> broken;  // with `validate`
        double validateMs = 0;
    };
    struct Output {
        std::vector<Upload> uploads;  // to stage, in order, before the delta is applied
        DrawDelta delta;
        std::vector<TerrainNodeId> drawnNodes;  // with `drawnNodes`
        Report report;
    };
    Output turn(Mail mail);
    // A probe's item for an unmade child (none: nullopt).
    std::optional<std::uint32_t> probeOf(TerrainNodeId child) const {
        const std::optional<CubeId> cube = asCube(child);
        if (!cube) return std::nullopt;
        if (const auto it = frontierProbes_.find(*cube); it != frontierProbes_.end()) return it->second.item;
        if (const auto h = held_.find(*cube); h != held_.end() && h->second.probeItem != 0) return h->second.probeItem;
        return std::nullopt;
    }
    // Whether the view holds a node's sub-cube meshes off the GPU.
    bool holds(TerrainNodeId id) const {
        const std::optional<CubeId> cube = asCube(id);
        return cube && heldNodes_.count(*cube) != 0;
    }
    // The view's invariants (design/terrain-states.md, 14 and 15's second
    // half): what is broken, a line each. Tests and dev views call it.
    std::vector<std::string> validate() const;
    // The items the view owns: each node's, and the probes'. Any other item's
    // latest upload is an empty mesh (tests: retiring an item reaches the
    // renderer).
    std::set<std::uint32_t> liveItems() const {
        std::set<std::uint32_t> out;
        for (const auto& [item, node] : itemNode_) out.insert(item);
        for (const auto& [item, node] : probeChild_) out.insert(item);
        return out;
    }

private:
    using Column = std::pair<std::int64_t, std::int64_t>;
    std::uint32_t takeItem();
    // The install half of meshing a node (versions.md v0.2.21 c): its items,
    // fine, coarse or probes, held and seen; the pure half is meshTerrainNode.
    // Mesh digests (versions.md v0.2.21 g; a check on demand, never in play):
    // with digesting on, each node's meshes are hashed as they're installed
    // (a 3D node's fine and coarse sub-cubes, a column node's slabs), kept by
    // node and dropped with it.
    std::map<TerrainNodeId, std::uint64_t> meshHashes_;
    // Those installed with no meshes (not a draw node when made): hashed for
    // the digest as before, but no mesh digest of their own in the world's
    // record, as a node made without a Brick has none (another run may make
    // the same box as a draw node; tools/compare_worlds.py compares parts
    // both have).
    std::set<TerrainNodeId> meshless_;
    bool digesting_ = false;
    void installNodeMeshes(TerrainNodeId id, const cartographer::NodeBox& box, NodeMeshes&& m);
    void retire(std::uint32_t item);
    // Water boxes (TerrainNode::waterBox) meshed where the tree has them,
    // and released where it no longer does (after a plan or a build).
    void syncWaterBoxes();
    void addItems(TerrainNodeId id, std::vector<WorldMesh>& meshes);
    // A node's sub-cubes installed: an item each of `meshes`, which[k] the
    // octant of meshes[k], and the node in its chunk column.
    void installSubCubes(CubeId id, SubCubes&& sc, std::vector<WorldMesh>& meshes, const std::vector<int>& which);
    // A node's items retired and the node out of its chunk column; false if it
    // had none.
    bool dropItems(TerrainNodeId id);
    // A node's sub-cubes, moved out of one of the two maps (leaving none), put
    // in one, or dropped; by octant node, in index order.
    // Keyed by cube node (typed: only cube nodes have sub-cubes).
    using CubeMap = std::map<CubeId, SubCube>;
    SubCubes takeCubes(CubeMap& map, std::set<CubeId>& nodes, CubeId node);
    void putCubes(CubeMap& map, std::set<CubeId>& nodes, CubeId node, SubCubes&& cubes);
    void eraseCubes(CubeMap& map, std::set<CubeId>& nodes, CubeId node);
    // A sub-cube item's octant node, or none: the sub-cube whose item it is.
    CubeId octantOfItem(std::uint32_t item) const;
    // A node as a cube node, if it is one (the view is asked about any node).
    std::optional<CubeId> asCube(TerrainNodeId id) const {
        if (terrain_.node(id).box.kind != cartographer::NodeKind::Cube) return std::nullopt;
        return terrain_.cube(id);
    }

    const BlockRegistry& registry_;
    StateTable& states_;
    WorldgenTranslation translation_;
    Surveyor& surveyor_;
    const Terrain& terrain_;  // the Surveyor's trees, read only (stage 3c: changes go through the Surveyor)
    std::uint32_t nextItem_;
    // Retired item ids, oldest first, each with the update it was retired
    // in: reused only kItemReuseUpdates later, past the seen samples' lag
    // (two or more frames), so a late sample names its item's owner or an
    // id no node holds, never a new owner (versions.md v0.2.21 e: the GPU
    // writes the bare id, so the wait stands in for a generation).
    static constexpr std::uint64_t kItemReuseUpdates = 8;
    std::deque<std::pair<std::uint32_t, std::uint64_t>> freeItems_;
    std::uint64_t updates_ = 0;
    bool countUncovered_ = false;
    Coverage coverage_;
    void countUncovered(const Installed& installed);
    std::map<std::uint32_t, std::uint64_t> versions_;  // each item's latest version
    std::map<TerrainNodeId, std::vector<std::uint32_t>> items_;  // a live node's render items
    std::map<Column, std::set<TerrainNodeId>> chunks_;  // chunks with items, by chunk column
    std::vector<Upload> made_;  // handed out by the next update (or makeLeaf), retirements since the last included
    // The sub-cubes' state, keyed by octant node (Terrain::octantsOf), with the
    // nodes that have some, in order (unified nodes stage 1).
    CubeMap subCubes_;
    std::set<CubeId> subCubeNodes_;
    std::map<std::uint32_t, TerrainNodeId> itemNode_;   // each live item's node
    // (Octree step 5) uploads made outside update (switches to fine,
    // probes), handed out by the next; each item's first version (a node is
    // ready once each item has a mesh installed, so a switch never hides
    // it); sub-cube meshes held off the GPU (an upgrade's parent, for
    // retreating); the probes by the child they stand for.
    std::vector<Upload> pending_;
    std::map<std::uint32_t, std::uint64_t> firstVersion_;
    CubeMap held_;  // the same, held off the GPU, for retreat
    std::set<CubeId> heldNodes_;
    // A frontier probe (TreeIndex::OwesProbe, probeOwed): over a leaf's
    // whole box, for a node no held mesh stands for. An upgrade's probe is a held
    // sub-cube's probeItem; a made node's, a sub-cube's Probe state.
    struct Probe {
        std::uint32_t item;
        CubeId parent;
        bool seen = false;
    };
    std::map<CubeId, Probe> frontierProbes_;
    std::map<std::uint32_t, CubeId> probeChild_;  // a probe's item (frontier or held), the node it stands for
    long switches_ = 0, coarsened_ = 0, backoffs_ = 0, probesSeen_ = 0;
    SampleStats sampleStats_;
    std::size_t sampleRotate_ = 0;
    // (Octree step 5b) each sub-cube's mesh brought to what it wants at
    // `now`: fine while seen within its timeout and within the fine reach
    // (an always fine node's regardless; never coarse where the coarse mesh
    // is empty), else coarse; each switch a new version of the same item.
    void refreshSubCubes(double now);
    void dropUnseenFine();
    // The Surveyor's step and build call these directly (stage 5a: the
    // draw is the Surveyor's own part, no longer an output interface):
    // planned (between the plan and the build: the fine meshes the plan no
    // longer keeps fine dropped); what meshing reads (copied into each
    // request as it is made); a node's meshes to install; held meshes
    // installed again; a node evicted (before its id is free for reuse).
    friend class Surveyor;
    friend class TerrainBuilder;
    friend struct SurveyorTestAccess;  // tests: a plan alone, as the step tells the draw
    void planned() { dropUnseenFine(); }
    NodeMeshInputs meshInputs() const;
    void installMeshes(TerrainNodeId id, const cartographer::NodeData& d, NodeMeshes&& m) { installNodeMeshes(id, d.box(), std::move(m)); }
    bool reinstall(TerrainNodeId id);
    void evicted(TerrainNodeId id);
    // A sub-cube's distance from the viewpoint, by its centre, and the fine
    // reach of its node's band.
    double subCubeDistance(const TerrainNode& n, int octant) const;
    double fineReach(const TerrainNode& n) const;
    void switchMesh(SubCube& c, SubMesh to);
    StateId probeState_{};
    // A probe's mesh: a box over the parent's fine mesh bounds in the octant,
    // in its cells.
    WorldMesh probeMesh(TerrainNodeId parent, const SubCube& c) const;
    // Probes for an upgrade done: each unmade child whose octant had quads.
    void addProbes(TerrainNodeId parent);
    // The frontier probes (octree step 6e; stage 2e): a probe for every leaf
    // that owes one (probeOwed), dropped where an unmade one no longer does.
    void syncFrontierProbes();
    // Whether a leaf owes a frontier probe: the trees' index
    // (TreeIndex::OwesProbe), within the 3D's reach, nothing drawn over it.
    bool probeOwed(TerrainNodeId id) const;
    static WorldMesh boxMesh(const cartographer::NodeBox& b, const int lo[3], const int hi[3], StateId state, const StateTable& states);
    void retireProbe(CubeId child);  // its frontier probe or its held octant's
    void retireHeldProbe(CubeId octant);
    // Probes whose child is drawn, gone or empty: retired.
    void sweepProbes(const Installed& installed);
    struct SweepFrom {
        WorldPos camera;
        double now;
    };
    std::vector<std::variant<SeenBatch, SweepFrom>> inbox_;
    // What the renderer has installed, by item, as the mails reported it
    // (turn's draw pass reads it in place of asking the renderer).
    std::vector<std::uint64_t> installed_;
    bool samplesHandled_ = false, swept_ = false;
    void handleInbox();
    Stats stats_;
    bool below2D_ = false;  // the last viewpoint is below lowest2DTop
    WorldPos viewpoint_{};  // the last update's
    bool shown2D_ = true, shown3D_ = true;
    // chunkFlags / terrainKinds.
    bool chunkFlagsDirty_ = true;    // the tree or the items changed since chunkFlags
    std::vector<std::pair<std::uint32_t, std::uint8_t>> kindsChanged_;  // terrainKinds' (octree step 6a)
    // The kept draw state (step b3).
    struct NodeDraw {
        bool installed = false, drawn = false;
    };
    // `drop`: split nodes whose children now cover them, their meshes to go
    // (none asked: nothing is changed, as drawFlagsFull).
    std::vector<std::pair<std::uint32_t, bool>> computeDrawFlags(const Installed& installed,
                                                                 std::map<TerrainNodeId, NodeDraw>* nodes,
                                                                 std::vector<TerrainNodeId>* drop) const;
    std::set<std::uint32_t> inFlight_;            // items with a version not yet installed
    std::map<std::uint32_t, bool> drawnItems_;    // each item's drawn state as last given
    std::vector<TerrainNodeId> drawnNodes_;       // the nodes drawn, as last worked out
    std::set<TerrainNodeId> reported_;            // nodes last reported installed or drawn
    bool drawDirty_ = true;
};
