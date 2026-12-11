// The frame's draw items (v0.2.16 c1; src/renderer_internal.h's GpuItem,
// which defines the layout): one per item drawn, read by the vertex shaders
// at gl_InstanceIndex (each indirect command's firstInstance is its item),
// so nothing is pushed per item. The including shader enables
// GL_EXT_buffer_reference and GL_EXT_buffer_reference_uvec2.

struct DrawItem {
    ivec4 cell;        // xyz: the mesh origin's cell; w: the item's flags (gbuffer_body.glsl)
    vec4 frac;         // xyz: the origin's offset within that cell (its sink included); w: the cell size, units
    uvec2 address[6];  // its arrays (opaque, translucent, cutout quads; surface appearances, vertices; unused)
};
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer DrawItems { DrawItem items[]; };

// The camera-relative position of an item's origin: the cells' difference in
// integers (exact), then the fractions (owner, 2026-12-09: f64 never reaches
// the GPU; the camera's cell and fraction are pushed once a pass).
vec3 itemOrigin(DrawItem it, ivec4 cameraCell, vec4 cameraFrac) {
    return vec3(it.cell.xyz - cameraCell.xyz) + (it.frac.xyz - cameraFrac.xyz);
}
