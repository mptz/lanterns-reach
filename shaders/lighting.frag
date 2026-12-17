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
// Gap candidates, counted, and the picks (versions.md v0.2.13 steps b-d;
// src/gap_picks.h, mirrored here): per tile of a fixed 8 × 6 grid, the
// largest key, random above its scrambled pixel index; `shown`,
// the latest readback's picks as pixels ((x + 1) | y << 16), for the view.
const uint kGapTilesX = 8u, kGapTiles = 48u;
const uint kIndexBits = 18u, kIndexMask = (1u << kIndexBits) - 1u;
const uint kValidBit = 1u << kIndexBits, kRandomShift = kIndexBits + 1u;
const uint kSamplesPerTile = 2u;  // the seen samples (gap_picks.h)
const uint kSampleDepthShift = 34u, kSampleDepthMax = (1u << 14u) - 1u, kSampleRandomShift = 48u;
const float kSampleDepthLog2Lo = -5.0, kSampleDepthLog2Hi = 18.0, kSampleNear = 0.05;
layout(set = 1, binding = 2, std430) buffer Gaps {
    uint gapCount;
    uint gapSeed;
    uint gapTileW, gapTileH;  // pixels
    uint gapPick[kGapTiles];
    uint gapShown[kGapTiles];
    uint64_t gapSeen[kGapTiles * kSamplesPerTile];
    uint gapShownSeen[kGapTiles * kSamplesPerTile];  // the latest samples' pixels, by slot (as gapShown)
};

uint hashPixel(uvec2 p, uint seed) {
    uint h = p.x * 1973u + p.y * 9277u + seed * 26699u;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}

uint gapScramble(uint seed) { return ((seed * 2654435761u) >> 7u) & kIndexMask; }

// Offers this pixel as its tile's pick.
void offerPick(ivec2 px) {
    uvec2 tile = uvec2(px) / uvec2(gapTileW, gapTileH), local = uvec2(px) % uvec2(gapTileW, gapTileH);
    uint idx = ((local.y * gapTileW + local.x) ^ gapScramble(gapSeed)) & kIndexMask;
    uint k = (hashPixel(uvec2(px), gapSeed) << kRandomShift) | kValidBit | idx;
    atomicMax(gapPick[tile.y * kGapTilesX + tile.x], k);
}

// The seen samples (gap_picks.h): a drawn pixel offers a key to each of its
// tile's samples, the largest winning. A subgroup whose drawn pixels share
// a tile takes its largest key first, so one lane reads the stored key and
// does the atomic only if its own is larger; a subgroup across tiles offers
// lane by lane. The random bits need no quality (owner): one multiply.
void offerSample(ivec2 px, float depth) {
    uvec2 tile = uvec2(px) / uvec2(gapTileW, gapTileH), local = uvec2(px) % uvec2(gapTileW, gapTileH);
    uint idx = ((local.y * gapTileW + local.x) ^ gapScramble(gapSeed)) & kIndexMask;
    uint ids = texelFetch(gb3, px, 0).r;
    uint item = ids >> 16u;  // the item id + 1 (gbuffer.h)
    // A visibility probe's pixel (its material's property, octree step 6e): the
    // only kind eligible for slot 0, and not eligible for slot 1.
    bool probe = (uint(materials[ids & 0xFFFFu].pbr.w) & 2u) != 0u;
    uint h = (uint(px.x) * 0x9E3779B1u ^ uint(px.y) * 0x85EBCA77u ^ gapSeed) * 0xC2B2AE3Du;
    h ^= h >> 15;
    uint t = tile.y * kGapTilesX + tile.x, first = t * kSamplesPerTile;
    bool oneTile = subgroupAllEqual(t);
    for (uint n = 0u; n < kSamplesPerTile; ++n) {
        uint r = n == 0u ? h >> 16u : h & 0xFFFFu;
        // Slot 0 takes probe pixels alone, slot 1 every other drawn pixel, so a
        // pixel is never offered to both. The subgroup's winner among the eligible
        // lanes in 32 bits (its random bits, then its lane, so no two lanes tie;
        // 0 for an ineligible lane); only it builds the 64-bit key and offers it.
        bool eligible = probe == (n == 0u);
        uint rank = eligible ? ((r << 16u) | gl_SubgroupInvocationID) : 0u;
        bool offer = eligible && (!oneTile || subgroupMax(rank) == rank);
        if (!offer) continue;
        // Its view distance, log-encoded (octree step 6a: depth = near / z).
        float z = kSampleNear / depth;
        uint q = uint(clamp(round((log2(z) - kSampleDepthLog2Lo) / (kSampleDepthLog2Hi - kSampleDepthLog2Lo) * float(kSampleDepthMax)),
                            0.0, float(kSampleDepthMax)));
        uint64_t key = (uint64_t(r) << kSampleRandomShift) | (uint64_t(q) << kSampleDepthShift) | (uint64_t(idx) << 16) | uint64_t(item);
        if (key > gapSeen[first + n]) atomicMax(gapSeen[first + n], key);
    }
}

// Whether a shown pixel lies within a pixel of px (the gaps view's dots).
bool nearShown(uint s, ivec2 px) {
    if (s == 0u) return false;
    ivec2 p = ivec2(int(s & 0xFFFFu) - 1, int(s >> 16));
    return max(abs(px.x - p.x), abs(px.y - p.y)) <= 1;
}
// The latest readback's picks and samples (two frames late): a gap pick and a
// slot 0 sample (the probes') yellow, a slot 1 sample (every other drawn
// pixel) cyan. False where there is none.
bool shownDot(ivec2 px, out vec3 dot) {
    uvec2 tile = uvec2(px) / uvec2(gapTileW, gapTileH);
    uint t = tile.y * kGapTilesX + tile.x;
    dot = vec3(1.0, 1.0, 0.0);
    if (nearShown(gapShown[t], px) || nearShown(gapShownSeen[t * kSamplesPerTile], px)) return true;
    dot = vec3(0.0, 1.0, 1.0);
    for (uint k = 1u; k < kSamplesPerTile; ++k)
        if (nearShown(gapShownSeen[t * kSamplesPerTile + k], px)) return true;
    return false;
}


layout(push_constant) uniform Push {
    mat4 invViewProj;  // clip → camera-relative position
    vec4 toLight;      // xyz = −L (unit, world space)
    vec4 sun;          // rgb = directional radiance
    vec4 background;   // rgb = linear background color
    float ambient;
    uint lightCount;
    uint flags;  // bit 0: the gaps view; bit 1: the heatmap
    float gapSlope;  // a gap candidate's ray drops more than this per unit across
} pc;

layout(location = 0) out vec4 outHDR;

// The heatmap's full scale (Renderer::kMaxPointLights) and ramp.
const float kMaxLights = 16.0;
#include "heat.glsl"

void main() {
    ivec2 px = ivec2(gl_FragCoord.xy);
    float d = texelFetch(gbDepth, px, 0).r;
    vec2 ndc = (vec2(px) + 0.5) / vec2(textureSize(gbDepth, 0)) * 2.0 - 1.0;
    if (d > 0.0 && gapTileW > 0u && gapTileH > 0u) offerSample(px, d);
    if (d <= 0.0) {  // reverse-Z: nothing drawn (cleared to 0)
        // A gap candidate: nothing drawn and the view ray below the horizon,
        // steeply enough to reach the 2D's lowest top within the view radius
        // (TerrainView::gapSlope; shallower, it may pass the far edge). The
        // ray through the near plane, camera-relative, z up.
        vec4 nearP = pc.invViewProj * vec4(ndc, 1.0, 1.0);
        vec3 ray = nearP.xyz / nearP.w;
        bool gap = -ray.z > pc.gapSlope * length(ray.xy);
        if (gap) {
            atomicAdd(gapCount, 1u);
            offerPick(px);
        }
        vec3 c = pc.background.rgb;
        if ((pc.flags & 1u) != 0u) {
            if (gap) c = vec3(1.0, 0.0, 1.0);
            vec3 dot;
            if (shownDot(px, dot)) c = dot;
        }
        outHDR = vec4(c, 1.0);
        return;
    }
    vec3 albedo = texelFetch(gb0, px, 0).rgb;
    vec3 n = octDecode(texelFetch(gb1, px, 0).rg);
    vec4 m = texelFetch(gb2, px, 0);  // roughness, metallic, reflectance
    vec4 p = pc.invViewProj * vec4(ndc, d, 1.0);
    vec3 pos = p.xyz / p.w;  // camera at the origin
    vec3 v = normalize(-pos);

    // Ambient: a crude stand-in for image-based light (none until IBL) —
    // diffuse color plus F0 as the specular response.
    vec3 color = materials[texelFetch(gb3, px, 0).r & 0xFFFFu].emissive.rgb * albedo;  // the material id (gbuffer.h)
    color += pc.ambient * (albedo * (1.0 - m.g) + fresnelF0(albedo, m.g, m.b));
    color += shadePbr(n, v, pc.toLight.xyz, albedo, m.r, m.g, m.b) * pc.sun.rgb;

    float covered = 0.0;
    for (uint i = 0u; i < pc.lightCount; ++i) {
        vec3 toL = lights[i].posRadius.xyz - pos;
        float dist = length(toL);
        float r = lights[i].posRadius.w;
        if (dist >= r) continue;
        covered += 1.0;
        color += shadePbr(n, v, toL / dist, albedo, m.r, m.g, m.b) * lights[i].color.rgb *
                 lightFalloff(1.0, dist, r);
    }
    if ((pc.flags & 1u) != 0u) {
        vec3 dot;
        if (shownDot(px, dot)) color = dot;
    }
    if ((pc.flags & 2u) != 0u && covered > 0.5) color = mix(color, heat(clamp(covered / kMaxLights, 0.0, 1.0)), 0.6);
    outHDR = vec4(color, 1.0);
}
