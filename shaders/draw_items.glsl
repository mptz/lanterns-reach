// The draw items (v0.2.16 c1, c2; src/renderer.h's GpuItem, which defines
// the layout): one per render item, each indirect command's
// firstInstance naming its item, so nothing is pushed per item. The mesh
// pipelines take its fields as per-instance vertex attributes (fetched by
// the vertex fetch, measured cheaper on the HD 620 than loading them);
// the preview ghosts, whose pipeline has a vertex buffer of its own, read it
// through this buffer at gl_BaseInstance (uniform over a draw). The
// including shader enables GL_EXT_buffer_reference and
// GL_EXT_buffer_reference_uvec2.

struct DrawItem {
    ivec4 cell;        // xyz: the mesh origin's cell; w: the item's flags (gbuffer_body.glsl)
    vec4 frac;         // xyz: the origin's offset within that cell (its sink included); w: the cell size, units
    uvec2 address[6];  // its arrays (opaque, translucent, cutout quads; surface appearances, vertices, indices)
    uvec4 counts;      // the draw list's (draw_list.comp), and the rest of the entry
    uint rest[16];
};
layout(buffer_reference, std430, buffer_reference_align = 16) readonly buffer DrawItems { DrawItem items[]; };

// The camera-relative position of an item's origin: the cells' difference in
// integers (exact), then the fractions (owner, 2026-12-09: f64 never reaches
// the GPU; the camera's cell and fraction are pushed once a pass).
// Each field read alone (a vertex loads only what it uses, not the whole
// 160-byte item).
vec3 itemOrigin(ivec4 cell, vec4 frac, ivec4 cameraCell, vec4 cameraFrac) {
    return vec3(cell.xyz - cameraCell.xyz) + (frac.xyz - cameraFrac.xyz);
}
