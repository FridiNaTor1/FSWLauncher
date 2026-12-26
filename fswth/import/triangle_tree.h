#pragma once
// The tree of boxes over a mesh's triangles that the physics uses (hkMoppBvTreeShape): the port's own, the same for every
// copy. The launcher builds those of the levels' static world, as "level.mopp" of a prepared level; without one the game does.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "import/xbox/bytes.h"

namespace fswth::import {
struct TriangleTree {
    static constexpr uint32_t kBuilder = 2;  // counts up when the tree or what it finds changes: part of the content number
    struct Box {
        float low[3], high[3];
        Box();  // empty
        void include(const float (&p)[3]);
        void include(const Box& b);
    };
    struct Node {
        Box box;
        int32_t left;   // children left and left + 1; a leaf: the first of `order`
        int32_t count;  // a leaf's triangles, 0 for an inner node
    };
    std::vector<Node> nodes;
    std::vector<uint32_t> order;

    // `triangles`: four numbers each, the fourth is not a vertex
    void build(const float* vertices, const uint16_t* triangles, size_t count);
    bool fits(size_t triangles) const;  // whole, and of a mesh of so many

private:
    void split(int32_t node, int32_t first, int32_t count, const std::vector<Box>& boxes);
};
static_assert(sizeof(TriangleTree::Node) == 32);

using LevelTrees = std::array<TriangleTree, 3>;  // of LevelCollision::world
std::vector<uint8_t> PackTrees(const LevelTrees& trees);
// False: something else (the original's file), or of another builder.
bool ReadTrees(fsw::import::xbox::Bytes data, LevelTrees& out);
}  // namespace fswth::import
