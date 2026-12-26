#pragma once
#include "main/scene_pak.h"
#include <span>

namespace fsw::game { struct LevelOccluder; }
namespace fsw::pc {
namespace handheld { struct Reader; }
struct BodySlot {
    int nearNode, middleNode;
    uint32_t indices;
};
std::vector<BodySlot> bodySlots(const scene::Scene& sc, std::span<const uint32_t> omitted, bool matchMaterials);
// Preserve every indexed triangle and face normal while sharing identical skin inputs.
void compactShadow(scene::ShadowVolumeGeometry& volume);
ScenePakResult buildScene(const Pak& pak, scene::Scene& sc, bool withTextures, bool addRoots,
                          handheld::Reader* prepared = nullptr,
                          std::vector<game::LevelOccluder>* drawBoxes = nullptr);
}  // namespace fsw::pc
