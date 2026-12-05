// The G-buffer pass's fragment shader, shared by gbuffer.frag (opaque
// faces) and gbuffer_cutout.frag (cutout faces: the same, with an alpha
// test). A separate pipeline for cutout faces keeps the opaque draw free of
// discard, so it keeps early depth testing.
#include "common.glsl"

layout(set = 0, binding = 0) uniform sampler2DArray blockTextures;

#include "variants.glsl"
#include "block_texture.glsl"
#include "quad.glsl"
#include "material.glsl"
layout(set = 0, binding = 1, std430) readonly buffer Materials { Material materials[]; };

layout(push_constant) uniform Push {
    mat4 mvp;
    // xyz: the mesh origin's cell; w: bit 0 texture-variant view, bit 1
    // variants off, bit 2 a 3D terrain chunk, bits 3–8 per face direction
    // (orient::Face) its neighbour chunk is known (versions.md v0.2.13 d).
    ivec4 originCell;
} pc;

layout(location = 0) in vec3 inNormal;
layout(location = 1) in vec3 inMeshPos;
layout(location = 2) flat in uint inLayer;
layout(location = 3) flat in uint inMaterial;
layout(location = 4) flat in uint inTexInfo;
layout(location = 5) flat in uvec2 inQuad;

layout(location = 0) out vec4 outGB0;  // albedo (sRGB target), A = 1
layout(location = 1) out vec2 outGB1;  // octahedral normal
layout(location = 2) out vec4 outGB2;  // roughness, metallic, reflectance, A: boundary face (below)
layout(location = 3) out uint outGB3;  // material id

void main() {
    Material m = materials[inMaterial];
    // Variants off (timing A/B): position-selected faces show tile 0.
    uint kind = texSet(inTexInfo);
    bool positional = kind == kSetRandom || kind == kSetMatchedNS || kind == kSetMatchedNSEW;
    uint texInfo = (pc.originCell.w & 2) != 0 && positional ? (inTexInfo & 3u) : inTexInfo;
    Quad q = unpackQuad(inQuad);
    // Random and matched tiles hash the cell behind the fragment (v0.2.4's
    // rule); connected tiles come from the quad's side bits at its own cell.
    ivec3 cell = ivec3(floor(inMeshPos - 0.5 * inNormal)) + pc.originCell.xyz;
    FaceTexel t = blockFaceTexel(inMeshPos, inNormal, cell, inLayer, texInfo,
                                 quadFramedPositions(q, quadCellAt(q, inMeshPos)));
    vec4 texel = sampleBlockFace(t);
#ifdef GBUFFER_CUTOUT
    // The cutout class (world/chunk-meshing): texels below half coverage are
    // holes. After the sample, whose derivatives need uniform control flow.
    if (texel.a < 0.5) discard;
#endif
    vec3 albedo = texel.rgb;
    if ((pc.originCell.w & 1) != 0) {
        // Texture-variant view (F2): the tile index as a colour; faces
        // without a set are mid grey.
        uint tile = uint(t.layer) - inLayer;
        albedo = texSet(texInfo) == kSetNone ? vec3(0.2) : idColor(tile + 1u);
    }
    outGB0 = vec4(albedo, 1.0);
    outGB1 = octEncode(normalize(inNormal));
    // A 3D chunk's boundary face (a quad on its cell 0 or 63 facing out)
    // whose neighbour isn't known: its direction + 1 in GB2's alpha (0
    // none), for the lighting pass's picks (versions.md v0.2.13 step d).
    uint w = uint(pc.originCell.w);
    uint boundary = 0u;
    if ((w & 4u) != 0u && (w & (8u << q.face)) == 0u) {
        int axis = int(q.face) / 2;
        bool positive = (q.face & 1u) == 0u;
        if (q.cell[axis] == (positive ? 63 : 0)) boundary = q.face + 1u;
    }
    outGB2 = vec4(m.pbr.xyz, float(boundary) / 255.0);
    outGB3 = inMaterial;
    // No emission here: the lighting pass computes it from the material id
    // and this albedo (render/gbuffer-layout).
}
