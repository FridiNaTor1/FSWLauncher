#pragma once
#include "main/scene_pak.h"

namespace fsw::pc {
namespace handheld { struct Reader; }
// Preserve every indexed triangle and face normal while sharing identical skin inputs.
void compactShadow(scene::ShadowVolumeGeometry& volume);
ScenePakResult buildScene(const Pak& pak, scene::Scene& sc, bool withTextures, bool addRoots,
                          handheld::Reader* prepared = nullptr);
}  // namespace fsw::pc
