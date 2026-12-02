#pragma once
// Sample grids and node data (world/octave-pyramid; versions.md v0.2.11
// step d). A grid holds one field's composed samples at a spacing, on the
// world lattice of that spacing (sample positions are multiples of it), with
// an apron of samples outside its node's box for the interpolation kernel.
// Node data is a node's grids, const once made (world/octave-pyramid: node
// grids are const in the type system; vectors, never plain pointers).

#include <array>
#include <cstdint>
#include <vector>

#include "cartographer/request.h"
#include "cartographer/seed_keys.h"

namespace cartographer {

// The apron: samples beyond the box on each side, the reach of the 4-point
// Dubuc–Deslauriers kernel (world/octave-pyramid).
inline constexpr int kApronSamples = 2;

class Grid {
public:
    // `origin` is the world position of sample (0, 0, 0); n[2] is 1 for 2D.
    Grid(std::array<std::int64_t, 3> origin, std::int64_t spacing, std::array<int, 3> n, std::vector<float> values);

    const std::array<std::int64_t, 3>& origin() const { return origin_; }
    std::int64_t spacing() const { return spacing_; }
    const std::array<int, 3>& size() const { return n_; }
    bool is3D() const { return n_[2] > 1; }
    float at(int i, int j, int k = 0) const {
        return values_[static_cast<std::size_t>(i) +
                       static_cast<std::size_t>(n_[0]) * (static_cast<std::size_t>(j) + static_cast<std::size_t>(n_[1]) * static_cast<std::size_t>(k))];
    }
    const std::vector<float>& values() const { return values_; }
    // The world position of sample (i, j, k).
    std::array<std::int64_t, 3> position(int i, int j, int k = 0) const {
        return {origin_[0] + i * spacing_, origin_[1] + j * spacing_, origin_[2] + k * spacing_};
    }
    // The block of this grid starting at sample `start` with n samples a side.
    Grid block(std::array<int, 3> start, std::array<int, 3> n) const;
    bool operator==(const Grid&) const = default;

private:
    std::array<std::int64_t, 3> origin_;
    std::int64_t spacing_;
    std::array<int, 3> n_;
    std::vector<float> values_;  // x fastest, then y, then z
};

// The samples per axis of a node's grid below the roots: N = 64, plus the
// far edge, plus the apron on both sides.
inline constexpr int kNodeGridSamples = kGridSamples + 1 + 2 * kApronSamples;

struct FieldGrid {
    std::uint32_t field;
    Grid grid;
};

// A node's composed fields. A root holds its own grids (the 2D fields at a
// spacing of 1,024, the regional 3D field at 4,096); a node below holds every
// 2D field at its spacing on its footprint, and a cube node the 3D noise on
// its box too.
class NodeData {
public:
    NodeData(NodeBox box, std::vector<FieldGrid> fields) : box_(box), fields_(std::move(fields)) {}
    NodeData(NodeData&&) = default;
    NodeData& operator=(NodeData&&) = default;
    NodeData(const NodeData&) = delete;
    NodeData& operator=(const NodeData&) = delete;

    const NodeBox& box() const { return box_; }
    const std::vector<FieldGrid>& fields() const { return fields_; }
    const Grid* field(std::uint32_t id) const {
        for (const FieldGrid& f : fields_)
            if (f.field == id) return &f.grid;
        return nullptr;
    }
    std::size_t bytes() const;

private:
    NodeBox box_;
    std::vector<FieldGrid> fields_;
};

}  // namespace cartographer
