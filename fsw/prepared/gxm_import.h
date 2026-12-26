#pragma once

#include "prepared/gxm.h"
#include "import/pc/scene.h"

namespace fsw::prepared {
// One forward pass from InitLevel to LoadMission. The stream and the
// source pak must stay alive until the converted scene has been read.
class GxmImport {
public:
    bool open(std::istream& file, Source source, const PakView& pak, bool converted);
    size_t remaining() const { return left; }
    bool next(vita::Texture& info, Buffer& bytes, unsigned limit, bool keepSwizzled,
              bool particleMips, ImageRef* ref = nullptr);
    ScenePakResult buildScene(scene::Scene& scene, bool withTextures,
                              std::vector<game::LevelOccluder>* boxes = nullptr);
    bool complete() const { return done; }

private:
    GxmLevel level;
    size_t left = 0;
    bool done = false;
    const pc::Pak* chapter = nullptr;
};
}  // namespace fsw::prepared
