#pragma once
// A material pass's fixed-function state in native terms (render/draw_state.h): what the original's per-layer setup
// asks for, expressed directly as blend factors, tests and sampler state.
//
//   LAYER::SetRenderBlendState 0x4e18c0   SHADER::BLENDTYPE (0..0x12) -> the blend equation, the alpha test and its
//                                         reference (LAYER +0x38 x 128, minus one when positive), the constant
//                                         factor (LAYER +0x44, same rounding); depth compared "greater or equal" when
//                                         the display asks for the depth test (3D), else always
//   LAYER::Render 0x4e1f30                the layer's texture: bilinear magnification, the minifying filter of the
//                                         texture (LAYER +0x48), its mip levels, the level choice from L (+0x50) and K
//                                         (+0x4e); wrap from the layer flags (0x2 U, 0x4 V: repeat, else clamp), the
//                                         texel's alpha unless flag 0x80; render textures (flag 0x8000: the lightmap
//                                         pass) bilinear magnification, nearest minification, no mip levels, repeat
// The equation per blend type (Cs source, Cd destination, As source alpha, Ad destination alpha, F the constant):
//   0 Cs As + Cd (1 - As), test >        1 Cs F(1.0), test >=          2 Cs Ad + Cd (1 - Ad)
//   3 Cs As + Cd, test >                 4 Cs Ad + Cd                  5 Cs F, test >=
//   6 Cs F + Cd, test >=                 7 Cs F + Cd (1 - F), test >=  8 Cd As, test >=
//   9 Cd - Cs As, test >                 10 Cs (1 - As) + Cd As, test > 11 Cd F - Cs F, test >
//   12 Cs + Cd As, test >                13 Cs As, test >=             14 Cd F (destination alpha test)
//   15 as 0, failing pixels still write colour                         16 Cs + Cd F
//   17 Cd - Cs                           18 Cs + Cd
#include <cstdint>

#include "render/display_list.h"

namespace fsw::scene {

// LAYER's float -> 8-bit conversion of AREF / FIX: (int)(v * 128), minus one when positive (1.0 -> 0x7f)
int AlphaFromFloat(float v);

struct PassBlend {
    bool known = false;  // false: the type leaves the state alone (the frame's defaults apply)
    render::BlendDesc blend;  // enable = true; the caller applies the pass's alpha-blend switch
    render::CompareOp alphaTest = render::CompareOp::Always;
    uint8_t alphaRef = 0;
    render::AlphaFail alphaFail = render::AlphaFail::Keep;
    render::CompareOp depthTest = render::CompareOp::Always;
};
// `depthTest`: the display's depth test switch (the 3D scene: on)
PassBlend BlendTypeState(int blendType, float alphaRef, float fix, bool depthTest);

// A texture as the scene's materials use it (the importer fills it): the stored image in the render texture store
// and the sampling the material asks for
struct TextureSampling {
    int levels = 1;  // mip levels present
    int filter = 5;  // minifying filter: 0 nearest, 1 linear, 2 nearest + nearest level, 3 nearest + linear between
                     // levels, 4 linear + nearest level, 5 linear + linear between levels
    int l = 0;       // the level choice's scale 2^L
    int k = 0;       // its offset in 1/16 levels (signed)
    bool gradients = false;
};

enum LayerFlag : uint16_t {
    kLayerRepeatU = 0x2, kLayerRepeatV = 0x4, kLayerAlphaBlend = 0x100, kLayerNoTextureAlpha = 0x80,
    kLayerNoFog = 0x800, kLayerRenderTexture = 0x8000,
};
// The texture part of a pass state (texFunc modulate, texAlpha, sampler, mip level choice)
void LayerTexture(const TextureSampling& t, uint16_t layerFlags, render::DrawState* s);

}  // namespace fsw::scene
