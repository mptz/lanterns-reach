#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_shader_atomic_int64 : require
#extension GL_KHR_shader_subgroup_basic : require
#extension GL_KHR_shader_subgroup_vote : require
#extension GL_KHR_shader_subgroup_arithmetic : require
#include "common.glsl"
#include "pbr.glsl"
// Lighting pass: emission + ambient + directional + every point light (brute
// force, no clustering) through the PBR BRDF, written to the HDR target
// (every pixel, no blending). Emission is the material's emissive factor ×
// the albedo (standing in for glTF's emissive texture, so a lamp's pattern
// shows through its glow), looked up by material id rather than stored per
// pixel (render/gbuffer-layout). With the heatmap on (Right Alt+H) the
// colour is tinted here by how many point lights' radii cover the pixel
// (the HDR target has no alpha to carry the count to present; the tint is
// then hazed and tone-mapped with the rest).

layout(set = 0, binding = 0) uniform sampler2D gb0;
layout(set = 0, binding = 1) uniform sampler2D gb1;
layout(set = 0, binding = 2) uniform sampler2D gb2;
layout(set = 0, binding = 3) uniform sampler2D gbDepth;
layout(set = 0, binding = 4) uniform usampler2D gb3;

#include "material.glsl"
layout(set = 0, binding = 5, std430) readonly buffer Materials { Material materials[]; };

struct PointLight {
    vec4 posRadius;  // xyz camera-relative (rebased in f64 on the CPU), w = radius
    vec4 color;      // rgb = linear color × intensity
};
layout(set = 1, binding = 0, std430) readonly buffer Lights { PointLight lights[]; };
// The seen samples (src/seen_samples.h, mirrored here): per tile of a fixed 8 × 6
// grid, kSamplesPerTile keys, the largest winning, random above the scrambled
// pixel index; and the latest readback's samples as pixels ((x + 1) | y << 16),
// for the seen-samples view.
const uint kSeenTilesX = 8u, kSeenTiles = 48u;
const uint kIndexBits = 18u, kIndexMask = (1u << kIndexBits) - 1u;
const uint kSamplesPerTile = 3u;
const uint kDotsPerTile = 3u;  // the dots, one a slot (seen_samples.h)
const uint kSampleDepthShift = 34u, kSampleDepthMax = (1u << 14u) - 1u, kSampleRandomShift = 48u;
const float kSampleDepthLog2Lo = -5.0, kSampleDepthLog2Hi = 18.0, kSampleNear = 0.05;
layout(set = 1, binding = 2, std430) buffer SeenSamples {
    uint seenSeed;
    uint seenTileW, seenTileH;  // pixels
    uint seenSpare;
    uint64_t seenKeys[kSeenTiles * kSamplesPerTile];
    uint seenDots[kSeenTiles * kDotsPerTile];  // the latest samples' pixels, by slot
};

uint seenScramble(uint seed) { return ((seed * 2654435761u) >> 7u) & kIndexMask; }

// The seen samples (seen_samples.h): a drawn pixel is in exactly one class and
// offers its key to that class's slot, the largest winning: slot 0 the probes'
// pixels, slot 1 the 2D standing as a probe for the missing 3D (GB3's bit 15),
// slot 2 every other drawn pixel. A subgroup whose pixels share a tile takes
// its largest key first, so one lane reads the stored key and does the atomic
// only if its own is larger; when they also share a class, one reduction does
// it. A subgroup across tiles offers lane by lane. The random bits need no
// quality: one multiply.
void offerKey(uint slot, uint first, uint r, uint idx, uint item, float depth) {
    // Its view distance, log-encoded (octree step 6a: depth = near / z).
    float z = kSampleNear / depth;
    uint q = uint(clamp(round((log2(z) - kSampleDepthLog2Lo) / (kSampleDepthLog2Hi - kSampleDepthLog2Lo) * float(kSampleDepthMax)),
                        0.0, float(kSampleDepthMax)));
    uint64_t key = (uint64_t(r) << kSampleRandomShift) | (uint64_t(q) << kSampleDepthShift) | (uint64_t(idx) << 16) | uint64_t(item);
    if (key > seenKeys[first + slot]) atomicMax(seenKeys[first + slot], key);
}

void offerSample(ivec2 px, float depth) {
    uvec2 tile = uvec2(px) / uvec2(seenTileW, seenTileH), local = uvec2(px) % uvec2(seenTileW, seenTileH);
    uint idx = ((local.y * seenTileW + local.x) ^ seenScramble(seenSeed)) & kIndexMask;
    uint ids = texelFetch(gb3, px, 0).r;
    uint item = ids >> 16u;  // the item id + 1 (gbuffer.h)
    // The pixel's class: a visibility probe (its material's property), or the 2D
    // standing as a probe for the missing 3D (the item's flag, in GB3's bit 15),
    // or any other drawn pixel.
    bool probe = (uint(materials[ids & 0x7FFFu].pbr.w) & 2u) != 0u;
    uint slot = probe ? 0u : (ids & 0x8000u) != 0u ? 1u : 2u;
    uint h = (uint(px.x) * 0x9E3779B1u ^ uint(px.y) * 0x85EBCA77u ^ seenSeed) * 0xC2B2AE3Du;
    h ^= h >> 15;
    uint r = h >> 16u;
    uint t = tile.y * kSeenTilesX + tile.x, first = t * kSamplesPerTile;
    bool oneTile = subgroupAllEqual(t);
    // The subgroup's winner in 32 bits (its random bits, then its lane, so no two
    // lanes tie); only it builds the 64-bit key and offers it.
    uint rank = (r << 16u) | gl_SubgroupInvocationID;
    if (oneTile && subgroupAllEqual(slot)) {
        if (subgroupMax(rank) == rank) offerKey(slot, first, r, idx, item, depth);
        return;
    }
    for (uint n = 0u; n < kSamplesPerTile; ++n) {
        bool eligible = slot == n;
        uint rankN = eligible ? rank : 0u;
        if (eligible && (!oneTile || subgroupMax(rankN) == rankN)) offerKey(n, first, r, idx, item, depth);
    }
}

// Whether a shown pixel lies within a pixel of px (the seen-samples view's dots).
bool nearShown(uint s, ivec2 px) {
    if (s == 0u) return false;
    ivec2 p = ivec2(int(s & 0xFFFFu) - 1, int(s >> 16));
    return max(abs(px.x - p.x), abs(px.y - p.y)) <= 1;
}
// The latest readback's samples (two frames late): a slot 0 sample (the probes')
// yellow, a slot 1 sample (the 2D standing as a probe) green, a slot 2 sample
// (every other drawn pixel) cyan. False where there is none.
bool shownDot(ivec2 px, out vec3 dot) {
    uvec2 tile = uvec2(px) / uvec2(seenTileW, seenTileH);
    uint t = tile.y * kSeenTilesX + tile.x;
    dot = vec3(1.0, 1.0, 0.0);
    if (nearShown(seenDots[t * kDotsPerTile], px)) return true;
    dot = vec3(0.0, 1.0, 0.0);
    if (nearShown(seenDots[t * kDotsPerTile + 1u], px)) return true;
    dot = vec3(0.0, 1.0, 1.0);
    return nearShown(seenDots[t * kDotsPerTile + 2u], px);
}


layout(push_constant) uniform Push {
    mat4 invViewProj;  // clip → camera-relative position
    vec4 toLight;      // xyz = −L (unit, world space)
    vec4 sun;          // rgb = directional radiance
    vec4 background;   // rgb = linear background color
    float ambient;
    uint lightCount;
    uint flags;  // bit 0: the seen-samples view (the seen samples' dots); bit 1: the heatmap
    float aoDirect;  // voxel AO's strength on direct diffuse light (render/voxel-ao)
} pc;

layout(location = 0) out vec4 outHDR;

// The heatmap's full scale (Renderer::kMaxPointLights) and ramp.
const float kMaxLights = 16.0;
#include "heat.glsl"

void main() {
    ivec2 px = ivec2(gl_FragCoord.xy);
    float d = texelFetch(gbDepth, px, 0).r;
    vec2 ndc = (vec2(px) + 0.5) / vec2(textureSize(gbDepth, 0)) * 2.0 - 1.0;
    if (d > 0.0 && seenTileW > 0u && seenTileH > 0u) offerSample(px, d);
    if (d <= 0.0) {  // reverse-Z: nothing drawn (cleared to 0)
        vec3 c = pc.background.rgb;
        if ((pc.flags & 1u) != 0u) {
            vec3 dot;
            if (shownDot(px, dot)) c = dot;
        }
        outHDR = vec4(c, 1.0);
        return;
    }
    // A visibility probe (its material's property) is black, and magenta only with
    // the seen-samples view on (Right Alt+S): it stands in for what isn't installed yet.
    if ((pc.flags & 1u) == 0u && (uint(materials[texelFetch(gb3, px, 0).r & 0x7FFFu].pbr.w) & 2u) != 0u) {
        outHDR = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    vec4 gb0v = texelFetch(gb0, px, 0);
    vec3 albedo = gb0v.rgb;
    float ao = gb0v.a;                           // voxel AO (render/voxel-ao): ambient in full,
    float aoDirect = mix(1.0, ao, pc.aoDirect);  // direct diffuse by its strength
    vec3 n = octDecode(texelFetch(gb1, px, 0).rg);
    vec4 m = texelFetch(gb2, px, 0);  // roughness, metallic, reflectance
    vec4 p = pc.invViewProj * vec4(ndc, d, 1.0);
    vec3 pos = p.xyz / p.w;  // camera at the origin
    vec3 v = normalize(-pos);

    // Ambient: a crude stand-in for image-based light (none until IBL) —
    // diffuse color plus F0 as the specular response.
    vec3 color = materials[texelFetch(gb3, px, 0).r & 0x7FFFu].emissive.rgb * albedo;  // the material id (gbuffer.h)
    color += pc.ambient * ao * (albedo * (1.0 - m.g) + fresnelF0(albedo, m.g, m.b));
    color += shadePbrScaled(n, v, pc.toLight.xyz, albedo, m.r, m.g, m.b, aoDirect) * pc.sun.rgb;

    float covered = 0.0;
    for (uint i = 0u; i < pc.lightCount; ++i) {
        vec3 toL = lights[i].posRadius.xyz - pos;
        float dist = length(toL);
        float r = lights[i].posRadius.w;
        if (dist >= r) continue;
        covered += 1.0;
        color += shadePbrScaled(n, v, toL / dist, albedo, m.r, m.g, m.b, aoDirect) * lights[i].color.rgb *
                 lightFalloff(1.0, dist, r);
    }
    if ((pc.flags & 1u) != 0u) {
        vec3 dot;
        if (shownDot(px, dot)) color = dot;
    }
    if ((pc.flags & 2u) != 0u && covered > 0.5) color = mix(color, heat(clamp(covered / kMaxLights, 0.0, 1.0)), 0.6);
    outHDR = vec4(color, 1.0);
}
