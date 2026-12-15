#pragma once
// Frame loop. Each frame builds the pass graph — G-buffer, lighting (PBR:
// ambient + directional + 16 point lights, plus emission from the material
// table, into HDR), the two moment-based OIT passes over the translucent mesh
// (absorbance, then shading), present (translucency composite + AgX), optional debug lines (the wireframe and
// light-gizmo features, and whatever lines the caller passes), then the dev UI —
// and lets the render graph derive all synchronization and per-pass GPU
// timing.
//
// Meshes arrive as render items (submitMesh: the chunk world's and the
// terrain's): packed quads (packed_quad.h) which the vertex shaders pull
// through buffer device addresses, each quad's payload (texture layer,
// material, texture info) from the appearance table, uploaded from the state
// table. A newer version of an item replaces the old one; the old buffers
// live until no frame in flight can use them.

#include <array>
#include <memory>
#include <optional>
#include <utility>
#include <string>
#include <vector>

#include <glm/vec4.hpp>

#include "camera.h"
#include "dev_ui.h"
#include "gap_picks.h"
#include "gbuffer.h"
#include "gpu_buffer.h"
#include "release_queue.h"
#include "haze_settings.h"
#include "mesh_pool.h"
#include "staging.h"
#include "telemetry.h"
#include "scene.h"
#include "texture.h"
#include "vk_context.h"
#include "world_query.h"

// Full-screen buffer views (F2 cycles forward, Shift+F2 back).
// Variant: each opaque face's variant-set tile index as a colour (grey for
// faces without a set); the G-buffer pass writes it in place of albedo.
enum class DebugView : int { Lit = 1, Albedo = 2, Normal = 3, Depth = 4, RoughMetal = 5, Material = 6, Variant = 7 };
inline constexpr int kDebugViewCount = 7;
const char* debugViewName(DebugView v);

// Tunables exposed in the F3 tuning screen's lighting tab.
struct LightingSettings {
    float exposureEv = 0.0f;  // AgX input = HDR × 2^EV
    // Directional irradiance E (a white Lambert face facing the sun shows
    // exactly E) and the ambient level: chosen by eye with the AgX tonemap at
    // 0 EV (v0.1.4); placeholders until sky and shadows (render/shadows).
    float sun = 0.25f;
    float ambient = 0.04f;
    float pointScale = 1.0f;  // multiplies every point light's intensity
    // Coarse blocks' lighting normal blended from each face's axis toward
    // the slope's (v0.2.15 step d2), from none at the start distance to
    // the slope's at the end (units; placeholders, tuned by eye).
    float slopeStart = 256.0f;
    float slopeEnd = 1024.0f;
};

// Moment-based OIT (render/transparency), tunable in the F3 tuning screen's translucency tab.
struct OitSettings {
    // Bias toward a safe moment vector. 5e-4, not the paper's single-precision
    // value: boundary-integral moments are sums of large ±σ·F_k(r) terms that
    // cancel, so they carry more rounding than the paper's direct sums, and a
    // smaller bias lets summation order flip the reconstruction's root-vs-depth
    // tests (measured: 5e-7 → up to 4/255 between face orders; 5e-4 → 0).
    float momentBias = 5e-4f;
    float overestimation = 0.25f;  // β: interpolation toward the upper bound (the paper's value)
    int view = 0;                  // the translucency view: 0 off, 1 total absorbance, 2 moments b1 b2, 3 moments b3 b4
    bool glassFrames = true;       // connected-glass frames on absorbing translucent faces
};

struct FrameOptions {
    DebugView view = DebugView::Lit;
    OitSettings oit;
    HazeSettings haze;
    bool wireframe = false;    // the wireframe feature: outlines of every face of the world mesh
    bool lightGizmos = false;  // the light-gizmo feature: light positions and radius spheres
    bool heatmap = false;      // the heatmap feature: per-pixel light-count tint
    bool gaps = false;         // the gaps feature: gap candidates in magenta (v0.2.13 step b)
    float gapSlope = 0.0f;     // a candidate's ray drops more than this per unit across (TerrainView::gapSlope)
    LightingSettings light;
    bool variants = true;  // false: random/matched faces show tile 0, skipping the per-fragment hash (timing A/B)
    bool cull = true;      // false: no view-frustum culling (the A/B and the capture comparison, v0.2.13 step a)
};

// A preview ghost (input/preview-mode): a cell the main hand's planned edit
// would fill or change, drawn on the translucency path with the block's own
// face textures as faint emission (no glass frames), so its type and
// orientation read exactly as they'll be placed.
struct GhostCell {
    CellPos cell;
    StateId state;
};

// A caller-supplied overlay line in authoritative f64 coordinates (rebased
// here like everything else), depth-tested against the scene.
struct DebugLine {
    WorldPos a, b;
    glm::vec3 color{1.0f};
};

// A render item as the GPU reads it (v0.2.16 c1, c2): an entry of the
// resident item table, kept across frames and written only when the item
// changes (installed, moved, shown or hidden, sunk, signalled). The draw
// list's compute pass (shaders/draw_list.comp) makes each id's commands from
// it; the mesh pipelines take its first fields as per-instance vertex
// attributes (renderer_setup.cpp), each command's firstInstance its id. Its
// origin as an integer cell and the offset within it:
// the camera's cell is subtracted in integers on the GPU, so no f64 reaches
// it and no f32 holds a large coordinate.
struct GpuItem {
    glm::ivec4 cell{0};   // xyz: the origin's cell; w: the item's flags (gbuffer_body.glsl, bits 2-9)
    glm::vec4 frac{0.0f}; // xyz: the origin's offset within its cell; w: its cell size, units
    std::uint64_t address[6] = {0, 0, 0, 0, 0, 0};  // opaque, translucent, cutout quads; surface appearances, vertices, indices
    std::uint32_t counts[4] = {0, 0, 0, 0};         // opaque, translucent, cutout quads; surface indices
    std::uint32_t surfaceVertices = 0;
    std::uint32_t firstIndex = 0;           // the surface's indices in its pool buffer (16-bit units)
    std::int32_t surfaceVertexOffset = 0;   // its vertices in its pool buffer (vertices)
    std::uint32_t buffer = 0;               // its pool buffer
    std::uint32_t flags = 0;                // bit 0 drawable, bit 1 3D terrain, bit 2 2D terrain, bit 3 in the 3D's reach (setTerrainKind)
    std::uint32_t pad[3] = {0, 0, 0};
    // Its culling box, units from its origin (Renderer::cullBox; v0.2.16
    // c3, c4: the frustum and occlusion tests).
    glm::vec4 boxLo{0.0f}, boxHi{0.0f};
};
static_assert(sizeof(GpuItem) == 160, "shaders/item_table.glsl's and draw_items.glsl's layout");
// The camera's f64 position split once a frame: its cell, and its offset
// within it in f32.
struct CameraCell {
    glm::ivec4 cell{0};
    glm::vec4 frac{0.0f};
};
// A position split into its cell (w: `w`) and the offset within it (w: `fw`).
CameraCell splitIntoCell(const WorldPos& p, int w, float fw);
class Renderer {
public:
    // Capacity of the per-frame light buffer; the lighting pass loops over
    // all of them per pixel (REVIEW D1). Arbitrary; the test scene has 4.
    static constexpr std::uint32_t kMaxPointLights = 16;  // lighting.frag's kMaxLights (the heatmap's scale)

    // Uploads the registry's textures and materials; meshes come later
    // through submitMesh.
    Renderer(VkContext& ctx, const BlockRegistry& registry);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // Renders and presents one frame, ending the dev-UI frame begun with
    // devUi().beginFrame(). Recreates swapchain-sized resources when the
    // swapchain is out of date or `resized` was signalled.
    void drawFrame(const Camera& camera, const FrameOptions& options, const std::vector<PointLight>& lights,
                   const std::vector<DebugLine>& lines, const std::vector<GhostCell>& ghosts);
    void notifyResized() { resized_ = true; }
    // Pipeline statistics queries around the G-buffer passes' draw groups
    // (--count-fragments): render.fragments.*, fragments shaded per 1,000
    // screen pixels. A no-op without the device feature.
    void countFragments();
    // The visibility bits (v0.2.16 c4a; owner, 2026-12-11): an item is
    // visible if the draw list drew it and the depth pyramid's test found it
    // not occluded. Read back once that frame's fence has signalled, so a
    // frame or two late: visibilitySubmission() is the timeline value of the
    // frame they describe, 0 until the first is read back; itemVisible is a
    // fatal check before then. (Unused by the Terrain until b6's "faces air"
    // is replaced.)
    std::uint64_t visibilitySubmission() const { return visibleSubmission_; }
    bool itemVisible(std::uint32_t item) const;
    // The seen samples (gap_picks.h; octree plan step 2): the timeline value
    // of the latest frame in which a sample landed on the item (0: never),
    // a frame or two late, like the visibility bits.
    std::uint64_t itemLastSeen(std::uint32_t item) const { return item < lastSeen_.size() ? lastSeen_[item] : 0; }
    // Tests only (--inject-fault timeline-wait): waits for a value no
    // submission signals, which the wait's timeout turns into a fatal report.
    void waitForUnsignalledValue() { waitTimeline(submitted_ + 1); }
    // A producer's call (v0.2.6): stages the world mesh, `version` above any
    // submitted before, for a frame to copy into device-local memory and draw
    // from then on. Never waits and never calls Vulkan; false if staging is
    // short, in which case the caller keeps the mesh and tries again next
    // frame (the pool grows toward what was asked).
    bool submitMesh(const WorldMesh& mesh, std::uint64_t version, std::uint32_t item = 0);
    // Moves a render item's mesh to a newly allocated range on the GPU next
    // frame, within the upload budget (the mechanism; nothing calls it
    // automatically: tests and the soak do).
    void requestMove(std::uint32_t item) { moveRequests_.push_back(item); }
    // The mesh version installed for a render item (0: none yet).
    std::uint64_t installedVersion(std::uint32_t item) const { return item < items_.size() ? items_[item].version : 0; }
    // Whether a render item is drawn (v0.2.12: terrain nodes' ancestors stay
    // resident, undrawn). Items are drawn by default; this may be set before
    // the item's mesh is installed.
    void setDrawn(std::uint32_t item, bool drawn) {
        if (item >= hidden_.size()) hidden_.resize(item + 1, 0);
        const char h = drawn ? 0 : 1;
        if (hidden_[item] != h) markItem(item);
        hidden_[item] = h;
    }
    // A render item's boundary-face signal (versions.md v0.2.13 step d): bit 0
    // a 3D terrain chunk, bits 1–6 per face direction (orient::Face) that its
    // neighbour chunk is known, so its boundary faces there aren't picked.
    // 0 (the default): not a chunk.
    void setSignal(std::uint32_t item, std::uint8_t flags) {
        if (item >= signal_.size()) signal_.resize(item + 1, 0);
        if (signal_[item] != flags) markItem(item);
        signal_[item] = flags;
    }
    // A render item's terrain kind (octree step 6a; GpuItem::flags):
    // kTerrain2D for the 2D's items, drawn after the 3D in each G-buffer
    // pass and only where the 3D drew nothing (the stencil); with
    // kTerrainInReach too, the 2D within the 3D's reach, drawn in the
    // second pass only, so the occlusion pyramid holds none of it. 0, the
    // default: 3D (terrain or not).
    static constexpr std::uint8_t kTerrain2D = 1, kTerrainInReach = 2;
    void setTerrainKind(std::uint32_t item, std::uint8_t kind) {
        if (item >= kind_.size()) kind_.resize(item + 1, 0);
        if (kind_[item] != kind) markItem(item);
        kind_[item] = kind;
    }
    // The pool's health (walks the allocator's statistics: call rarely).
    MeshPool::Health poolHealth() const { return pool_->health(); }
    // Device-local heaps' usage and budget (VK_EXT_memory_budget), bytes;
    // {0, 0} without the extension.
    std::pair<std::uint64_t, std::uint64_t> deviceMemoryBudget() const;
    // The mesh path's statistics are registry metrics (telemetry.h, v0.2.7):
    // mesh.upload.*, mesh.staging.*, pool.fragmentation_refusals,
    // render.wait_us, render.install_us, and render.gpu.<pass>_us per timed
    // pass.
    // Where pool buffers live: device-local (the design), or host-visible
    // system memory (render.poolMemory "host": the placement A/B, v0.2.6);
    // and their size (0: the default; the soak uses small ones to fill the
    // pool). Before the first mesh only.
    void setPoolShape(bool host, std::uint64_t bufferBytes);
    // Tests only (--inject-fault): makes the mistake a built-in check guards
    // against, so the check is seen to fire.
    enum class Fault { None, OverBudget, OlderDescriptor, DeadRecord };
    void setFault(Fault f) { fault_ = f; }

    // Readbacks (headless checks). A request applies to the next frame that
    // is recorded; its result can be taken once that frame has completed
    // (within kFramesInFlight further drawFrame calls).
    struct Capture {
        std::uint32_t width = 0, height = 0;
        std::vector<std::uint8_t> rgb;  // the final image, rows top to bottom
    };
    void requestCapture() { wantCapture_ = true; }
    std::optional<Capture> takeCapture() { return std::exchange(capture_, std::nullopt); }
    void requestAbsorbanceProbe(glm::ivec2 pixel) { wantProbe_ = pixel; }
    std::optional<glm::vec4> takeAbsorbanceProbe() { return std::exchange(probe_, std::nullopt); }  // OIT B0 texel
    // The gap picks (gap_picks.h; versions.md v0.2.13 step c) of the latest
    // completed frame, with the camera they were drawn from (a newer
    // readback replaces one not taken).
    struct GapPicks {
        WorldPos camera;
        glm::mat4 invViewProj{1.0f};  // clip → camera-relative position, at that frame
        std::uint32_t width = 0, height = 0;
        std::vector<gap::Pick> picks;
        std::vector<gap::Sample> samples;  // the seen samples that frame (pixel set)
        std::uint64_t frame = 0;           // that frame's timeline value
    };
    std::optional<GapPicks> takeGapPicks() { return std::exchange(gapPicks_, std::nullopt); }
    vk::Extent2D extent() const { return ctx_.swapchain.extent; }

    DevUi& devUi() { return *devUi_; }
    // A block texture layer as a dev-UI image (hotbar icons; mip 0, drawn
    // with the nearest sampler).
    ImTextureID blockIcon(std::uint32_t layer);
    // Camera-relative view-projection at the current swapchain aspect.
    glm::mat4 viewProjection(const Camera& camera) const;

private:
    static constexpr std::size_t kFramesInFlight = 2;  // CPU records frame N+1 while the GPU runs N
    // Capacities (arbitrary, with room to spare): timestamp pairs per frame
    // (the graph has at most 12 passes), per-frame debug-line vertices
    // (overflow is cut), ghost cells (a 9×9 patch or a 5×5 shovel fits).
    static constexpr std::uint32_t kMaxTimedPasses = 16;
    static constexpr std::size_t kMaxLineVertices = 16384;
    static constexpr std::size_t kMaxGhostCells = 1024;

    // A render item in the render table (v0.2.6 step c): its mesh is one
    // pool range holding the opaque, translucent and cutout quads one after
    // another.
    struct RenderItem {
        PoolRange range;
        std::array<std::uint32_t, 6> counts{};  // MeshDescriptor::counts
        WorldPos origin;
        int cellLog2 = 0;               // its cells are 2^cellLog2 units
        MeshBounds bounds;              // its geometry's extent from its origin (meshBounds)
        std::uint64_t version = 0;      // content version installed
        std::uint64_t uploadValue = 0;  // the timeline value whose submission recorded its upload (or move)
    };
    // One drawable item this frame: its arrays' device addresses and counts.
    struct DrawRecord {
        std::array<std::uint64_t, 6> address{};  // each array's device address
        std::array<std::uint32_t, 6> counts{};
        std::uint32_t buffer = 0;      // its pool buffer
        std::uint64_t indexOffset = 0;  // a far surface's indices, bytes into its pool buffer
        WorldPos origin;
        int cellLog2 = 0;
        std::uint8_t signal = 0;  // setSignal's flags
    };
    static constexpr std::size_t kMaxRecords = 4096;  // the debug lines' list, per frame (a placeholder)
    // The resident item table and the draw list (v0.2.16 c2): render-item
    // ids up to kMaxItems; the command arrays, kMaxItems slots each, are
    // opaque, cutout and translucent quads, then far surfaces per pool
    // buffer (kMaxPoolBuffers, below).
    static constexpr std::size_t kMaxItems = 16384;      // a placeholder
    // GB3 holds the item id + 1 in 16 bits (gbuffer.h; octree plan step 2):
    // past this, the seen samples need a target of their own.
    static_assert(kMaxItems < (std::size_t{1} << 16), "item ids beyond GB3's 16 bits");
    static constexpr std::size_t kVisibilityBytes = kMaxItems / 8;  // a bit an item id
    // --gpu-report's fragment counts (overdraw, octree tuning): fragment
    // shader invocations per G-buffer pass and draw group (the 3D's opaque
    // and cutout quads, the 2D's, the far surfaces).
    static constexpr std::size_t kFragmentGroups = 5;
    static constexpr std::size_t kFragmentQueries = 2 * kFragmentGroups;

    struct Frame {
        vk::raii::CommandPool pool = nullptr;
        vk::raii::CommandBuffer cmd = nullptr;
        vk::raii::Semaphore imageAvailable = nullptr;
        std::uint64_t value = 0;  // the timeline value its last submission signals (0: never submitted)
        vk::raii::QueryPool timestamps = nullptr;  // 2 per pass; null without GPU timing
        std::vector<std::string> timedPasses;      // names of the passes last recorded here
        vk::raii::QueryPool fragments = nullptr;   // kFragmentQueries; null without --gpu-report or pipeline statistics
        std::uint32_t fragmentQueries = 0;         // a bit a query begun this frame
        std::uint32_t fragmentPixels = 0;          // the frame's extent, width times height
        std::unique_ptr<HostBuffer> lines;         // debug-line vertices, rewritten each frame
        std::unique_ptr<HostBuffer> lights;        // SSBO: point lights (camera-relative), rewritten each frame
        std::unique_ptr<HostBuffer> translucentFrame;  // UBO: the translucency passes' frame constants
        vk::raii::DescriptorSet lightSet = nullptr;
        // A readback recorded into this frame: copied out after its fence.
        std::unique_ptr<HostBuffer> captureBuffer, probeBuffer;
        std::unique_ptr<HostBuffer> ghostVertices, ghostIndices;  // rebuilt each frame from the preview
        std::unique_ptr<HostBuffer> itemChanges;  // the table's changed entries, staged for this frame's copy (record-buffer-not-shared)
        std::unique_ptr<HostBuffer> ghostItem;    // the preview ghosts' origin, an item of its own
        std::unique_ptr<HostBuffer> drawStats;    // draw_list.comp's counters, read back once the frame's fence signals
        bool drawStatsWritten = false;
        std::unique_ptr<HostBuffer> visibility;   // occlusion.comp's bits, one per item id, read back once the frame's fence signals
        bool visibilityWritten = false;
        std::unique_ptr<HostBuffer> cullFrame;    // the compute passes' view (CullFrame), rewritten each frame
        // The lighting pass's gap count and picks (gap_picks.h; v0.2.13 steps
        // b, c): read, then reset with the latest picks as `shown`, once the
        // slot's last frame has completed; and what its picks were drawn from.
        std::unique_ptr<HostBuffer> gaps;
        bool gapsWritten = false;
        WorldPos gapCamera;
        glm::mat4 gapInvViewProj{1.0f};
        std::uint32_t gapWidth = 0, gapHeight = 0;
        vk::Extent2D captureExtent{};
        vk::Format captureFormat = vk::Format::eUndefined;
    };

    void recreateSwapchainResources();
    void writeTargetDescriptors();
    void createPresentPipeline();
    void record(Frame& frame, std::uint32_t imageIndex, const Camera& camera, const FrameOptions& options,
                const std::vector<PointLight>& lights, const std::vector<DebugLine>& debugLines,
                const std::vector<GhostCell>& ghosts);
    std::uint32_t ghostMaterialId(BlockTypeId t) const { return static_cast<std::uint32_t>(1 + registry_.defs().size() + t); }
    void readTimestamps(Frame& frame);

    VkContext& ctx_;
    const BlockRegistry& registry_;
    HostBuffer materials_;  // SSBO: per material id (then one ghost material per type): PBR, emission, translucency
    TextureArray textures_;
    // The device mesh pool (v0.2.6 step c): pool buffers, their ranges, the
    // render table and this frame's record list.
    static constexpr std::uint64_t kPoolBufferBytes = 64ull << 20;  // a placeholder (the default)
    void makeMeshPool(std::uint64_t bufferBytes);
    static constexpr std::uint32_t kMaxPoolBuffers = 8;             // 512 MB (a placeholder)
    static constexpr std::size_t kCommandArrays = 5 + kMaxPoolBuffers;  // the draw list's (v0.2.16 c2; shaders/item_table.glsl)
    // The draw list's regions (item_table.glsl region()), kMaxItems slots
    // each: the G-buffer's quad arrays (0, 1, 3, 4) in distance bands, drawn
    // nearest first (octree tuning: the 3D's overdraw); the translucent array
    // and the surfaces' one region each. Never full: an item appends at most
    // one command to an array a pass.
    static constexpr std::size_t kDistanceBands = 16;
    static constexpr std::size_t kCommandRegions = 4 * kDistanceBands + 1 + kMaxPoolBuffers;
    static constexpr std::size_t region(std::size_t array, std::size_t band) {
        return array < 2 ? array * kDistanceBands + band
             : array == 2 ? 2 * kDistanceBands
             : array < 5 ? 2 * kDistanceBands + 1 + (array - 3) * kDistanceBands + band
                         : 4 * kDistanceBands + 1 + (array - 5);
    }
    static constexpr bool banded(std::size_t array) { return array != 2 && array < 5; }
    // The draw list's buffer of counters (item_table.glsl): draw_list.comp's
    // and occlusion.comp's stats, then each region's command count for each
    // G-buffer pass (the second's translucent region the translucent count),
    // the draws' count buffer.
    static constexpr std::size_t kDrawCountBase = 13;
    static constexpr std::size_t kDrawStats = kDrawCountBase + 2 * kCommandRegions;
    static_assert(kCommandArrays == 13 && kMaxPoolBuffers == 8 && kDrawCountBase == 13 && kDistanceBands == 16,
                  "item_table.glsl's kMaxPoolBuffers, kCountBase and kBands");
    static constexpr std::uint64_t kUploadBudget = 4ull << 20;      // copy bytes per frame (a placeholder)
    // A pool buffer: device-local, or (the A/B) host-visible.
    struct PoolBuffer {
        std::unique_ptr<DeviceBuffer> device;
        std::unique_ptr<HostBuffer> host;
        vk::Buffer get() const { return device ? device->get() : host->get(); }
        std::uint64_t address() const { return device ? device->address() : host->address(); }
        std::uint32_t memoryType() const { return device ? device->memoryType() : host->memoryType(); }
    };
    std::vector<PoolBuffer> poolBuffers_;
    bool poolInHost_ = false;
    Fault fault_ = Fault::None;
    struct Metrics {
        telemetry::CounterId installs, overBudget, fragmentationRefusals;
        telemetry::HistogramId latency, latencyFit;  // frames from a descriptor's arrival to its upload (fit: never held back)
        telemetry::HistogramId uploadBytes, waiting, stagingInUse;  // per frame: copy bytes, descriptors waiting, blocks not free
        telemetry::HistogramId waitUs, installUs;  // the frames-in-flight wait; installing and the record list
        telemetry::GaugeId recordsDrawn, recordsCulled;  // this frame's record list: items drawn, items culled
        telemetry::GaugeId occludedItems, occludedQuads, occludedSurfaceTriangles;  // what the occlusion test culled (c4)
        telemetry::GaugeId itemsSecondPass;  // drawn in the second G-buffer pass: newly visible (c4b)
        // What this frame draws, by kind (v0.2.16): items and quads of the 3D
        // terrain (setSignal's chunk bit), of other quad meshes (in a terrain
        // view, the 2D's block-spacing column nodes), and far surfaces' items,
        // triangles and vertices.
        telemetry::GaugeId items3D, quads3D, itemsOther, quadsOther, itemsSurface, surfaceTriangles, surfaceVertices;
        telemetry::HistogramId gapCandidatesFrame;  // gap candidates per frame (v0.2.14 step d: gaps while moving)
        // Fragments shaded per 1,000 screen pixels, by pass and draw group.
        std::array<telemetry::HistogramId, kFragmentQueries> fragments;
        telemetry::HistogramId gpuTotal, gpuBlur;  // every timed pass; the haze's blur passes, as one (render.gpu.blur_us)
        // The seen samples (octree plan step 2): items seen within the last
        // 60 frames; items first seen per read-back; frames from an item's
        // box test turning visible to its first sample.
        telemetry::GaugeId seenRecent;
        telemetry::HistogramId seenNew, seenDelay;
        telemetry::GaugeId gapCandidates, gapPicks;  // pixels; tiles with a pick               // pixels, as the lighting pass counted them (a frame slot ago)
        std::array<telemetry::GaugeId, kBlockStates> staging;  // blocks by state
        std::uint64_t fragmentationSeen = 0;
    } metrics_;
    GpuProfiler gpuProfiler_ = nullptr;  // Tracy's GPU zones (profiling builds)
    std::vector<std::pair<std::string, telemetry::HistogramId>> gpuPassMetrics_;  // by timed pass, registered on first sight
    telemetry::HistogramId gpuPassMetric(const std::string& pass);
    // The resident item table (v0.2.16 c2): on the GPU, and its CPU copy;
    // the ids changed since the last frame's upload; and, of the drawable
    // items, how many have each kind (opaque, translucent, cutout quads,
    // surfaces), so a pass with none of a kind skips its draw.
    std::unique_ptr<DeviceBuffer> itemTable_;
    std::uint64_t waited_ = 0;  // the highest timeline value waitTimeline saw complete
    std::unique_ptr<DeviceBuffer> drawCommands_;  // kCommandArrays × kMaxItems commands, appended by the draw list's passes
    std::vector<GpuItem> itemShadow_;
    std::vector<char> itemDirty_;
    std::vector<std::uint32_t> dirtyItems_;
    std::array<std::uint32_t, 4> kindCount_{};
    std::vector<vk::BufferCopy> tableCopies_;
    vk::raii::PipelineLayout drawListLayout_ = nullptr;
    vk::raii::Pipeline drawListPipeline_ = nullptr;
    // The depth pyramid's reduction, a set a level (v0.2.16 c4a: the level
    // below, or the depth, and the level written), and the occlusion test.
    vk::raii::DescriptorSetLayout hizLayout_ = nullptr;
    vk::raii::PipelineLayout hizPipelineLayout_ = nullptr;
    vk::raii::Pipeline hizPipeline_ = nullptr;
    vk::raii::DescriptorSetLayout occlusionLayout_ = nullptr;
    vk::raii::PipelineLayout occlusionPipelineLayout_ = nullptr;
    vk::raii::Pipeline occlusionPipeline_ = nullptr;
    // Each item's state across frames (v0.2.16 c4b; shaders/item_table.glsl
    // States): visible last frame, in the frustum, drawn first. Cleared once,
    // by the first frame.
    std::unique_ptr<DeviceBuffer> itemStates_;
    bool statesCleared_ = false;
    std::vector<std::uint32_t> visible_;      // the last bits read back
    // The seen samples, per item (octree plan step 2): the latest frame a
    // sample landed on it, the frame its box test last turned visible (0:
    // not visible), and whether its delay (visible to seen) was recorded.
    std::vector<std::uint64_t> lastSeen_, visibleSince_;
    std::vector<std::uint8_t> delayRecorded_;
    void noteSamples(const std::vector<gap::Sample>& samples, std::uint64_t frame);
    std::uint64_t visibleSubmission_ = 0;     // the frame they describe (its timeline value)
    void markItem(std::uint32_t id) {
        if (id >= itemDirty_.size()) itemDirty_.resize(id + 1, 0);
        if (!itemDirty_[id]) dirtyItems_.push_back(id);
        itemDirty_[id] = 1;
    }
    // The table entry for an item as it stands (a freed or hidden one: not drawable).
    GpuItem tableEntry(std::uint32_t id) const;
    // An item's culling box, units from its origin: its geometry's bounds
    // padded by a cell of its mesh on every side (owner, 2026-12-11: room for
    // a shader's nudge, and no depth ties at the box's faces).
    static MeshBounds cullBox(const RenderItem& it);
    // Stages the changed entries and records their copy into the table.
    void recordTableChanges(Frame& frame, vk::CommandBuffer cmd);
    void readDrawStats(Frame& f);
    void readFragments(Frame& f);
    void readVisibility(Frame& f);
    std::unique_ptr<MeshPool> pool_;
    std::vector<RenderItem> items_;          // the render table, by render item
    std::vector<DrawRecord> records_;        // this frame's drawable items
    std::vector<char> hidden_;               // by render item: resident but not drawn
    std::vector<std::uint8_t> signal_;       // by render item: setSignal's flags
    std::vector<std::uint8_t> kind_;         // by render item: setTerrainKind's
    std::vector<std::uint32_t> moveRequests_;
    struct MoveCopy {
        std::uint32_t srcBuffer, dstBuffer;
        std::uint64_t srcOffset, dstOffset, size;
        PoolRange old;
    };
    std::vector<MoveCopy> moves_;            // this frame's moves
    std::uint64_t frameCopyBytes_ = 0;       // this frame's recorded copies
    std::uint32_t frameCopies_ = 0;
    std::vector<MeshDescriptor> waiting_;    // staged, not yet installed (over this frame's budget, or the pool full)
    ReleaseQueue<PoolRange> rangeRelease_;
    ReleaseQueue<std::shared_ptr<HostBuffer>> bufferRelease_;  // replaced index and appearance buffers
    // The timeline semaphore numbering submissions (v0.2.6): frame N's
    // submission signals N. A frame slot is reused once its last value has
    // completed, and retired resources are freed by value.
    vk::raii::Semaphore timeline_ = nullptr;
    std::uint64_t submitted_ = 0;  // the last value a submission signals
    // Staging (v0.2.6 step b): the block pool and its mapped buffers, the
    // descriptor vector, and the frame thread's side of the path.
    static constexpr std::size_t kStagingCapBlocks = 256;     // 16 MB (a placeholder)
    static constexpr std::size_t kStagingStartBlocks = 16;    // created at startup
    static constexpr std::size_t kStagingLowWater = 8;        // free blocks below which a frame adds more
    std::vector<std::unique_ptr<HostBuffer>> stagingBuffers_;  // per block; created by the frame thread
    std::unique_ptr<StagingPool> staging_;
    DescriptorQueue descriptors_;
    std::vector<MeshDescriptor> taken_;      // this frame's swapped-out descriptors
    struct StagingCopy {
        MeshDescriptor d;
        std::uint32_t buffer;  // the pool buffer
        std::uint64_t offset;  // and the range's offset in it
    };
    std::vector<StagingCopy> copies_;  // installed this frame: their copies are recorded into it
    ReleaseQueue<std::vector<std::uint32_t>> blockRelease_;  // in-flight chains, by their copy's value
    std::vector<std::uint32_t> returning_, superseded_;      // blocks to give back (flight, handed)
    double lastSpotCheck_ = -1.0;  // seconds (steady clock); the spot checks run at most once a second
    void reportMemory() const;     // the device's heaps and memory types, at startup
    void installMeshes();          // between acquire and recording: takes descriptors, allocates ranges, moves
    // The record list, from the render table: every resident, shown item,
    // less (with `cull`) those whose mesh box is wholly outside the view
    // frustum (frustum.h). A mesh's box is its 64 cells a side from its
    // origin, at its cell size: packed quads can't reach past it.
    // The spot check of the drawable items; and, with `lines`, the debug
    // lines' list (records_).
    void buildRecords(bool spotCheck, const Camera& camera, bool cull, bool lines);
    void recordCopies(vk::CommandBuffer cmd);
    static constexpr std::uint64_t kWaitTimeoutNs = 2'000'000'000;  // a wait past it is fatal (a placeholder)
    void waitTimeline(std::uint64_t value);
    // The static quad index buffer (0 1 2 0 2 3 per quad, offset 4 per quad),
    // grown to the largest mesh, and the appearance table, grown with the
    // state table (append-only, so old meshes read the new one correctly).
    std::shared_ptr<HostBuffer> quadIndices_, payloads_;
    std::uint32_t quadIndexCapacity_ = 0;  // quads
    std::size_t payloadCount_ = 0;
    std::unique_ptr<GBuffer> gbuffer_;

    vk::raii::Sampler targetSampler_ = nullptr;  // nearest/clamp for G-buffer reads
    vk::raii::DescriptorSetLayout gbufferLayout_ = nullptr;
    vk::raii::DescriptorSetLayout lightingLayout_ = nullptr;
    vk::raii::DescriptorSetLayout presentLayout_ = nullptr;
    vk::raii::DescriptorSetLayout linesLayout_ = nullptr;
    vk::raii::DescriptorSetLayout lightsLayout_ = nullptr;  // set 1 of the lighting + translucent passes, per frame
    vk::raii::DescriptorSetLayout absorbanceLayout_ = nullptr;
    vk::raii::DescriptorSetLayout translucentLayout_ = nullptr;
    vk::raii::DescriptorPool descriptorPool_ = nullptr;
    vk::raii::DescriptorSet gbufferSet_ = nullptr;
    std::vector<vk::raii::DescriptorSet> hizSets_;  // GBuffer::kMaxHiZLevels (after the pool: freed first)
    vk::raii::DescriptorSet occlusionSet_ = nullptr;
    vk::raii::DescriptorSet lightingSet_ = nullptr;
    vk::raii::DescriptorSet presentSet_ = nullptr;
    vk::raii::DescriptorSet linesSet_ = nullptr;
    vk::raii::DescriptorSet absorbanceSet_ = nullptr;
    vk::raii::DescriptorSet translucentSet_ = nullptr;
    // The haze's blur (v0.2.15 step a): one source each for its passes
    // (down ½, ¼, up ½).
    vk::raii::Sampler linearSampler_ = nullptr;  // bilinear/clamp: the blur's reads
    vk::raii::DescriptorSetLayout blurLayout_ = nullptr;
    std::array<vk::raii::DescriptorSet, 3> blurSets_{nullptr, nullptr, nullptr};
    vk::raii::PipelineLayout blurPipelineLayout_ = nullptr;
    vk::raii::Pipeline blurDownPipeline_ = nullptr;
    vk::raii::Pipeline blurUpPipeline_ = nullptr;

    vk::raii::PipelineLayout gbufferPipelineLayout_ = nullptr;
    vk::raii::PipelineLayout lightingPipelineLayout_ = nullptr;
    vk::raii::PipelineLayout presentPipelineLayout_ = nullptr;
    vk::raii::PipelineLayout linesPipelineLayout_ = nullptr;
    vk::raii::Pipeline gbufferPipeline_ = nullptr;
    vk::raii::Pipeline cutoutPipeline_ = nullptr;  // the G-buffer pass's cutout faces: alpha-tested
    // (Octree step 6a) the 2D's quads, opaque and cutout: as the two above,
    // stencil-tested (only where the 3D drew nothing) instead of writing it.
    vk::raii::Pipeline gbuffer2DPipeline_ = nullptr, cutout2DPipeline_ = nullptr;
    vk::raii::Pipeline lightingPipeline_ = nullptr;
    vk::raii::Pipeline presentPipeline_ = nullptr;
    vk::raii::Pipeline linesPipeline_ = nullptr;  // draws onto the swapchain too
    vk::raii::PipelineLayout absorbancePipelineLayout_ = nullptr;
    vk::raii::PipelineLayout translucentPipelineLayout_ = nullptr;
    vk::raii::Pipeline absorbancePipeline_ = nullptr;
    vk::raii::Pipeline translucentPipeline_ = nullptr;
    vk::raii::Pipeline ghostAbsorbancePipeline_ = nullptr;   // ghost.vert: MeshVertex input
    vk::raii::Pipeline ghostTranslucentPipeline_ = nullptr;
    vk::raii::PipelineLayout quadLinesPipelineLayout_ = nullptr;
    vk::raii::Pipeline quadLinesPipeline_ = nullptr;  // wireframe outlines from the quads; onto the swapchain
    vk::raii::PipelineLayout surfacePipelineLayout_ = nullptr;
    vk::raii::Pipeline surfacePipeline_ = nullptr;  // far surfaces into the G-buffer (v0.2.15 step c)
    vk::raii::PipelineLayout surfaceLinesPipelineLayout_ = nullptr;
    vk::raii::Pipeline surfaceLinesPipeline_ = nullptr;  // far surfaces' wireframe; onto the swapchain
    vk::Format presentPipelineFormat_ = vk::Format::eUndefined;

    std::array<Frame, kFramesInFlight> frames_;
    std::vector<vk::raii::Semaphore> renderFinished_;  // per swapchain image
    std::vector<ImageState> swapchainStates_;          // per swapchain image
    std::size_t frameIndex_ = 0;
    bool resized_ = false;
    bool wantCapture_ = false;
    std::optional<glm::ivec2> wantProbe_;
    std::optional<Capture> capture_;
    std::optional<glm::vec4> probe_;
    std::optional<GapPicks> gapPicks_;
    std::array<std::uint32_t, gap::kGapTiles> gapShown_{};  // the latest picks, by tile: (x + 1) | y << 16, 0 none
    std::uint32_t gapSeed_ = 0;

    // Last member: shut down (after ~Renderer's waitIdle) before any Vulkan
    // object above is destroyed.
    std::unique_ptr<DevUi> devUi_;
};
