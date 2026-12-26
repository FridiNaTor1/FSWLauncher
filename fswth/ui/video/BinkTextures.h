#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroSurface.h"

namespace fswth {

// The picture of a movie. The original had the luma and the two colour planes in three textures, twice, and mixed them
// in the pixel program; here the decoder (engine/media/bink.h) hands out finished pixels.
class BinkTextureSet {
public:
    BinkTextureSet();
    ~BinkTextureSet();
    static bool Init();
    bool Create(uint32_t width, uint32_t height);
    void Release();
    void SetPicture(const uint32_t *pixels);
    void SetPlanes(const uint8_t *planes);  // Movie::planes
    void DrawTextures(uint32_t width, uint32_t height, float x_offset, float y_offset, float x_scale, float y_scale);

    XBSurface *_pSurface;
    ZeroTexGroup _TexGroup;
    static ZeroMaterial *s_pMovieMtl;
};

}  // namespace fswth
