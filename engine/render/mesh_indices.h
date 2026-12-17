#pragma once
#include "render/mesh_uniforms.h"
#include <algorithm>
#include <bit>
#include <cstring>
#include <vector>

namespace fsw::render {

// Adjacent strips often repeat complete vertices. Compact one immutable
// drawable before sharing geometry between colour streams. Keep the first
// occurrence in source order, including unreferenced positions used for
// bounds. Triangle order and the offsets of all index runs stay intact.
inline bool CompactMeshVertices(std::vector<MeshVertex>& vertices, std::vector<uint32_t>& colours,
                                std::vector<uint32_t>& indices) {
    if (vertices.size() != colours.size() ||
        std::any_of(indices.begin(), indices.end(), [&](uint32_t i) { return i >= vertices.size(); }))
        return false;
    if (vertices.size() > UINT16_MAX || indices.empty()) return true;

    std::vector<uint16_t> remap(vertices.size());
    uint16_t recent[256]{};
    unsigned kept = 0;
    for (unsigned i = 0; i < vertices.size(); ++i) {
        const auto& v = vertices[i];
        const uint32_t hash = std::bit_cast<uint32_t>(v.pos[0]) + 3 * std::bit_cast<uint32_t>(v.pos[1]) +
                              7 * std::bit_cast<uint32_t>(v.pos[2]) + colours[i];
        // Buckets hold one-based indices in the already compacted prefix.
        // Collisions can only lose a reuse opportunity.
        auto& candidate = recent[(hash * 2654435769u) >> 24];
        const unsigned other = candidate - 1u;
        if (candidate && colours[i] == colours[other] && !std::memcmp(&v, &vertices[other], sizeof(v))) {
            remap[i] = uint16_t(other);
            continue;
        }
        if (kept != i) {
            vertices[kept] = v;
            colours[kept] = colours[i];
        }
        remap[i] = uint16_t(kept++);
        candidate = uint16_t(kept);
    }
    if (kept != vertices.size()) {
        for (auto& ix : indices) ix = remap[ix];
        vertices.resize(kept);
        colours.resize(kept);
    }
    return true;
}

}  // namespace fsw::render
