#pragma once
// Checking a world at idle (proposals/world-compatibility.md; versions.md
// v0.2.23 a): a digest of the data each node was made from, kept on the
// node while recording; the record of a world (its made nodes, in box
// order), for comparing two runs (tools/compare_worlds.py); and the checks
// of one tree in depth, from what nodes keep, too costly to run as we go.

#include <cstdint>
#include <string>
#include <vector>

#include "cartographer/grid.h"

// A digest of each part of a node's generated data (zero, and its flag
// false, where the part is absent): the classification as the Cartographer
// returned it (its content and whether it holds at full detail), the
// surface bounds, the Brick, the sampled fields, a column node's top.
struct NodeDataDigest {
    cartographer::Content content = cartographer::Content::Mixed;
    bool certain = false;
    std::uint64_t surface = 0, brick = 0, fields = 0, top = 0;
    bool hasBrick = false, hasFields = false, hasTop = false;
    bool operator==(const NodeDataDigest&) const = default;
};
NodeDataDigest digestOf(const cartographer::NodeData& d);
// The parts both have, compared (the compatibility rule: a part one lacks,
// a Brick a children request didn't build, says nothing); the name of the
// first that differs, or none.
const char* firstDifference(const NodeDataDigest& a, const NodeDataDigest& b);

// What a check of one tree found (Surveyor::checkWorld): failures (the run
// exits non-zero), findings (to look into: a margin too small, or caves
// once they exist), and measurements, each a line.
struct WorldReport {
    std::vector<std::string> failures, findings, measurements;
};
