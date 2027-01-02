#include "voxel_ao.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vec2.hpp>

#include "packed_quad.h"

namespace voxel_ao_shader {  // the shaders' own code (named: external linkage, so nothing unused warns)
using namespace glm;
#include "variants.glsl"
#include "voxel_ao.glsl"
}  // namespace voxel_ao_shader
namespace shader = voxel_ao_shader;

namespace {
std::uint32_t word(const std::vector<std::uint64_t>& v, std::size_t i) { return static_cast<std::uint32_t>(v[i >> 1] >> (32 * (i & 1))); }
void setWord(std::vector<std::uint64_t>& v, std::size_t i, std::uint32_t w) {
    const unsigned shift = static_cast<unsigned>(32 * (i & 1));
    v[i >> 1] = (v[i >> 1] & ~(std::uint64_t{0xFFFFFFFFu} << shift)) | std::uint64_t{w} << shift;
}
}  // namespace

namespace voxel_ao {

void setMasks(WorldMesh& m, const std::function<bool(glm::ivec3)>& occludes) {
    m.ao.clear();
    const std::size_t n = m.quads.size();
    std::vector<std::uint32_t> offsets(n, shader::kNoAo);
    std::vector<std::uint8_t> bytes;
    for (std::size_t i = 0; i < n; ++i) {
        const quad::Quad q = quad::unpack(m.quads[i]);
        const int f = static_cast<int>(q.face);
        glm::ivec3 normal(0);
        normal[f / 2] = (f & 1) == 0 ? 1 : -1;
        const glm::ivec3 r = shader::variantFaceRight(normal), u = shader::variantFaceUp(normal);
        const std::size_t start = bytes.size();
        bool any = false;
        for (int b = 0; b < q.h; ++b)
            for (int a = 0; a < q.w; ++a) {
                glm::ivec3 cell = q.cell;
                cell[quad::kBitAxis[f]] += a;
                cell[quad::kRowAxis[f]] += b;
                const glm::ivec3 front = cell + normal;
                std::uint32_t around = 0;
                for (int bb = -1; bb <= 1; ++bb)
                    for (int aa = -1; aa <= 1; ++aa)
                        if ((aa != 0 || bb != 0) && occludes(front + aa * r + bb * u)) around |= 1u << ((aa + 1) + 3 * (bb + 1));
                bytes.push_back(static_cast<std::uint8_t>(shader::maskFromAround(around)));
                any = any || around != 0;
            }
        if (any) offsets[i] = static_cast<std::uint32_t>(start);
        else bytes.resize(start);  // an unoccluded quad: no bytes, no loads
    }
    if (bytes.empty()) return;
    const std::size_t words = n + (bytes.size() + 3) / 4;
    m.ao.assign((words + 1) / 2, 0);
    for (std::size_t i = 0; i < n; ++i) setWord(m.ao, i, offsets[i]);
    for (std::size_t k = 0; k < bytes.size(); ++k) {
        const std::size_t w = n + k / 4;
        setWord(m.ao, w, word(m.ao, w) | std::uint32_t{bytes[k]} << (8 * (k % 4)));
    }
}

std::uint32_t mask(const WorldMesh& m, std::size_t quad, int a, int b) {
    if (m.ao.empty()) return 0;
    const std::uint32_t offset = word(m.ao, quad);
    if (offset == shader::kNoAo) return 0;
    const quad::Quad q = quad::unpack(m.quads[quad]);
    const std::size_t k = offset + static_cast<std::size_t>(b * q.w + a);
    return shader::aroundFromMask(word(m.ao, m.quads.size() + k / 4) >> (8 * (k % 4)) & 0xFFu);
}

}  // namespace voxel_ao
