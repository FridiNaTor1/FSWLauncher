#pragma once
#include <array>
#include <cstdint>
#include <vector>

namespace fsw::render {

// Inputs to shadow.vp. The vertex and the three points defining its face
// are indices into the same block of skinned world positions. The first
// nine rows hold the view, projection and light direction.
struct VolumeStream {
    using Row = std::array<float, 4>;
    using Corner = std::array<uint16_t, 4>;
    static constexpr unsigned firstPoint = 9, capacity = 1024;
    std::vector<Corner> corners;
    std::vector<uint16_t> indices;
};

}  // namespace fsw::render
