// The depth pyramid's footprints (v0.2.16 c4; owner, 2026-12-11: unpadded,
// any ratio at level 0), along one axis: between a level S texels across and
// the level D across above it (D ≤ S), texel i above covers texels
// hizFirst..hizLast below, and texel p below lies under texel hizAbove
// above, whose footprint contains it. Footprints overlap where S/D is not
// whole; every texel below is covered. Valid GLSL and valid C++ (inside a
// namespace that does `using namespace glm;`), so hiz.comp, occlusion.comp
// and the tests share it. Sizes below 2¹⁵, so no product overflows.
int hizFirst(int i, int S, int D) { return (i * S) / D; }
int hizLast(int i, int S, int D) { return min(((i + 1) * S + D - 1) / D - 1, S - 1); }
int hizAbove(int p, int S, int D) { return min((p * D) / S, D - 1); }
