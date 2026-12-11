#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
// Geometry pass over a far surface (src/surface_mesh.h), drawn indexed (its
// pool buffer bound as the index buffer, the mesh's 16-bit indices at the
// command's firstIndex; v0.2.16 c1: one indirect draw per pool buffer), its
// vertex pulled by gl_VertexIndex from the item's (gl_InstanceIndex)
// vertices; its block's top face from the appearance payloads, the face's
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
} pc;

layout(location = 0) out vec3 outNormal;
layout(location = 1) out vec3 outAlbedo;
layout(location = 2) flat out uint outMaterial;

void main() {
    DrawItem it = pc.items.items[gl_InstanceIndex];
    SurfaceVertices vertices = SurfaceVertices(it.address[4]);
    SurfaceWords appearances = SurfaceWords(it.address[3]);
    SurfaceVertex v = unpackSurfaceVertex(vertices.vertices[gl_VertexIndex], vec2(it.frac.w, pc.cameraFrac.w));
    uvec4 p = pc.payloads.payloads[appearances.words[v.material]];
    outNormal = v.normal;
    outAlbedo = textureLod(blockTextures, vec3(0.5, 0.5, float(p.x)), 32.0).rgb;
    outMaterial = p.y;
    gl_Position = pc.viewProj * vec4(itemOrigin(it, pc.cameraCell, pc.cameraFrac) + v.pos, 1.0);
}
