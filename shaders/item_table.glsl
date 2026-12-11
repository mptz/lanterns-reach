// The resident item table and the draw list's command arrays, as the compute
// passes read them (v0.2.16 c2-c4: draw_list.comp, occlusion.comp). The
// including shader enables GL_EXT_buffer_reference and
// GL_EXT_buffer_reference_uvec2.

// src/renderer.h GpuItem, which defines the layout.
struct Item {
    ivec4 cell;
    vec4 frac;
    uvec2 address[6];
    uvec4 counts;  // opaque, translucent, cutout quads; surface indices
    uint surfaceVertices;
    uint firstIndex;           // the surface's indices in its pool buffer (16-bit units)
    int surfaceVertexOffset;   // its vertices in its pool buffer (vertices)
    uint poolBuffer;           // its pool buffer
    uint flags;                // bit 0 drawable, bit 1 3D terrain
    float boxZ;                // its box's height, units (its width is 64 cells)
    uint pad0, pad1;
};
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Items { Item items[]; };
struct Command {
    uint indexCount, instanceCount, firstIndex;
    int vertexOffset;
    uint firstInstance;
};
// The arrays: opaque (0), cutout (1), translucent (2) quads, then far
// surfaces, one array per pool buffer (3 + b); kCapacity slots each.
layout(buffer_reference, std430, buffer_reference_align = 4) buffer Commands { Command commands[]; };
// 0 items drawn, 1 3D items, 2 3D quads, 3 other items, 4 other quads,
// 5 surface items, 6 surface indices, 7 surface vertices, 8 items culled
// (the frustum); 9 items occluded, 10 their quads, 11 their surface indices
// (c4a: what the depth pyramid's test would cull).
layout(buffer_reference, std430, buffer_reference_align = 4) buffer Stats { uint s[]; };

layout(constant_id = 0) const uint kCapacity = 16384u;  // each array's length (slots): Renderer::kMaxItems
