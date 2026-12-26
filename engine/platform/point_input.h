#pragma once
#include "scene/scene_math.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace fsw::input::point {
// The place in the level that the player points at in a headset, as his own cursors take it: an input like the mouse's
// pointer, rounded to 1/64 m. Nothing about the hand or the head goes with it. 0: he points at nothing.
constexpr uint64_t set = uint64_t(1) << 62;  // (bit 63 stays free: input_map.cpp tells it from the rifle's word by that)
constexpr float unit = 64;
inline uint64_t pack(scene::Vec3 p) {
    auto part = [](float v, int bits) {
        const long half = 1L << (bits - 1);
        return uint64_t(std::clamp(std::lround(v * unit), -half, half - 1) + half);
    };
    return set | part(p.x, 21) << 41 | part(p.z, 21) << 20 | part(p.y, 20);
}
inline scene::Vec3 place(uint64_t word) {
    auto part = [&](int shift, int bits) {
        return float(int32_t(word >> shift & ((1u << bits) - 1)) - (1 << (bits - 1))) / unit;
    };
    return {part(41, 21), part(0, 20), part(20, 21)};
}
inline bool valid(uint64_t word) { return !word || (word & set && !(word >> 63)); }
} // namespace fsw::input::point
