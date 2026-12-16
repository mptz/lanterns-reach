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
// each array a region of kCapacity slots, or (the G-buffer's quad arrays:
// 0, 1, 3, 4) one a distance band (region(); Renderer::region), filled from
// the start in no fixed order and drawn up to its count (octree tuning).
layout(buffer_reference, std430, buffer_reference_align = 4) buffer Commands { Command commands[]; };
// 0 items drawn, 1 3D items, 2 3D quads, 3 other items, 4 other quads,
// 5 surface items, 6 surface indices, 7 surface vertices (both G-buffer
// passes); 8 items culled by the frustum; 9 items occluded (in the frustum,
// drawn in neither pass), 10 their quads, 11 their surface indices; 12 items
// drawn in the second pass (newly visible). From kCountBase, each region's
// command count for each G-buffer pass (kRegions a pass; the second pass's
// translucent region the translucent count): the draws' count buffer,
// zeroed by the host each frame (Renderer::kDrawCountBase, kCommandRegions).
layout(buffer_reference, std430, buffer_reference_align = 4) buffer Stats { uint s[]; };
const uint kCountBase = 13u, kBands = 16u, kMaxPoolBuffers = 8u, kRegions = 4u * kBands + 1u + kMaxPoolBuffers;
uint region(uint array, uint band) {
    return array < 2u ? array * kBands + band
         : array == 2u ? 2u * kBands
         : array < 5u ? 2u * kBands + 1u + (array - 3u) * kBands + band
                      : 4u * kBands + 1u + (array - 5u);
}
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

// The 2D's and in-reach flags (octree step 6a).
const uint kFlag2D = 4u, kFlagInReach = 8u;
// An item drawn only in the second G-buffer pass (octree step 6a): the 2D
// within the 3D's reach, kept out of the occlusion pyramid.
bool secondOnly(Item it) { return (it.flags & (kFlag2D | kFlagInReach)) == (kFlag2D | kFlagInReach); }
// An item's distance band (octree tuning: each array drawn nearest band
// first): its box's nearest point from the camera's cell origin, in
// kBands / 8 bands an octave from 16 units (16 bands: under 22.6 units band
// 0, from 2,896 band 15).
uint distanceBand(Item it) {
    vec3 lo, size;
    itemBox(it, lo, size);
    const float d = length(max(max(lo, -(lo + size)), vec3(0.0)));
    return uint(clamp(floor(float(kBands / 8u) * log2(max(d, 1.0) / 16.0)), 0.0, float(kBands - 1u)));
}
// A command appended to an array's band for a G-buffer pass (0 or 1): one
// atomic a command.
void append(uint pass, uint array, uint band, Command c) {
    const uint r = region(array, band);
    const uint slot = atomicAdd(pc.stats.s[kCountBase + pass * kRegions + r], 1u);
    pc.commands.commands[r * kCapacity + slot] = c;
}
// Its commands for a G-buffer pass: opaque and cutout quads (the 3D's arrays
// or the 2D's), its pool buffer's surfaces, each it has.
void appendGBufferCommands(uint pass, uint i, Item it) {
    const bool twoD = (it.flags & kFlag2D) != 0u;
    const uint band = pass == 0u ? distanceBand(it) : 0u;  // the second pass's few: band 0, unordered
    if (it.counts.x > 0u) append(pass, twoD ? 3u : 0u, band, Command(6u * it.counts.x, 1u, 0u, 0, i));
    if (it.counts.z > 0u) append(pass, twoD ? 4u : 1u, band, Command(6u * it.counts.z, 1u, 0u, 0, i));
    if (it.counts.w > 0u) append(pass, 5u + it.poolBuffer, 0u, Command(it.counts.w, 1u, it.firstIndex, it.surfaceVertexOffset, i));
}
// Its translucent quads' command (counted with the second pass's).
void appendTranslucentCommand(uint i, Item it) {
    if (it.counts.y > 0u) append(1u, 2u, 0u, Command(6u * it.counts.y, 1u, 0u, 0, i));
}
