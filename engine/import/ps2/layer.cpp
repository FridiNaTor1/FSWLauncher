#include "import/ps2/layer.h"

namespace MMI {

int64_t AlphaFromFloat(float v) {
    const int i = int(v * 128.0f);
    return int64_t(i - (i > 0 ? 1 : 0));
}

BlendRegs SetRenderBlendState(const LAYER& layer, int blendType, int ztst) {
    BlendRegs r;
    const int64_t fix = AlphaFromFloat(layer.fix);
    const int64_t aref = AlphaFromFloat(layer.alphaRef);
    const uint64_t z = uint64_t(int64_t(ztst)) << 17;
    const uint64_t base = (layer.flags & LF_DEST_ALPHA_TEST) ? 0x1c000 : 0x18000;  // ZTE | DATM (| DATE)
    const uint64_t ge = uint64_t(aref) << 4 | 0xb;  // ATE, ATST GEQUAL, AREF
    const uint64_t gt = uint64_t(aref) << 4 | 0xd;  // ATE, ATST GREATER
    auto set = [&](uint64_t test, uint64_t alpha) {
        r.set = true;
        r.test = test;
        r.alpha = alpha;
    };
    const uint64_t withFix = uint64_t(fix) << 32;
    switch (blendType) {
    case 0x0: set(gt | z | base, 0x44); break;
    case 0x1: set(ge | z | base, 0x80000000a8ull); break;
    case 0x2: set(z | base, 0x54); break;
    case 0x3: set(gt | z | base, 0x48); break;
    case 0x4: set(z | base, 0x58); break;
    case 0x5: set(ge | z | base, withFix | 0xa8); break;
    case 0x6: set(ge | z | base, withFix | 0x68); break;
    case 0x7: set(ge | z | base, withFix | 0x64); break;
    case 0x8: set(ge | z | base, 0x89); break;
    case 0x9: set(gt | z | base, 0x42); break;
    case 0xa: set(gt | z | base, 0x01); break;
    case 0xb: set(gt | z | base, withFix | 0xa1); break;
    case 0xc: set(gt | z | base, 0x09); break;
    case 0xd: set(ge | z | base, 0x8000000088ull); break;
    case 0xe: set(uint64_t(aref) << 4 | z | 0x1c003, withFix | 0xa9); break;
    case 0xf: set(uint64_t(aref) << 4 | 0x100d | z | base, 0x44); break;  // GREATER, AFAIL FB_ONLY
    case 0x10: set(z | base, withFix | 0x29); break;
    case 0x11: set(z | 0x10000, 0x80000000a1ull); break;
    case 0x12: set(z | 0x10000, 0x8000000029ull); break;
    default: break;
    }
    return r;
}

LayerRegs LayerRender(const LAYER& layer, uint32_t vramBlock, bool fogEnabled) {
    LayerRegs r;
    if (layer.flags & LF_RENDER_TARGET) {
        // samples the draw target: CLAMP both, bilinear, TEX0 of the target (set by the caller from DISPLAY's TEXTURE)
        r.textured = true;
        r.clamp = 5;
        r.tex1 = 0x60;
        return r;
    }
    if (layer.textureCount == 0 || !layer.texture) return r;
    const TEXTURE& t = *layer.texture;
    r.textured = true;
    const uint64_t bp = vramBlock;
    if (layer.flags & LF_DYNAMIC) {
        r.tex0 = t.tex0 + bp + (bp << 37) + ((layer.flags & LF_NO_TEXTURE_ALPHA) ? 0 : 0x400000000ull);
        r.tex1 = uint64_t(layer.l) << 19 | uint64_t(int64_t(layer.k)) << 32 | 0xe0;
        return r;  // (CLAMP keeps the previous value in the original)
    }
    if (t.type == TT_CT16 || t.type == TT_CT16S) {
        r.hasTexa = true;
        r.texa = uint64_t(t.alpha) << 32;
    }
    uint64_t clamp = ((uint64_t(layer.flags) >> 1) ^ 1) & 1;
    if (!(layer.flags & LF_WRAP_V)) clamp |= 4;
    r.clamp = clamp;
    r.tex1 = uint64_t(int64_t(int(t.mips) - 1)) << 2 | uint64_t(uint32_t(layer.filter)) << 6 | 0x20 |
             uint64_t(layer.l) << 19 | uint64_t(int64_t(layer.k)) << 32;
    r.tex0 = PlacedTex0(t, vramBlock) + ((layer.flags & LF_NO_TEXTURE_ALPHA) ? 0 : 0x400000000ull);
    if (t.mips >= 2) {
        r.hasMiptbp1 = true;
        r.miptbp1 = PlacedMiptbp1(t, vramBlock);
        if (t.mips >= 5) {
            r.hasMiptbp2 = true;
            r.miptbp2 = PlacedMiptbp2(t, vramBlock);
        }
    }
    if (fogEnabled && (layer.flags & LF_FOG_COLOUR)) {
        r.hasFogcol = true;
        r.fogcol = uint64_t(int64_t(int(layer.colour[0] * 255.0f))) | uint64_t(int64_t(int(layer.colour[1] * 255.0f))) << 8 |
                   uint64_t(int64_t(int(layer.colour[2] * 255.0f))) << 16;
    }
    return r;
}

}  // namespace MMI
