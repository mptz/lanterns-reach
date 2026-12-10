#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_buffer_reference : require
// Geometry pass over a far surface (src/surface_mesh.h), drawn indexed (the
// mesh's 16-bit indices bound as the index buffer), its vertex pulled by
// gl_VertexIndex; its block's top face from the appearance payloads, the
// face's average colour (its texture's coarsest mip) interpolated across
// the triangle, the material id from the provoking vertex.
#include "common.glsl"
#include "surface.glsl"

layout(set = 0, binding = 0) uniform sampler2DArray blockTextures;

// Per appearance id: x layer, y material, z texture info (as quad.glsl).
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Payloads { uvec4 payloads[]; };

layout(push_constant) uniform Push {
    mat4 mvp;     // proj * view * translate(camera-relative mesh origin)
    vec4 scale;   // x: the node's spacing; y: the height step; z: 1 if a pick source
    SurfaceVertices vertices;
    SurfaceWords appearances;
    Payloads payloads;
} pc;

layout(location = 0) out vec3 outNormal;
layout(location = 1) out vec3 outAlbedo;
layout(location = 2) flat out uint outMaterial;
layout(location = 3) flat out uint outPick;

void main() {
    SurfaceVertex v = unpackSurfaceVertex(pc.vertices.vertices[gl_VertexIndex], pc.scale.xy);
    uvec4 p = pc.payloads.payloads[pc.appearances.words[v.material]];
    outNormal = v.normal;
    outAlbedo = textureLod(blockTextures, vec3(0.5, 0.5, float(p.x)), 32.0).rgb;
    outMaterial = p.y;
    outPick = pc.scale.z > 0.5 ? 1u : 0u;
    gl_Position = pc.mvp * vec4(v.pos, 1.0);
}
