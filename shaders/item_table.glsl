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
    uint flags;                // bit 0 drawable, bit 1 3D terrain, bit 2 2D terrain, bit 3 in the 3D's reach
    uint pad0, pad1, pad2;
    vec4 boxLo, boxHi;         // its culling box, units from its origin (xyz)
};
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer Items { Item items[]; };
struct Command {
    uint indexCount, instanceCount, firstIndex;
    int vertexOffset;
    uint firstInstance;
};
// The arrays: opaque (0), cutout (1), translucent (2) quads; the 2D's
// opaque (3) and cutout (4) quads (octree step 6a: drawn after the 3D's,
// stencil-tested); then far surfaces, one array per pool buffer (5 + b);
// kCapacity slots each.
layout(buffer_reference, std430, buffer_reference_align = 4) buffer Commands { Command commands[]; };
// 0 items drawn, 1 3D items, 2 3D quads, 3 other items, 4 other quads,
// 5 surface items, 6 surface indices, 7 surface vertices (both G-buffer
// passes); 8 items culled by the frustum; 9 items occluded (in the frustum,
// drawn in neither pass), 10 their quads, 11 their surface indices; 12 items
// drawn in the second pass (newly visible).
layout(buffer_reference, std430, buffer_reference_align = 4) buffer Stats { uint s[]; };
// Each item's state across the frame and into the next (v0.2.16 c4b): bit 0
// visible (drawn and not occluded: written by occlusion.comp, read by next
// frame's draw_list.comp); bit 1 in the frustum this frame, bit 2 drawn in
// the first pass (written by draw_list.comp).
layout(buffer_reference, std430, buffer_reference_align = 4) buffer States { uint s[]; };
const uint kVisible = 1u, kInView = 2u, kDrawnFirst = 4u;
// The visibility bits read back (Renderer::itemVisible).
layout(buffer_reference, std430, buffer_reference_align = 4) buffer Visible { uint bits[]; };
// The frame's view, for both compute passes (src/renderer_internal.h
// CullFrame): positions relative to the camera's cell.
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer CullFrame {
    mat4 viewProj;     // the camera's fraction folded in
    vec4 planes[5];    // the frustum's: n·p + w ≥ 0 inside; unused ones always pass
    ivec4 cameraCell;  // xyz: the camera's cell; w: 1 to cull (frustum and occlusion)
    uvec4 extent;      // xy: the depth's size
};

layout(constant_id = 0) const uint kCapacity = 16384u;  // each array's length (slots): Renderer::kMaxItems

// Both compute passes' push constants (src/renderer_internal.h CullPush).
layout(push_constant) uniform Push {
    CullFrame frame;
    Items items;
    Commands commands;
    Stats stats;
    States states;
    Visible visible;
    uint itemCount;    // the ids in use
    uint poolBuffers;  // the surface arrays, one per pool buffer
} pc;

// An item's culling box relative to the camera's cell: (item cell − camera cell) as
// floats, exact within 16.7 million units, as the vertex shaders place it.
void itemBox(Item it, out vec3 lo, out vec3 size) {
    lo = vec3(it.cell.xyz - pc.frame.cameraCell.xyz) + it.frac.xyz + it.boxLo.xyz;
    size = it.boxHi.xyz - it.boxLo.xyz;
}

// Its commands in the G-buffer arrays (opaque, cutout, its pool buffer's
// surfaces), each with an instance where `on` and it has that kind; and in
// the translucent array.
const uint kFlag2D = 4u, kFlagInReach = 8u;
// An item drawn only in the second G-buffer pass (octree step 6a): the 2D
// within the 3D's reach, kept out of the occlusion pyramid.
bool secondOnly(Item it) { return (it.flags & (kFlag2D | kFlagInReach)) == (kFlag2D | kFlagInReach); }
void writeGBufferCommands(uint i, Item it, bool on) {
    const bool twoD = (it.flags & kFlag2D) != 0u;
    const uint opaque = twoD ? 3u : 0u, cutout = twoD ? 4u : 1u, other = twoD ? 0u : 3u, otherCutout = twoD ? 1u : 4u;
    pc.commands.commands[opaque * kCapacity + i] = Command(6u * it.counts.x, on && it.counts.x > 0u ? 1u : 0u, 0u, 0, i);
    pc.commands.commands[cutout * kCapacity + i] = Command(6u * it.counts.z, on && it.counts.z > 0u ? 1u : 0u, 0u, 0, i);
    pc.commands.commands[other * kCapacity + i] = Command(0u, 0u, 0u, 0, i);
    pc.commands.commands[otherCutout * kCapacity + i] = Command(0u, 0u, 0u, 0, i);
    for (uint b = 0u; b < pc.poolBuffers; ++b) {
        const bool here = on && it.counts.w > 0u && it.poolBuffer == b;
        pc.commands.commands[(5u + b) * kCapacity + i] =
            Command(it.counts.w, here ? 1u : 0u, it.firstIndex, it.surfaceVertexOffset, i);
    }
}
void writeTranslucentCommand(uint i, Item it, bool on) {
    pc.commands.commands[2u * kCapacity + i] = Command(6u * it.counts.y, on && it.counts.y > 0u ? 1u : 0u, 0u, 0, i);
}
