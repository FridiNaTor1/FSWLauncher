#pragma once
#include "platform/gxm_texture.h"
#include <psp2/gxm.h>
#include <array>

namespace fsw::gxm {

struct Texture {
    SceGxmTexture handle{};
    uint64_t version = 0;
    unsigned bits = 0;
    // The smallest texel alpha any level holds, as draw.fp sees it
    // (0..255; 1555 texels 0 or 128): lets an alpha test that cannot
    // fail run without discard.
    unsigned minAlpha = 0, maxAlpha = 255;
    // Texel alpha 0..255 stands for 0..1 (a PC / Xbox level's UBC blocks): draw.fp scales it to the GS's 0..128.
    bool fullAlpha = false;
};

struct Mesh {
    const void* vertices = nullptr;
    const void* indices = nullptr;
    unsigned stride = 0;
    SceGxmIndexFormat format = SCE_GXM_INDEX_FORMAT_U16;
    // Absolute position maxima across all rigid slots, fourth lane unused.
    std::array<float, 4> extent{};
    bool hasLighting = false;
    // RGBA colour streams only: the lowest and highest alpha, the highest colour channel.
    uint8_t minAlpha = 0, maxAlpha = 255, maxColour = 255;
    uint64_t version = 0;
};

// [vita] swizzle_textures (default 1): upload power-of-two static
// textures in the GPU's swizzled layout (Swizzle in gxm_texture.h;
// the self-test checks that layout on the console). 0: linear.
inline bool swizzleTextures = true;
// Lifetime is bounded by the GXM context and the stores. Call prepare
// outside a scene, before submitting draws from the shown list. Memory a
// queued frame may read is released once frame `completed` has finished.
class Resources {
public:
    explicit Resources(SceGxmContext* context);
    Resources(const Resources&) = delete;
    Resources& operator=(const Resources&) = delete;
    ~Resources();
    bool prepare(const render::DisplayList& list, render::TextureStore& textures, render::MeshStore& meshes,
                 unsigned completed, unsigned frame);
    // What the stores have destroyed leaves GPU memory now, not with the next picture. The GPU must be idle.
    void releaseDestroyed(render::TextureStore& textures, render::MeshStore& meshes);
    const Texture* texture(render::TextureId id) const;
    // One texture now, outside a scene (TextureStore::uploadNow).
    bool upload(render::TextureStore& textures, render::TextureId id);
    const Mesh* mesh(render::MeshBufferId id) const;
    const void* lighting(const render::MeshDrawRef& ref, const render::DisplayList::MeshBinding* rows) const;
    void warmLighting(std::span<const render::MeshDrawRef> misses, const render::DisplayList::MeshBinding* rows);

private:
    struct State;
    State* state;
};

}  // namespace fsw::gxm
