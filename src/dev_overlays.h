#pragma once
// The dev UI (render/dev-ui): the HUD (corner hotbars, status), the crosshair
// and the developer views in two tiers (dev_views.h): screens on the
// function keys and features on Right Alt + a letter. Built each frame
// between DevUi::beginFrame and the renderer's draw; features add debug lines.

#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include "camera.h"
#include "dev_views.h"
#include "game.h"
#include "chunk.h"
#include "intentions.h"
#include "renderer.h"
#include "surveyor_draw.h"
#include "translucency.h"
#include "vk_context.h"

constexpr glm::vec3 kRemovalColor{1.0f, 0.12f, 0.1f};      // linear; red: will be removed
constexpr glm::vec3 kUnaffordableColor{1.0f, 0.65f, 0.05f};  // linear; amber: the container is short

// F7's log of recent intentions.
struct FiredLog {
    std::deque<std::pair<double, std::string>> entries;  // (time, description)
    void add(double now, const std::string& s) {
        entries.emplace_front(now, s);
        if (entries.size() > 12) entries.pop_back();
    }
};

std::string itemName(const Item& item, const BlockRegistry& registry);
// `plans`: each hand's planned edit this frame (indexed by Hand), computed
// once and shared with the preview.
void hud(const Game& game, const std::optional<RayHit>& target, const std::array<PlannedEdit, kHandCount>& plans,
         const std::function<ImTextureID(std::uint32_t)>& icon);
void crosshair();
// The screens (F1 stats, F3 tuning, F4 inspector, F5 launcher) and the
// legend Right Alt draws (dev_views.h). Each marks itself drawn in `views`.
// `terrainMemory`: the terrain tab's memory table (SurveyorDraw::memory), or
// none without terrain; asked at most twice a second while the tab shows.
void statsScreen(DevViews& views, const VkContext& ctx, const Camera& camera, const FrameOptions& frame,
                 const IntentionFrame& input, const std::function<SurveyorDraw::Memory()>& terrainMemory);
// `terrain`: the terrain's rules (the Terrain tab's rung radii), or none;
// `terrainChanged` is set when a radius is changed (on the slider's release).
void tuningScreen(DevViews& views, LightingSettings& ls, Sun& sun, double now, std::size_t lightCount, OitSettings& oit, HazeSettings& haze,
                  FaceOrder& order, bool& reorder, SurveyorRules* terrain, bool& terrainChanged, Camera& camera);
void inspectorScreen(DevViews& views, const std::optional<RayHit>& target, const BlockRegistry& registry);
void launcherScreen(DevViews& views);
void featureLegend(const DevViews& views);
// The features (Right Alt + a letter).
void inputOverlay(DevViews& views, const IntentionFrame& f, const FiredLog& log, double now);
void orientationOverlay(const RayHit& target, const BlockRegistry& registry, const Renderer& renderer,
                        const Camera& camera, std::vector<DebugLine>& lines);
void targetingOverlay(const Camera& camera, const std::optional<RayHit>& target, std::vector<DebugLine>& lines);
void boundsOverlay(const ChunkId& chunk, std::vector<DebugLine>& lines);
// Right Alt+N: the drawn terrain nodes' boundaries (the quadtree and, with
// 3D, the octree): a column node's box from its surface's lowest to its
// highest (to sea level where under it) in cyan, a drawn cube node's box in
// magenta.
void terrainNodesOverlay(const SurveyorDraw& view, const std::vector<TerrainNodeId>& drawn, std::vector<DebugLine>& lines);
// The preview outline: a cell's 12 edges, just outside its faces.
void outlineCell(const CellPos& c, const glm::vec3& color, std::vector<DebugLine>& lines);
void editSetOverlay(Game& game, const PlannedEdit& plan);
