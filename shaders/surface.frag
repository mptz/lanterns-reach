#version 460
#extension GL_GOOGLE_include_directive : require
// A far surface's G-buffer output (versions.md v0.2.15 step c; owner,
// 2026-12-05: ordinary shading first): the smooth normal and the top
// block's average colour (its texture's coarsest mip), through the
// lighting pass as any opaque face.
#include "common.glsl"
#include "material.glsl"

layout(set = 0, binding = 0) uniform sampler2DArray blockTextures;
layout(set = 0, binding = 1, std430) readonly buffer Materials { Material materials[]; };

layout(location = 0) in vec3 inNormal;
layout(location = 1) flat in uint inLayer;
layout(location = 2) flat in uint inMaterial;

layout(location = 0) out vec4 outGB0;  // albedo (sRGB target), A = 1
layout(location = 1) out vec2 outGB1;  // octahedral normal
layout(location = 2) out vec4 outGB2;  // roughness, metallic, reflectance, A: no boundary face
layout(location = 3) out uint outGB3;  // material id

void main() {
    Material m = materials[inMaterial];
    vec3 albedo = textureLod(blockTextures, vec3(0.5, 0.5, float(inLayer)), 32.0).rgb;
    outGB0 = vec4(albedo, 1.0);
    outGB1 = octEncode(normalize(inNormal));
    outGB2 = vec4(m.pbr.xyz, 0.0);
    outGB3 = inMaterial;
}
