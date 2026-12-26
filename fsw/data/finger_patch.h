#pragma once
#include <cstdint>
#include <span>
#include <vector>

namespace fsw::finger {
inline constexpr char path[]="patches/fingers.fsh";
// A corner of the triangles in their order. Every vertex at its place has the same weights.
struct Weight { uint16_t corner; uint8_t side, blend; };
struct Table { uint32_t key; std::span<const Weight> weights; };
#include "data/finger_tables.inc"

// FSH2 stores the CRC of the corners' positions and sparse weights. Keep a built-in copy for loose discs and
// installs made before the patch. (FSH1 went by the numbers of the vertices, which a prepared level changes.)
inline std::vector<uint8_t> package() {
    std::vector<uint8_t> out{'F','S','H','2'};
    auto word=[&](uint32_t n) { out.push_back(uint8_t(n)); out.push_back(uint8_t(n>>8)); };
    for (const auto& t:tables) {
        word(t.key);
        word(t.key>>16);
        word(uint32_t(t.weights.size()));
        for (auto w:t.weights) {
            word(w.corner);
            out.push_back(w.side);
            out.push_back(w.blend);
        }
    }
    return out;
}
}
