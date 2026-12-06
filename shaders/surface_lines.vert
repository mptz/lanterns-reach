#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_buffer_reference : require
// The wireframe (Right Alt+W) over a far surface: each triangle's three
// edges (6 line vertices a triangle, triangle gl_VertexIndex / 6, edge
// k = (gl_VertexIndex % 6) / 2 from corner k to corner k + 1), pulled from
// the mesh's own indices and vertices. Positions as in quad_lines.vert.
#include "common.glsl"
#include "surface.glsl"

layout(push_constant) uniform Push {
    mat4 viewProj;
    vec4 offsetBias;  // xyz: camera-relative mesh origin; w: bias
    vec4 color;       // rgb: linear
    vec4 scale;       // x: the node's spacing; y: the height step
    SurfaceVertices vertices;
    SurfaceWords indices;
} pc;

layout(location = 0) out vec3 outColor;

void main() {
    uint t = uint(gl_VertexIndex) / 6u, v = uint(gl_VertexIndex) % 6u;
    uint corner = ((v / 2u) + (v & 1u)) % 3u;
    uint i = surfaceIndex(pc.indices, 3u * t + corner);
    SurfaceVertex s = unpackSurfaceVertex(pc.vertices.vertices[i], pc.scale.xy);
    outColor = pc.color.rgb;
    gl_Position = pc.viewProj * vec4((s.pos + pc.offsetBias.xyz) * (1.0 - pc.offsetBias.w), 1.0);
}
