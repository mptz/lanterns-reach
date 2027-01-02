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

#include "draw_items.glsl"
#include "gbuffer_push.glsl"
#include "voxel_ao.glsl"


// A slope normal's code (src/slope_normal.h, which defines it): x in bits
// 4–7, y in 0–3, each (v − 8) / 7 octahedral; 0 none.
vec3 slopeDecode(uint code) {
    vec2 e = vec2(float((code >> 4u) & 15u) - 8.0, float(code & 15u) - 8.0) / 7.0;
    return octDecode(e * 0.5 + 0.5);
}

layout(location = 0) in vec3 inNormal;
layout(location = 1) in vec3 inMeshPos;
layout(location = 2) flat in uint inLayer;
layout(location = 3) flat in uint inMaterial;
layout(location = 4) flat in uint inTexInfo;
layout(location = 5) flat in uvec2 inQuad;
// xyz: the mesh origin's cell; w: bit 0 texture-variant view, bit 1 variants
// off, bit 9 the quads' bits 33–40 are slope normals (v0.2.15 d2), bit 10 a 2D
// node standing as a probe (octree step 6e). (Bits 2–8,
// a terrain chunk and its faces' neighbours known, were the boundary-face
// picks', gone in octree step 6d.)
layout(location = 6) flat in ivec4 inCell;
layout(location = 7) flat in vec4 inOrigin;  // xyz: the camera-relative mesh origin (units); w: the cell size
layout(location = 8) flat in uint inItem;  // its render item id

// Voxel AO (render/voxel-ao; v0.2.45): the quad's masks from the vertex
// shader (their address, and the quad's first mask byte, as a byte index
// into the words, or kNoAo); faded out with distance before the 4× band
// (placeholders, in units), so coarser nodes and the 2D meet no step in
// brightness.
layout(location = 9) flat in uvec3 inAo;
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer AoWords { uint words[]; };
const float kAoFadeStart = 320.0, kAoFadeEnd = 448.0;

// The light a fragment keeps (1: none lost): `local` the solid cell the face
// belongs to and `n` its outward normal, mesh-relative; `meshPos` the
// fragment's place; `q` its quad.
float fragmentAo(ivec3 local, ivec3 n, vec3 meshPos, Quad q) {
    if (inAo.z == kNoAo) return 1.0;
    int a = local[quadBitAxis(q.face)] - q.cell[quadBitAxis(q.face)], b = local[quadRowAxis(q.face)] - q.cell[quadRowAxis(q.face)];
    uint k = inAo.z + uint(b * q.size.x + a);
    uint around = aroundFromMask((AoWords(inAo.xy).words[k >> 2u] >> (8u * (k & 3u))) & 255u);
    ivec3 r = variantFaceRight(n), u = variantFaceUp(n);
    vec3 f = meshPos - vec3(local);
    vec2 t = clamp(vec2(dot(f - 0.5, vec3(r)), dot(f - 0.5, vec3(u))) + 0.5, 0.0, 1.0);
    return voxelAo(around, t);
}

layout(location = 0) out vec4 outGB0;  // albedo (sRGB target), A = voxel AO (render/voxel-ao)
layout(location = 1) out vec2 outGB1;  // octahedral normal
layout(location = 2) out vec4 outGB2;  // roughness, metallic, reflectance, A = 0
layout(location = 3) out uint outGB3;  // material id, and the item id + 1 above (gbuffer.h)

void main() {
    Material m = materials[inMaterial];
    // Variants off (timing A/B): position-selected faces show tile 0.
    uint kind = texSet(inTexInfo);
    bool positional = variantPositional(kind);
    uint texInfo = (inCell.w & 2) != 0 && positional ? (inTexInfo & 3u) : inTexInfo;
    Quad q = unpackQuad(inQuad);
    bool slopes = (inCell.w & (1 << 9)) != 0;
    // Random and matched tiles hash the cell behind the fragment (v0.2.4's
    // rule); connected tiles come from the quad's side bits at its own cell.
    ivec3 cell = ivec3(floor(inMeshPos - 0.5 * inNormal)) + inCell.xyz;
    FaceTexel t = blockFaceTexel(inMeshPos, inNormal, cell, inLayer, texInfo,
                                 slopes ? 0u : quadFramedPositions(q, quadCellAt(q, inMeshPos)));
    vec4 texel = sampleBlockFace(t);
#ifdef GBUFFER_CUTOUT
    // The cutout class (world/chunk-meshing): texels below half coverage are
    // holes. After the sample, whose derivatives need uniform control flow.
    if (texel.a < 0.5) discard;
#endif
    vec3 albedo = texel.rgb;
    if ((inCell.w & 1) != 0) {
        // Texture-variant view (F2): the tile index as a colour; faces
        // without a set are mid grey.
        uint tile = uint(t.layer) - inLayer;
        albedo = texSet(texInfo) == kSetNone ? vec3(0.2) : idColor(tile + 1u);
    }
    // Voxel AO in GB0's alpha (render/voxel-ao; bit 2 of the view's flags: off).
    float ao = 1.0;
    if ((pc.cameraCell.w & 4) == 0) {
        float dist = length(inOrigin.xyz + inMeshPos * inOrigin.w);
        float keep = 1.0 - smoothstep(kAoFadeStart, kAoFadeEnd, dist);
        if (keep > 0.0) {
            ivec3 n = ivec3(round(inNormal));
            ao = mix(1.0, fragmentAo(ivec3(floor(inMeshPos - 0.5 * inNormal)), n, inMeshPos, q), keep);
        }
    }
    outGB0 = vec4(albedo, ao);
    // A coarse face's lighting normal, from its axis toward the slope's
    // with distance (v0.2.15 step d2); textures keep the face's axes.
    vec3 normal = inNormal;
    uint code = q.sides | (q.corners << 4u);
    if (slopes && code != 0u) {
        float d = length(inOrigin.xyz + inMeshPos * inOrigin.w);
        float t = smoothstep(pc.slopeRamp.x, max(pc.slopeRamp.y, pc.slopeRamp.x + 1e-3), d);
        vec3 m = mix(inNormal, slopeDecode(code), t);
        if (dot(m, m) > 1e-6) normal = m;  // opposed (an underside): keep the axis
    }
    outGB1 = octEncode(normalize(normal));
    outGB2 = vec4(m.pbr.xyz, 0.0);
    // Bit 15 of the material half: a 2D node standing as a probe for the missing 3D
    // (the item's flag, octree step 6e); the item id + 1 above (gbuffer.h).
    outGB3 = inMaterial | ((inCell.w & (1 << 10)) != 0 ? 0x8000u : 0u) | ((inItem + 1u) << 16u);
    // No emission here: the lighting pass computes it from the material id
    // and this albedo (render/gbuffer-layout).
}
