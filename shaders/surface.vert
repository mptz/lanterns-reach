#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_buffer_reference : require
// Geometry pass over a far surface (src/surface_mesh.h), drawn indexed (the
// mesh's 16-bit indices bound as the index buffer), its vertex pulled by
// gl_VertexIndex; the material from the provoking vertex, its block's top
// face from the appearance payloads.
#include "common.glsl"
#include "surface.glsl"

// Per appearance id: x layer, y material, z texture info (as quad.glsl).
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Payloads { uvec4 payloads[]; };

layout(push_constant) uniform Push {
    mat4 mvp;     // proj * view * translate(camera-relative mesh origin)
    vec4 scale;   // x: the node's spacing; y: the height step
    SurfaceVertices vertices;
    SurfaceWords appearances;
    Payloads payloads;
} pc;

layout(location = 0) out vec3 outNormal;
layout(location = 1) flat out uint outLayer;
layout(location = 2) flat out uint outMaterial;

void main() {
    SurfaceVertex v = unpackSurfaceVertex(pc.vertices.vertices[gl_VertexIndex], pc.scale.xy);
    uvec4 p = pc.payloads.payloads[pc.appearances.words[v.material]];
    outNormal = v.normal;
    outLayer = p.x;
    outMaterial = p.y;
    gl_Position = pc.mvp * vec4(v.pos, 1.0);
}
