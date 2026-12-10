#version 460
#extension GL_GOOGLE_include_directive : require
// A far surface's G-buffer output (versions.md v0.2.15 step c; owner,
// 2026-12-05: ordinary shading first): the smooth normal and the top
// blocks' average colour interpolated from the corners (surface.vert),
// through the lighting pass as any opaque face.
#include "common.glsl"
#include "material.glsl"

layout(set = 0, binding = 1, std430) readonly buffer Materials { Material materials[]; };

layout(location = 0) in vec3 inNormal;
layout(location = 1) in vec3 inAlbedo;
layout(location = 2) flat in uint inMaterial;
layout(location = 3) flat in uint inPick;  // drawn in a 3D tile (v0.2.16 b5)

layout(location = 0) out vec4 outGB0;  // albedo (sRGB target), A = 1
layout(location = 1) out vec2 outGB1;  // octahedral normal
layout(location = 2) out vec4 outGB2;  // roughness, metallic, reflectance, A: no boundary face; 7, a gap pick source (gbuffer_body.glsl)
layout(location = 3) out uint outGB3;  // material id

void main() {
    Material m = materials[inMaterial];
    outGB0 = vec4(inAlbedo, 1.0);
    outGB1 = octEncode(normalize(inNormal));
    outGB2 = vec4(m.pbr.xyz, inPick != 0u ? 7.0 / 255.0 : 0.0);
    outGB3 = inMaterial;
}
