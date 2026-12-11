#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#include "variants.glsl"
#include "quad.glsl"
#include "translucent_common.glsl"
// Both translucency passes draw the world's translucent mesh with this vertex
// shader, pulling its packed quads (gbuffer.vert) through the item's
// per-instance attributes. Positions are mesh-relative, made camera-relative here
// from integer cells (draw_items.glsl; the eye is the origin). The
// mesh-relative position is passed on for texturing (block_texture.glsl).
// Preview ghosts have their own vertex shader (ghost.vert), same outputs.

layout(location = 8) in ivec4 inItemCell;  // the draw item (per instance: renderer_setup.cpp)
layout(location = 9) in vec4 inItemFrac;
layout(location = 10) in uvec2 inItemQuads;
layout(location = 0) out vec3 outRel;     // camera-relative position
layout(location = 1) out vec3 outNormal;  // world space (outward)
layout(location = 2) flat out uint outMaterial;
layout(location = 3) out vec3 outMeshPos;
layout(location = 4) flat out uint outLayer;
layout(location = 5) flat out uint outTexInfo;
layout(location = 6) flat out uvec2 outQuad;
layout(location = 7) flat out ivec3 outCell;  // the mesh origin's cell (variant hashing)

void main() {
    const ivec4 cell = inItemCell;
    const vec4 frac = inItemFrac;
    Quads quads = Quads(inItemQuads);
    uvec2 raw = quads.quads[gl_VertexIndex / 4];
    Quad q = unpackQuad(raw);
    uvec4 p = pc.payloads.payloads[q.appearance];
    vec3 pos = quadCorner(q, uint(gl_VertexIndex % 4));
    outRel = pos * frac.w + itemOrigin(cell, frac, pc.cameraCell, pc.cameraFrac);  // cells of 2^cellLog2 units (v0.2.12)
    outCell = cell.xyz;
    outNormal = vec3(quadNormal(q.face));
    outMaterial = p.y;
    outMeshPos = pos;
    outLayer = p.x;
    outTexInfo = p.z;
    outQuad = raw;
    gl_Position = pc.viewProj * vec4(outRel, 1.0);
}
