// Slope normals for coarse blocks (slope_normal.h).

#include "slope_normal.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>

#include <glm/common.hpp>
#include <glm/vector_relational.hpp>

namespace slope {

std::uint32_t encode(const glm::dvec3& n) {
    const double l1 = std::abs(n.x) + std::abs(n.y) + std::abs(n.z);
    if (l1 == 0.0) return kNone;
    double ex = n.x / l1, ey = n.y / l1;
    if (n.z < 0.0) {
        const double fx = (1.0 - std::abs(ey)) * (ex >= 0.0 ? 1.0 : -1.0);
        const double fy = (1.0 - std::abs(ex)) * (ey >= 0.0 ? 1.0 : -1.0);
        ex = fx;
        ey = fy;
    }
    auto q = [](double e) { return static_cast<std::uint32_t>(std::clamp(std::lround(e * 7.0) + 8, 1L, 15L)); };
    return q(ex) << 4 | q(ey);
}

glm::dvec3 decode(std::uint32_t code) {
    const double ex = (static_cast<double>((code >> 4) & 15u) - 8.0) / 7.0;
    const double ey = (static_cast<double>(code & 15u) - 8.0) / 7.0;
    glm::dvec3 n(ex, ey, 1.0 - std::abs(ex) - std::abs(ey));
    const double t = std::clamp(-n.z, 0.0, 1.0);
    n.x -= t * (n.x >= 0.0 ? 1.0 : -1.0);
    n.y -= t * (n.y >= 0.0 ? 1.0 : -1.0);
    return n / std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
}

void Average::add(std::uint32_t code) {
    // Every code's unit direction, decoded once.
    static const std::array<glm::dvec3, 256> unit = [] {
        std::array<glm::dvec3, 256> t{};
        for (std::uint32_t c = 1; c < 256; ++c)
            if ((c >> 4) != 0 && (c & 15u) != 0) t[c] = decode(c);
        return t;
    }();
    if (code != kNone) sum_ += unit[code & 255u];
}

namespace {

constexpr int E = kChunkSize, P = E + 1;
static_assert(E == 64, "a row of cells is one 64-bit word");

// Filled cells (every state but air) as rows: bit x of rows[y + E·z].
std::vector<std::uint64_t> filledRows(const PaletteBrick<StateId>& brick, const StateTable& states, int extent = E) {
    std::vector<std::uint8_t> air(brick.entries(), 0);
    for (std::uint32_t e = 0; e < brick.entries(); ++e) air[e] = states.isAir(brick.entry(e)) ? 1 : 0;
    std::vector<std::uint64_t> rows(static_cast<std::size_t>(E * E), 0);
    if (extent < E) {  // cells only in the low extent³ corner (a coarse Brick's), the rest air
        for (int z = 0; z < extent; ++z)
            for (int y = 0; y < extent; ++y) {
                std::uint64_t bits = 0;
                const auto base = static_cast<std::uint32_t>((y + E * z) * E);
                for (int x = 0; x < extent; ++x) bits |= static_cast<std::uint64_t>(air[brick.indexAt(base + static_cast<std::uint32_t>(x))] ^ 1u) << x;
                rows[static_cast<std::size_t>(y + E * z)] = bits;
            }
        return rows;
    }
    thread_local std::vector<std::uint32_t> index(kBrickCells);
    brick.exportIndices(index.data());
    for (int r = 0; r < E * E; ++r) {
        std::uint64_t bits = 0;
        const std::uint32_t* idx = &index[static_cast<std::size_t>(r) * E];
        for (int x = 0; x < E; ++x) bits |= static_cast<std::uint64_t>(air[idx[x]] ^ 1u) << x;
        rows[static_cast<std::size_t>(r)] = bits;
    }
    return rows;
}

// Exposed cells of a row: filled with an empty neighbour inside the Brick
// (its neighbours aren't known: beyond its edge counts as filled).
std::uint64_t exposedRow(const std::vector<std::uint64_t>& rows, int y, int z) {
    auto row = [&](int yy, int zz) { return rows[static_cast<std::size_t>(yy + E * zz)]; };
    const std::uint64_t f = row(y, z);
    std::uint64_t empty = ~(f << 1 | 1u) | ~(f >> 1 | std::uint64_t{1} << 63);
    if (y > 0) empty |= ~row(y - 1, z);
    if (y < E - 1) empty |= ~row(y + 1, z);
    if (z > 0) empty |= ~row(y, z - 1);
    if (z < E - 1) empty |= ~row(y, z + 1);
    return f & empty;
}

}  // namespace

Field::Field(const PaletteBrick<StateId>& brick, const StateTable& states)
    : rows_(filledRows(brick, states)), sum_(static_cast<std::size_t>(P * P * P), 0) {
    // Summed occupancy, S(x, y, z) over cells below (x, y, z): any box's
    // count in eight reads. Built per row from a running count along x.
    for (int z = 1; z <= E; ++z)
        for (int y = 1; y <= E; ++y) {
            const std::uint64_t bits = rows_[static_cast<std::size_t>((y - 1) + E * (z - 1))];
            std::int32_t run = 0;
            for (int x = 1; x <= E; ++x) {
                run += static_cast<std::int32_t>((bits >> (x - 1)) & 1u);
                S(x, y, z) = run + S(x, y - 1, z) + S(x, y, z - 1) - S(x, y - 1, z - 1);
            }
        }
}

double Field::box(glm::ivec3 lo, glm::ivec3 hi, double& volume) const {
    lo = glm::clamp(lo, glm::ivec3(0), glm::ivec3(E));
    hi = glm::clamp(hi, glm::ivec3(0), glm::ivec3(E));
    if (hi.x <= lo.x || hi.y <= lo.y || hi.z <= lo.z) {
        volume = 0.0;
        return 0.0;
    }
    volume = static_cast<double>((hi.x - lo.x) * (hi.y - lo.y) * (hi.z - lo.z));
    return static_cast<double>(S(hi.x, hi.y, hi.z) - S(lo.x, hi.y, hi.z) - S(hi.x, lo.y, hi.z) - S(hi.x, hi.y, lo.z) + S(lo.x, lo.y, hi.z) +
                               S(lo.x, hi.y, lo.z) + S(hi.x, lo.y, lo.z) - S(lo.x, lo.y, lo.z));
}

glm::dvec3 Field::gradient(glm::ivec3 c) const {
    // Per axis: the filled share on the low side less the high side's (the
    // normal points toward empty), over the distance between the two
    // halves' centres (a missing half, at the Brick's edge, is the cell's
    // own slab).
    constexpr int R = kRadius;
    glm::dvec3 g(0.0);
    for (int a = 0; a < 3; ++a) {
        glm::ivec3 lo = c - glm::ivec3(R), hi = c + glm::ivec3(R + 1);
        glm::ivec3 loL = lo, hiL = hi, loH = lo, hiH = hi;
        hiL[a] = c[a];
        loH[a] = c[a] + 1;
        double vL = 0.0, vH = 0.0;
        double fL = box(loL, hiL, vL), fH = box(loH, hiH, vH);
        double cL = -0.5 * (1.0 + std::min(R, c[a])), cH = 0.5 * (1.0 + std::min(R, E - 1 - c[a]));
        if (vL == 0.0) {
            hiL[a] = c[a] + 1;
            loL[a] = c[a];
            fL = box(loL, hiL, vL);
            cL = 0.0;
        }
        if (vH == 0.0) {
            loH[a] = c[a];
            hiH[a] = c[a] + 1;
            fH = box(loH, hiH, vH);
            cH = 0.0;
        }
        g[a] = (vL > 0.0 && vH > 0.0 && cH > cL) ? (fL / vL - fH / vH) / (cH - cL) : 0.0;
    }
    return g;
}

std::uint32_t Field::code(glm::ivec3 c) const { return encode(gradient(c)); }

std::uint32_t Field::blockCode(glm::ivec3 coarse) const {
    glm::dvec3 g(0.0);
    for (int dz = 0; dz < 2; ++dz)
        for (int dy = 0; dy < 2; ++dy)
            for (int dx = 0; dx < 2; ++dx) g += gradient(2 * coarse + glm::ivec3(dx, dy, dz));
    return encode(g);
}

std::vector<std::uint8_t> ofBrick(const PaletteBrick<StateId>& brick, const StateTable& states) { return ofBrick(Field(brick, states)); }

std::vector<std::uint8_t> ofBrick(const Field& field) {
    std::vector<std::uint8_t> out(kBrickCells, 0);
    for (int z = 0; z < E; ++z)
        for (int y = 0; y < E; ++y)
            for (std::uint64_t exposed = exposedRow(field.rows(), y, z); exposed != 0; exposed &= exposed - 1) {
                const glm::ivec3 c(std::countr_zero(exposed), y, z);
                out[brickCellIndex(c.x, c.y, c.z)] = static_cast<std::uint8_t>(field.code(c));
            }
    return out;
}

std::vector<std::uint8_t> ofCoarse(const Field& fine, const PaletteBrick<StateId>& coarse, const StateTable& states) {
    std::vector<std::uint64_t> rows = filledRows(coarse, states, E / 2);
    std::vector<std::uint8_t> out(kBrickCells, 0);
    constexpr int H = E / 2, R = kRadius;
    // The corner's far side counts as filled, as the Brick's edge does
    // (exposedRow): a cell exposed only toward a neighbouring node (a boundary
    // wall) has no slope on any of the six sides, as in the fine mesh; before,
    // the air past the corner lit the three far sides' walls and not the near.
    for (int z = 0; z < E; ++z)
        for (int y = 0; y < E; ++y) {
            std::uint64_t& r = rows[static_cast<std::size_t>(y + E * z)];
            r = (y >= H || z >= H) ? ~std::uint64_t{0} : (r | ~((std::uint64_t{1} << H) - 1));
        }
    // A block's code is its 8 fine cells' gradients summed (Field::blockCode).
    // Away from the Brick's edges (no box clamped) the 8 boxes per side differ
    // only by the cell's offset in the block, with the same volume and the same
    // distance between the halves' centres, so the sum is one difference of
    // summed box counts: each box's 8 corners a 2×2×2 sum of the summed
    // table (Q), so the same 384 reads as the 8 gradients but integer adds, no
    // clamps, and one division per axis where they take 24. (Keeping the Q
    // computed, for the corners neighbouring blocks share, measured no faster.) The same gradient up to the order of the
    // floating-point sum; edge blocks keep blockCode. (A table of Q built whole
    // for each Brick cost more than it saved: about 1.5 ms.)
    // Q(x, y, z): S summed over (x..x+1, y..y+1, z..z+1), read where needed.
    auto at = [&](int x, int y, int z) {
        return static_cast<std::int64_t>(fine.S(x, y, z)) + fine.S(x + 1, y, z) + fine.S(x, y + 1, z) + fine.S(x + 1, y + 1, z) + fine.S(x, y, z + 1) +
               fine.S(x + 1, y, z + 1) + fine.S(x, y + 1, z + 1) + fine.S(x + 1, y + 1, z + 1);
    };
    // The 8 cells' boxes summed: a box (lo, hi) of the block's first cell, by Q.
    auto boxes = [&](glm::ivec3 lo, glm::ivec3 hi) {
        return at(hi.x, hi.y, hi.z) - at(lo.x, hi.y, hi.z) - at(hi.x, lo.y, hi.z) - at(hi.x, hi.y, lo.z) + at(lo.x, lo.y, hi.z) + at(lo.x, hi.y, lo.z) +
               at(hi.x, lo.y, lo.z) - at(lo.x, lo.y, lo.z);
    };
    const double volume = static_cast<double>(R * (2 * R + 1) * (2 * R + 1)), span = 1.0 + R;
    for (int z = 0; z < H; ++z)
        for (int y = 0; y < H; ++y)
            for (std::uint64_t exposed = exposedRow(rows, y, z) & ((std::uint64_t{1} << H) - 1); exposed != 0; exposed &= exposed - 1) {
                const glm::ivec3 c(std::countr_zero(exposed), y, z);
                const glm::ivec3 first = 2 * c;
                const bool interior = glm::all(glm::greaterThanEqual(first, glm::ivec3(R))) && glm::all(glm::lessThanEqual(first + 1, glm::ivec3(E - 1 - R)));
                if (!interior) {
                    // Every box of the 8 cells' gradients lies in the block's
                    // reach; all of it filled (a buried node's wall at the
                    // Brick's edge, drawn), each gradient is 0, the code none.
                    double v = 0.0;
                    const double filled = fine.box(first - glm::ivec3(R), first + glm::ivec3(R + 2), v);
                    out[brickCellIndex(c.x, c.y, c.z)] = static_cast<std::uint8_t>(filled == v ? kNone : fine.blockCode(c));
                    continue;
                }
                glm::dvec3 g(0.0);
                for (int a = 0; a < 3; ++a) {
                    glm::ivec3 lo = first - glm::ivec3(R), hi = first + glm::ivec3(R + 1);
                    glm::ivec3 hiL = hi, loH = lo;
                    hiL[a] = first[a];
                    loH[a] = first[a] + 1;
                    const std::int64_t fL = boxes(lo, hiL), fH = boxes(loH, hi);
                    g[a] = static_cast<double>(fL - fH) / (volume * span);
                }
                out[brickCellIndex(c.x, c.y, c.z)] = static_cast<std::uint8_t>(encode(g));
            }
    return out;
}

}  // namespace slope
