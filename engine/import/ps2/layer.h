#pragma once
// MMI::LAYER (Bolt3d, 0xc0 bytes; LAYER::LAYER 0x3c69e0): one texture stage of a material. The port keeps the fields
// the GS register setup reads and ports the two functions that turn them into registers:
//   LAYER::SetRenderBlendState 0x4e18c0  SHADER::BLENDTYPE -> TEST_1 / ALPHA_1
//   LAYER::Render 0x4e1f30               the layer's texture -> TEX0_1 / TEX1_1 / CLAMP_1 / TEXA / MIPTBP1/2
// The original writes them into the scratchpad's GS state block (gState, 0x70000de8...); the port returns them.
// Textures are not placed in GS memory by the port: `vramBlock` is where the original would have put it (0 when
// the caller has no VRAM model), the native renderer binds the texture itself.
#include <cstdint>

#include "import/ps2/texture.h"

namespace MMI {

enum LayerFlags : uint16_t {
    LF_WRAP_U = 0x2,            // CLAMP WMS REPEAT (else CLAMP)
    LF_WRAP_V = 0x4,            // CLAMP WMT REPEAT
    LF_RENDER_TARGET = 0x8,     // samples the draw target (DISPLAY's TEXTURE, scratchpad 0x1178)
    LF_NO_TEXTURE_ALPHA = 0x80, // TEX0.TCC 0 (RGB)
    LF_NO_FB_ALPHA_MASK = 0x200,
    LF_FOG_COLOUR = 0x400,      // FOGCOL from the layer's colour
    LF_DEST_ALPHA_TEST = 0x1000,  // TEST.DATE
    LF_DYNAMIC = 0x8000,        // texture placed per frame (render textures)
};

struct LAYER {
    float colour[3] = {0, 0, 0};  // +0x00 (fog colour with LF_FOG_COLOUR)
    float alphaRef = 0;           // +0x38 TEST.AREF = alphaRef * 128 (see AlphaFromFloat)
    TEXTURE* texture = nullptr;   // *(+0x3c)[+0x42]: the current texture
    int16_t textureCount = 0;     // +0x40
    float fix = 0;                // +0x44 ALPHA.FIX = fix * 128
    int filter = 5;               // +0x48 TEX1.MMIN
    uint16_t flags = 0;           // +0x4c
    int16_t k = 0;                // +0x4e TEX1.K
    uint8_t l = 0;                // +0x50 TEX1.L
};

// (int)(v * 128) minus one when positive, as the original rounds AREF / FIX (1.0 -> 0x7f).
int64_t AlphaFromFloat(float v);

// SHADER::BLENDTYPE values (index of SetRenderBlendState's switch).
struct BlendRegs {
    bool set = false;  // false: the type leaves TEST / ALPHA alone
    uint64_t test = 0, alpha = 0;
};
// `ztst`: TEST.ZTST the display asks for (1 ALWAYS unless DISPLAY flag 4 / gRenderFlags: gDisplay+0x98).
BlendRegs SetRenderBlendState(const LAYER& layer, int blendType, int ztst = 1);

struct LayerRegs {
    bool textured = false;
    uint64_t tex0 = 0, tex1 = 0, clamp = 0;
    bool hasTexa = false;  // 16-bit types: TEXA.TA1 = TEXTURE::alpha
    uint64_t texa = 0;
    bool hasMiptbp1 = false, hasMiptbp2 = false;
    uint64_t miptbp1 = 0, miptbp2 = 0;
    bool hasFogcol = false;
    uint64_t fogcol = 0;
};
// LAYER::Render for a layer whose texture is resident at `vramBlock` (the static-texture path; flag 8 render-target
// sampling and flag 0x8000 dynamic textures give the fixed TEX1/CLAMP values of their branches).
// `fogEnabled`: DISPLAY flag 0x10 with fog on (gDisplay+0x88 bit 4 and the fog switch).
LayerRegs LayerRender(const LAYER& layer, uint32_t vramBlock, bool fogEnabled = false);

}  // namespace MMI
