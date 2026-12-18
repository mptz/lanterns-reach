#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
// Geometry pass over a far surface (src/surface_mesh.h), drawn indexed (its
// pool buffer bound as the index buffer, the mesh's 16-bit indices at the
// command's firstIndex; v0.2.16 c1: a draw per run of surfaces in one pool
// buffer), its vertex pulled by gl_VertexIndex from that buffer (pc.vertices,
// each command's vertexOffset at its own), its origin and appearances from
// the item's per-instance attributes; its block's top face from the appearance payloads, the face's
// average colour (its texture's coarsest mip) interpolated across the
// triangle, the material id from the provoking vertex.
#include "common.glsl"
#include "surface.glsl"
#include "draw_items.glsl"

layout(set = 0, binding = 0) uniform sampler2DArray blockTextures;

// Per appearance id: x layer, y material, z texture info (as quad.glsl).
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Payloads { uvec4 payloads[]; };

layout(push_constant) uniform Push {
    mat4 viewProj;     // camera-relative
    ivec4 cameraCell;  // xyz: the camera's cell
    vec4 cameraFrac;   // xyz: the camera's offset within its cell; w: the height step
    DrawItems items;
    Payloads payloads;
    SurfaceVertices vertices;  // the pool buffer the draw's surfaces lie in (each command's vertexOffset at its own)
} pc;

layout(location = 8) in ivec4 inItemCell;  // the draw item (per instance: renderer_setup.cpp)
layout(location = 9) in vec4 inItemFrac;
layout(location = 11) in uvec2 inItemAppearances;
layout(location = 0) out vec3 outNormal;
layout(location = 1) out vec3 outAlbedo;
layout(location = 2) flat out uint outMaterial;
layout(location = 3) flat out uint outItem;  // its render item id (GB3's high bits)
layout(location = 4) flat out uint outFlags;  // the item's flags (its cell's w; bit 10: a 2D node standing as a probe)

void main() {
    const ivec4 cell = inItemCell;
    const vec4 frac = inItemFrac;
    SurfaceWords appearances = SurfaceWords(inItemAppearances);
    SurfaceVertex v = unpackSurfaceVertex(pc.vertices.vertices[gl_VertexIndex], vec2(frac.w, pc.cameraFrac.w));
    uvec4 p = pc.payloads.payloads[appearances.words[v.material]];
    outNormal = v.normal;
    outAlbedo = textureLod(blockTextures, vec3(0.5, 0.5, float(p.x)), 32.0).rgb;
    outMaterial = p.y;
    outItem = uint(gl_InstanceIndex);  // firstInstance names the item (draw_items.glsl)
    outFlags = uint(inItemCell.w);
    gl_Position = pc.viewProj * vec4(itemOrigin(cell, frac, pc.cameraCell, pc.cameraFrac) + v.pos, 1.0);
}
