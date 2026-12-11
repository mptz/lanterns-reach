#pragma once
// Definitions shared by the renderer's setup (renderer_setup.cpp: shaders,
// layouts, pipelines, descriptors, targets) and its per-frame recording
// (renderer.cpp): push-constant blocks, GPU-side structs and tuning
// constants. Internal to the renderer.

#include <cstdint>

#include <glm/geometric.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

namespace renderer_detail {

// The directional light (versions.md v0.1): L is the direction light
// travels, down and off to one side, with no zero component so no face is
// exactly head-on or edge-on to it. Its strength and the ambient level are
// LightingSettings (the F3 tuning screen's lighting tab).
inline const glm::vec3 kLightDir = glm::normalize(glm::vec3(0.187f, 0.463f, -0.867f));
// Chosen by eye unless noted: the background (the sky, below), the depth
// view's white point (blocks; about the test scene's depth), the debug-line pull toward the eye (a fraction of distance: enough
// to win the depth test on the face a line lies on, small enough not to show
// hidden lines; lines.vert), the wireframe's colour (Right Alt+W; linear),
// and the segments per great circle of a light gizmo's radius sphere.
// The sky, and the haze's colour (v0.2.15 step a; owner, 2026-12-05: a
// daytime blue, to judge realism): linear HDR, chosen through AgX at 0 EV to
// show about sRGB (120, 165, 216); was (0.02, 0.03, 0.05), a dark slate.
inline constexpr glm::vec3 kBackground(0.068f, 0.372f, 1.377f);
inline constexpr float kDepthVisRange = 12.0f;
inline constexpr float kLineBias = 0.002f;
inline constexpr glm::vec3 kWireColor(1.0f, 0.75f, 0.1f);
inline constexpr int kSphereSegments = 32;
inline constexpr float kPi = 3.14159265f;

// Mesh draws pull packed quads and appearance payloads through buffer device
// addresses (shaders/quad.glsl).
struct GBufferPush {  // once a pass (shaders/gbuffer_push.glsl)
    glm::mat4 viewProj;      // camera-relative
    glm::ivec4 cameraCell;   // xyz: the camera's cell; w: the view's flags (bit 0 texture-variant view, bit 1 variants off)
    glm::vec4 cameraFrac;    // xyz: the camera's offset within its cell
    std::uint64_t items = 0;     // the frame's GpuItems
    std::uint64_t payloads = 0;  // the appearance table
    glm::vec2 slopeRamp{0.0f};   // slope normals' blend (v0.2.15 step d2): start and end distances
    std::uint32_t quadArray = 0;  // the items' quads: 0 opaque, 2 cutout
};
static_assert(sizeof(GBufferPush) <= 128, "push constants must fit the guaranteed minimum");
// A far surface's G-buffer draw (surface.vert).
struct SurfacePush {  // once a pass (shaders/surface.vert)
    glm::mat4 viewProj;      // camera-relative
    glm::ivec4 cameraCell;   // xyz: the camera's cell
    glm::vec4 cameraFrac;    // xyz: the camera's offset within its cell; w: the height step
    std::uint64_t items = 0;
    std::uint64_t payloads = 0;  // the appearance table
    std::uint64_t vertices = 0;  // the pool buffer the draw's surfaces lie in (each command's vertexOffset places its own)
};
static_assert(sizeof(SurfacePush) <= 128, "push constants must fit the guaranteed minimum");
struct LightingPush {
    glm::mat4 invViewProj;
    glm::vec4 toLight;
    glm::vec4 sun;  // rgb radiance
    glm::vec4 background;
    float ambient;
    std::uint32_t lightCount;
    std::uint32_t flags;  // bit 0: the gaps view (gap candidates in magenta)
    float gapSlope;       // a gap candidate's ray drops more than this per unit across
};
// Every push-constant block fits the guaranteed minimum, 128 bytes (lavapipe
// allows more, so this is checked here, not left to the driver — REVIEW L1).
static_assert(sizeof(GBufferPush) <= 128, "push constants must fit the guaranteed minimum");
static_assert(sizeof(LightingPush) <= 128, "push constants must fit the guaranteed minimum");
struct PresentPush {
    std::int32_t view;
    float zNear;
    float depthVisRange;
    float exposure;
    std::int32_t heatmap;
    float maxLights;
    std::int32_t oitView;
    float hazeColor[3];  // the sky colour
    float hazeL, hazeFull, hazeTint, hazeBlur;
    glm::vec2 tanHalfFov;  // horizontal, vertical
};
static_assert(sizeof(PresentPush) == 64, "present.frag's push block (std430)");
// The frame's view for the draw list and the occlusion test (v0.2.16 c3,
// c4; shaders/item_table.glsl CullFrame), a per-frame buffer: positions
// relative to the camera's cell.
struct CullFrame {
    glm::mat4 viewProj{1.0f};  // the camera's fraction folded in
    glm::vec4 planes[5]{};     // the frustum's (the camera's fraction folded into w), unused ones always passing
    glm::ivec4 cameraCell{0};  // xyz: the camera's cell; w: 1 to cull (frustum and occlusion)
    glm::uvec4 extent{0};      // xy: the depth's size
};
static_assert(sizeof(CullFrame) == 176, "shaders/item_table.glsl's CullFrame (std430)");
// Both compute passes' push constants (shaders/item_table.glsl); each
// array's length is their specialization constant 0.
struct CullPush {
    std::uint64_t frame = 0, items = 0, commands = 0, stats = 0, states = 0, visible = 0;
    std::uint32_t itemCount = 0, poolBuffers = 0;
};
static_assert(sizeof(CullPush) <= 128, "push constants must fit the guaranteed minimum");
struct BlurPush {
    glm::vec2 texel;  // one source texel, in UV
};
static_assert(sizeof(PresentPush) <= 128, "push constants must fit the guaranteed minimum");
// Both translucency passes (shaders/translucent_common.glsl): per draw, and
// the frame's constants (a uniform buffer beside the frame's lights).
struct TranslucentPush {  // once a pass (shaders/translucent_common.glsl)
    glm::mat4 viewProj;      // camera-relative
    glm::ivec4 cameraCell;   // xyz: the camera's cell
    glm::vec4 cameraFrac;    // xyz: the camera's offset within its cell; w: ambient
    std::uint64_t items = 0;     // the frame's GpuItems (the preview ghosts' origin one of them)
    std::uint64_t payloads = 0;  // the appearance table
};
struct TranslucentFrame {
    glm::vec4 toLight;  // xyz −L, w moment bias
    glm::vec4 sun;      // rgb radiance, w overestimation
    glm::vec4 params;   // camera near, camera far, point-light count, 1 = glass frames
};
static_assert(sizeof(TranslucentPush) <= 128, "push constants must fit the guaranteed minimum");
struct GpuLight {
    glm::vec4 posRadius;  // camera-relative xyz, radius
    glm::vec4 color;      // rgb = color × intensity
};
struct LinesPush {
    glm::mat4 viewProj;
    glm::vec4 offsetBias;  // xyz: camera-relative origin of the line buffer; w: toward-camera bias
};
static_assert(sizeof(LinesPush) <= 128, "push constants must fit the guaranteed minimum");
// Wireframe outlines (Right Alt+W) pulled from a mesh's quads (shaders/quad_lines.vert).
struct QuadLinesPush {
    glm::mat4 viewProj;
    glm::vec4 offsetBias;  // xyz: camera-relative mesh origin; w: bias
    glm::vec4 color;
    glm::vec4 scale;       // x: the mesh's cell size (2^cellLog2 units)
    std::uint64_t quads = 0;
};
static_assert(sizeof(QuadLinesPush) <= 128, "push constants must fit the guaranteed minimum");
struct SurfaceLinesPush {
    glm::mat4 viewProj;
    glm::vec4 offsetBias;  // xyz: camera-relative mesh origin; w: bias
    glm::vec4 color;
    glm::vec4 scale;       // x: the node's spacing; y: the height step
    std::uint64_t vertices = 0, indices = 0;
};
static_assert(sizeof(SurfaceLinesPush) <= 128, "push constants must fit the guaranteed minimum");
struct LineVertex {
    glm::vec3 pos;  // camera-relative
    glm::vec3 color;
};
struct GpuMaterial {
    glm::vec4 pbr;                  // roughness, metallic, reflectance, shading-model bits
    glm::vec4 emissive;             // rgb linear radiance (opaque)
    glm::vec4 absorption;           // rgb σ per block (translucent)
    glm::vec4 translucentEmission;  // rgb front-face emission (translucent)
};
static_assert(sizeof(GpuMaterial) == 64, "matches the std430 Material struct in shaders/material.glsl");

// Preview ghosts: a light grey volume (σ per block) whose faces glow faintly
// with the block's own texture (emission = texture × this). Chosen by eye
// (v0.1.7) so a ghost reads as "not yet placed" over any background without
// hiding what is behind it. The inflation (blocks) makes a ghost enclose the
// block it replaces (wrench) without z-fighting; small enough not to show.
inline constexpr float kGhostSigma = 0.25f;
inline constexpr float kGhostEmission = 0.45f;
inline constexpr float kGhostInflate = 0.004f;

}  // namespace renderer_detail
