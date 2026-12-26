#pragma once
// The materials' programs for the PS Vita are compiled ahead, all that the game can ask for (tests/program_list.cpp),
// and lie in one file. Here is the number each has in it: its constants side by side, the first in the lowest bits.
// tools/vita/th-shaders.py reads the two tables here to make a source of a number.
#include <array>
#include <cstdint>

#include "render/gpu.h"

namespace fswth::gxm_programs {

#include "fswth/libraries/graphic/graphicxb/shaders/zero_modes.h"

struct Field {
    const char *name;
    int bits;
};
inline constexpr Field VERTEX[] = {{"POSITION", 4}, {"COLOUR0", 5}, {"COLOUR1", 5}, {"SLOT0", 7}, {"SLOT1", 7}, {"SLOT2", 7},
        {"SLOT3", 7}, {"LIGHTS", 4}, {"FLAT", 3}, {"DISTANCE", 1}, {"SHADOW", 1}, {"AIR", 1}, {"PLACE", 1}};
inline constexpr Field PIXEL[] = {{"SLOT0", 6}, {"SLOT1", 6}, {"SLOT2", 6}, {"SLOT3", 6}, {"PIXEL", 5}, {"WITH", 18},
        {"ALPHATEST", 4}, {"FLAT", 3}, {"COLOUR0", 1}, {"COLOUR1", 1}, {"DISTANCE", 1}, {"SHADOW", 1},
        {"ALPHAZERO", 1}};
inline constexpr uint64_t IS_PIXEL = 1ull << 63;

template <size_t N>
constexpr uint64_t Pack(const Field (&fields)[N], const std::array<int, N> &values) {
    uint64_t key = 0;
    int at = 0;
    for (size_t i = 0; i < N; at += fields[i++].bits)
        key |= static_cast<uint64_t>(values[i] & ((1 << fields[i].bits) - 1)) << at;
    return key;
}

// The stage (+ 1) whose texture a pixel program reads as a direction, or 0. The Vita's textures have no normal maps:
// there such a stage gets the way they point on the whole, and the program is one that knows (its flat stage).
inline int NormalMap(int kind, int with, const int (&slot)[4]) {
    int stage = -1;
    switch (kind) {
    case PIXEL_AMBIENT:
        if (with & (WITH_SUN | WITH_SUN2))
            stage = with & (WITH_BUMP | WITH_BASE) ? 1 : 0;
        else if (with & WITH_BUMP)
            stage = 1;
        break;
    case PIXEL_LIT: {
        const int next = with & (WITH_SECOND | WITH_BLEND) ? 2 : 1;
        if (with & WITH_BUMP)
            stage = next;
        else if (with & WITH_SUN)
            stage = with & WITH_SECOND && !(with & WITH_POINT) ? 1 : next;
        break;
    }
    case PIXEL_REFLECTIVE: stage = with & WITH_SUN ? 2 : -1; break;
    case PIXEL_SPECULAR: case PIXEL_SKIN: stage = 1; break;
    case PIXEL_POINT_LIGHTS: stage = with >> WITH_POWER_SHIFT != 3 ? 0 : -1; break;
    case PIXEL_RAMP: stage = 0; break;
    case PIXEL_WHOLE: case PIXEL_LAMPS: stage = with & WITH_BUMP ? 3 : -1; break;
    default: break;
    }
    return stage >= 0 && slot[stage] >= SLOT_UV ? stage + 1 : 0;
}

// Whether its colour goes into the fog by the distance
inline bool HasDistance(int kind, int with) {
    switch (kind) {
    case PIXEL_TEXTURE: return !(with & WITH_CLEAR);
    case PIXEL_LIT: case PIXEL_REFLECTIVE: case PIXEL_SKY_FLAT: case PIXEL_WATER: case PIXEL_MIRROR:
    case PIXEL_SCATTERED: case PIXEL_VOXEL: case PIXEL_DECAL: return true;
    case PIXEL_WHOLE: case PIXEL_LAMPS: return !(with & WITH_NOTHING);
    default: return false;
    }
}

// Whether the vertices bring how much of it that is, as an exponent: it is as straight as the distance, as long as nobody
// uses a fog by the distance's square, and none of the game's levels does
inline bool HasAir(int kind, int with) {
    return HasDistance(kind, with) && (kind == PIXEL_TEXTURE || kind == PIXEL_LIT || kind >= PIXEL_WHOLE || (kind == PIXEL_WATER && !(with & WITH_BEHIND)));
}

// The numbers of the vertex and the pixel program for the constants of XBShader::GetProgram
inline std::array<uint64_t, 2> KeyOf(const fsw::gpu::ProgramInfo &info) {
    const auto &c = info.constants;  // position, two colours, four slots, lights; pixel, with, alpha test, flat stage; no fog
    if (c.size() < 12)
        return {};
    if (info.inputs.size() > 14)
        return {Pack(VERTEX, {c[0], 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0}), IS_PIXEL | Pack(PIXEL, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0})};
    const int slot[4] = {c[3], c[4], c[5], c[6]}, flat = NormalMap(c[8], c[9], slot), distance = HasDistance(c[8], c[9]);
    const auto kind = [](int s) { return s < SLOT_UV ? s : SLOT_UV; };  // which coordinates they are is the vertex program's
    return {Pack(VERTEX, {c[0], c[1], c[2], slot[0], slot[1], slot[2], slot[3], c[7], flat, distance, 0, HasAir(c[8], c[9]),
                    c[8] == PIXEL_LAMPS}),
            IS_PIXEL | Pack(PIXEL, {kind(slot[0]), kind(slot[1]), kind(slot[2]), kind(slot[3]), c[8], c[9], c[10] & 15, flat,
                               c[1] != 0, c[2] != 0, distance && !(c.size() > 12 && c[12]), 0, c[10] >> 4})};
}

// The vertex programs' inputs by location
inline constexpr const char *INPUTS[16] = {"inPosition", "inNormal", "inDiffuse", "inLight", "inTangent", "inBinormal", "inUv0",
        "inUv1", "inUv2", "inUv3", "inUv4", "inUv5", "inWeight", "inBone", "inWeight2", "inBone1"};

}  // namespace fswth::gxm_programs
