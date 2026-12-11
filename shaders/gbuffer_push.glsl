// The G-buffer pass's push constants (src/renderer_internal.h GBufferPush),
// vertex and fragment: once a pass (v0.2.16 c1), the item's own data read
// from the draw items (draw_items.glsl).
layout(push_constant) uniform Push {
    mat4 viewProj;      // camera-relative
    ivec4 cameraCell;   // xyz: the camera's cell; w: the view's flags (bit 0 texture-variant view, bit 1 variants off)
    vec4 cameraFrac;    // xyz: the camera's offset within its cell
    DrawItems items;
    Payloads payloads;  // the appearance table
    vec2 slopeRamp;     // the slope normal's blend: start and end distances
    Quads quads;        // the pool buffer the draw's quads are in (each command's vertexOffset finds its own)
} pc;
