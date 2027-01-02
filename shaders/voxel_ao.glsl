// Voxel ambient occlusion (render/voxel-ao; v0.2.45): the classic corner AO
// of a block face, computed per fragment from the cells in the layer in
// front of the face, so a greedy-merged quad gets each cell's own corners.
// Valid GLSL and valid C++ (with glm, inside a namespace that does `using
// namespace glm;`), like variants.glsl, so the shaders and the tests share
// one definition.
//
// `around`: the 8 cells around the front cell (the cell the face looks
// into) in the face's plane, bit (a + 1) + 3 (b + 1) for the cell at a·R +
// b·U (R, U the face frame's, variants.glsl; the centre, bit 4, unused),
// set where the cell occludes. `t`: the fragment's place on the face, 0 to
// 1 along R and along U.

// The light a corner keeps by how many of its three cells occlude (both
// sides: fully occluded, whatever the diagonal). Placeholders, by eye.
float aoLevel(uint n) { return n == 0u ? 1.0f : n == 1u ? 0.78f : n == 2u ? 0.6f : 0.45f; }

float voxelCornerAo(uint around, int a, int b) {
    uint side1 = (around >> uint((a + 1) + 3 * 1)) & 1u;        // a·R
    uint side2 = (around >> uint(1 + 3 * (b + 1))) & 1u;        // b·U
    uint corner = (around >> uint((a + 1) + 3 * (b + 1))) & 1u;  // a·R + b·U
    uint n = (side1 == 1u && side2 == 1u) ? 3u : side1 + side2 + corner;
    return aoLevel(n);
}

float voxelAo(uint around, vec2 t) {
    float c00 = voxelCornerAo(around, -1, -1), c10 = voxelCornerAo(around, 1, -1);
    float c01 = voxelCornerAo(around, -1, 1), c11 = voxelCornerAo(around, 1, 1);
    return mix(mix(c00, c10, t.x), mix(c01, c11, t.x), t.y);
}

// A mesh's AO masks (render/voxel-ao; voxel_ao.h): 32-bit words, first one
// per opaque quad (its cells' masks' first byte in the mask bytes, or
// kNoAo where no cell of the quad is occluded at all), then the mask
// bytes, four a word, a quad's cells row by row (its row axis), each row
// along its bit axis (packed_quad.h).
const uint kNoAo = 0xFFFFFFFFu;
// A mask byte holds the 8 cells around without the centre's bit 4: `around`
// as voxelAo takes it, from the byte, and the byte from it.
uint aroundFromMask(uint m) { return (m & 15u) | ((m & 240u) << 1u); }
uint maskFromAround(uint around) { return (around & 15u) | ((around >> 1u) & 240u); }
