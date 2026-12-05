#version 460
// The haze's blur (v0.2.15 step a): a dual-Kawase downsample (Bjørge,
// SIGGRAPH 2015), the source at twice this target's size, bilinear: the
// centre ×4 and four diagonal taps a source texel out, over 8.

layout(set = 0, binding = 0) uniform sampler2D source;
layout(push_constant) uniform Push {
    vec2 texel;  // one source texel, in UV
} pc;

layout(location = 0) out vec4 outColor;

void main() {
    vec2 uv = gl_FragCoord.xy * 2.0 * pc.texel;  // this pixel's centre in the source
    vec2 d = pc.texel;
    vec3 c = texture(source, uv).rgb * 4.0;
    c += texture(source, uv - d).rgb;
    c += texture(source, uv + d).rgb;
    c += texture(source, uv + vec2(d.x, -d.y)).rgb;
    c += texture(source, uv - vec2(d.x, -d.y)).rgb;
    outColor = vec4(c / 8.0, 1.0);
}
