#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
// Geometry pass over the world mesh (WorldQuery::buildMesh), pulled from its
// packed quads (quad.glsl): quad gl_VertexIndex / 4, corner gl_VertexIndex % 4
// (one static index buffer, 0 1 2 0 2 3 per quad, serves every mesh), its
// payload from the appearance table. The item (v0.2.16 c1, drawn indirect:
// its origin cell and offset as per-instance attributes, each command's
// firstInstance selecting it) gives its origin and cell size; positions are made
// camera-relative here from integer cells (draw_items.glsl), so the GPU only
// ever sees small f32 values. The fragment shader derives texel positions
// from the mesh-relative position (block_texture.glsl), so there is no UV.
// Opaque and cutout faces share it: the item's opaque quads, or its cutout
// quads (pc.quadArray), both per-instance attributes (v0.2.16 c2: not by
// pool buffer, so the draw list is one array a kind).
#include "variants.glsl"
#include "quad.glsl"
#include "draw_items.glsl"
#include "gbuffer_push.glsl"
#include "voxel_ao.glsl"
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer AoWords { uint words[]; };

layout(location = 8) in ivec4 inItemCell;  // the draw item (per instance: renderer_setup.cpp)
layout(location = 9) in vec4 inItemFrac;
layout(location = 12) in uvec2 inItemOpaque;  // its quads' addresses
layout(location = 13) in uvec2 inItemCutout;
layout(location = 14) in uvec3 inItemAo;  // voxel AO's masks (render/voxel-ao): GpuItem::ao
layout(location = 0) out vec3 outNormal;
layout(location = 1) out vec3 outMeshPos;
layout(location = 2) flat out uint outLayer;
layout(location = 3) flat out uint outMaterial;
layout(location = 4) flat out uint outTexInfo;
layout(location = 5) flat out uvec2 outQuad;
layout(location = 6) flat out ivec4 outCell;   // the item's cell and flags
layout(location = 7) flat out vec4 outOrigin;  // xyz: the camera-relative origin; w: the cell size
layout(location = 8) flat out uint outItem;    // its render item id (GB3's high bits)
layout(location = 9) flat out uvec3 outAo;  // the masks' address (xy) and the quad's first mask byte's word index × 4 + byte (z; kNoAo: none)

void main() {
    const ivec4 cell = inItemCell;
    const vec4 frac = inItemFrac;
    vec3 origin = itemOrigin(cell, frac, pc.cameraCell, pc.cameraFrac);
    Quads quads = Quads(pc.quadArray == 2u ? inItemCutout : inItemOpaque);
    uvec2 raw = quads.quads[gl_VertexIndex / 4];
    Quad q = unpackQuad(raw);
    uvec4 p = pc.payloads.payloads[q.appearance];
    vec3 pos = quadCorner(q, uint(gl_VertexIndex % 4));
    outNormal = vec3(quadNormal(q.face));
    outMeshPos = pos;
    outLayer = p.x;
    outMaterial = p.y;
    outTexInfo = p.z;
    outQuad = raw;
    outCell = ivec4(cell.xyz, cell.w | pc.cameraCell.w);
    outItem = uint(gl_InstanceIndex);  // firstInstance names the item (draw_items.glsl)
    // Voxel AO (render/voxel-ao; voxel_ao.glsl): the quad's masks' place
    // (opaque quads only), read once a vertex so a fragment loads one word.
    outAo = uvec3(0u, 0u, kNoAo);
    if (pc.quadArray == 0u && (inItemAo.x | inItemAo.y) != 0u) {
        AoWords ao = AoWords(inItemAo.xy);
        uint first = ao.words[gl_VertexIndex / 4];
        outAo = uvec3(inItemAo.xy, first == kNoAo ? kNoAo : inItemAo.z * 4u + first);
    }
    outOrigin = vec4(origin, frac.w);
    // A mesh's cells are 2^cellLog2 units (WorldMesh): scaled after the
    // translation, so texture coordinates (mesh-relative cells) show a
    // block's face once per cell, stretched over a coarse cell.
    gl_Position = pc.viewProj * vec4(origin + pos * frac.w, 1.0);
}
