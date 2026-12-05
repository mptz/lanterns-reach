#version 460
// The haze's blur (v0.2.15 step a): a dual-Kawase upsample, the source at
// half this target's size, bilinear: four taps two source texels out along
// the axes (weight 1) and four diagonal ones a texel out (weight 2), over 12.

layout(set = 0, binding = 0) uniform sampler2D source;
layout(push_constant) uniform Push {
    vec2 texel;  // one source texel, in UV
} pc;

layout(location = 0) out vec4 outColor;

void main() {
    vec2 uv = gl_FragCoord.xy * 0.5 * pc.texel;  // this pixel's centre in the source
    vec2 d = pc.texel;
    vec3 c = texture(source, uv + vec2(-2.0 * d.x, 0.0)).rgb;
    c += texture(source, uv + vec2(2.0 * d.x, 0.0)).rgb;
    c += texture(source, uv + vec2(0.0, -2.0 * d.y)).rgb;
    c += texture(source, uv + vec2(0.0, 2.0 * d.y)).rgb;
    c += texture(source, uv + vec2(-d.x, d.y)).rgb * 2.0;
    c += texture(source, uv + vec2(d.x, d.y)).rgb * 2.0;
    c += texture(source, uv + vec2(d.x, -d.y)).rgb * 2.0;
    c += texture(source, uv + vec2(-d.x, -d.y)).rgb * 2.0;
    outColor = vec4(c / 12.0, 1.0);
}
