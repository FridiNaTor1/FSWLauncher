#pragma once
#include "scene/scene.h"

namespace fsw::scene {

// Run after the importers and sky have finished reading or editing
// texels. Successful uploads drop the source levels, so shared surfaces
// and textures already uploaded by the importer cost only a lookup.
// A failed upload leaves the image available to the usual draw path.
template<class Upload>
void PreloadTextures(const Scene& scene, Upload upload) {
    auto& store = render::Textures();
    store.prepareUploads(true);
    auto prepare = [&](const SceneTexture& surface) {
        const auto* image = store.get(surface.id);
        return !image || image->dynamic || image->levels.empty() || upload(surface.id);
    };
    if (!prepare(scene.lightmap)) return;
    for (const auto& surface : scene.textures)
        if (!prepare(surface)) return;
}

}  // namespace fsw::scene
