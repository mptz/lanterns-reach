// Shared by the two translucency passes (absorbance, shading), vertex and
// fragment: the push constants (once a pass, v0.2.16 c1: each item's own
// data from the draw items, the preview ghosts' too), the frame's constants
// (set 1, binding 1) and the material table layout (the fragment shaders
// also include translucent_surface.glsl). Include after variants.glsl and
// quad.glsl.
#include "draw_items.glsl"

layout(push_constant) uniform Push {
    mat4 viewProj;      // camera-relative
    ivec4 cameraCell;   // xyz: the camera's cell
    vec4 cameraFrac;    // xyz: the camera's offset within its cell; w: ambient
    DrawItems items;
    Payloads payloads;  // the appearance table
} pc;

layout(set = 1, binding = 1, std140) uniform TranslucentFrame {
    vec4 toLight;  // xyz: −L (unit); w: MBOIT moment bias
    vec4 sun;      // rgb: directional radiance; w: MBOIT overestimation
    vec4 params;   // x: camera near, y: camera far, z: point-light count, w: 1 = draw glass frames
} frame;

#include "material.glsl"

// Linear view depth from a depth value (the projection's inverse; reverse-Z
// with an infinite far plane: d = near / z).
float linearDepth(float d) { return frame.params.x / d; }
