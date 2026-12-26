#pragma once
#include "scene/scene_math.h"
#include <cstdint>
#include <unordered_map>

namespace fsw::scene { class Scene; struct MeshGeometry; }
namespace fsw::game {
struct FingerRig {
    // Thumb metacarpal then four proximal phalanges, each with two
    // descendants and an end point. Stored in the mesh bind frame.
    scene::Vec3 joint[2][5][4]{};
    int mesh = -1;
#ifndef __vita__
    uint32_t uniform = 0;
    mutable int detail = -1, whole = -1;
#endif
};
using FingerSkins = std::unordered_map<int,FingerRig>;
uint32_t fingerKey(const scene::MeshGeometry& geometry);
void importFingers(scene::Scene& sc, FingerSkins& skins);
}
