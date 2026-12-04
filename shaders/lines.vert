#version 460
// Debug lines (the Right Alt overlays and light gizmos). Positions plus the
// pushed offset are camera-relative (rebased in f64 on the CPU: per-frame
// lines carry it in their positions, a static buffer via the offset),
// so the camera is at the origin here and scaling a position by (1 − bias) moves it toward the eye by a
// fixed fraction of its distance — a depth bias that keeps lines in front of
// the faces they lie on at any range without letting hidden lines show
// through.

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inColor;  // linear

layout(push_constant) uniform Push {
    mat4 viewProj;
    vec4 offsetBias;  // xyz: camera-relative origin of this line buffer; w: bias
} pc;

layout(location = 0) out vec3 outColor;

void main() {
    outColor = inColor;
    gl_Position = pc.viewProj * vec4((inPos + pc.offsetBias.xyz) * (1.0 - pc.offsetBias.w), 1.0);
}
