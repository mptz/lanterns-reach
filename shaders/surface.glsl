// A far surface's arrays (src/surface_mesh.h, which defines the bits; this
// file mirrors it), read through buffer device addresses. The including
// shader enables GL_EXT_buffer_reference and includes common.glsl.
//
// A vertex is 8 bytes, read as uvec2: x bits 0–6 grid x, 7–13 grid y, 14–21
// material (an index into the mesh's appearances); y bits 0–15 height in
// eighths of a unit, 16–23 and 24–31 the octahedral normal.

layout(buffer_reference, std430, buffer_reference_align = 8) readonly buffer SurfaceVertices { uvec2 vertices[]; };
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer SurfaceWords { uint words[]; };

struct SurfaceVertex {
    vec3 pos;      // mesh-relative, in units
    vec3 normal;
    uint material;
};

// `scale`: x the node's spacing (units a cell), y the height step.
SurfaceVertex unpackSurfaceVertex(uvec2 v, vec2 scale) {
    SurfaceVertex s;
    s.pos = vec3(float(v.x & 127u) * scale.x, float((v.x >> 7u) & 127u) * scale.x, float(v.y & 0xFFFFu) * scale.y);
    s.normal = octDecode(vec2(float((v.y >> 16u) & 255u), float(v.y >> 24u)) / 255.0);
    s.material = (v.x >> 14u) & 255u;
    return s;
}

// The 16-bit index `i` of an index array read as 32-bit words.
uint surfaceIndex(SurfaceWords indices, uint i) { return (indices.words[i >> 1u] >> ((i & 1u) * 16u)) & 0xFFFFu; }
