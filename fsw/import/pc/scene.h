#pragma once
#include "main/scene_pak.h"

namespace fsw::pc {
ScenePakResult buildScene(const Pak& pak, scene::Scene& sc, bool withTextures, bool addRoots);
}  // namespace fsw::pc
