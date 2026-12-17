#pragma once
// The XBShaders of the PS2 port (C:/FSW/LIBRARIES/SOURCE/GRAPHIC/PS2): XBShaderFactory::InitShaders 0x400c58 creates
// a fixed set of shader descriptions {vertex shader, pixel shader, flags}; XBMaterial::Setup 0x40c2e8 computes flag
// words from the material (class, lighting mode, +0x60, +0x5f, its first surface, its bucket) and looks them up
// (XBShaderFactory::FindShader 0x400b08: the exact flags within the group flags >> 24) into the material's
// XBShaderGroup (+0x68, 18 slots; XBShaderGroup::getShader 0x40be60: slot DAT_00501f20[lights + gfx mode x 5]).
// XBVideo::Update picks the shader of the current gfx mode and the item's point-light count; InternalUpdate reads its
// flags (0x200: lighting mode 2 keeps one layer; 0x2000: lighting mode 1 with two layers uses DecalBlend /
// BlendBlend) and its pixel shader (0x11..0x13: no alpha blend in the shader choice); no shader (a null slot): the
// fixed-function choice (ChooseFixedShader).
#include <cstdint>

namespace fsw::scene {

struct XbShader {
    uint8_t vs = 0, ps = 0;  // TVertexShader / TPixelShader (+0x14 / +0x18)
    uint32_t flags = 0;      // +0xc
    int index = 0;           // +0x10: the position in its factory group (the sort key's shader byte)
};

// XBShaderFactory::FindShader: the shader with exactly these flags, or nullptr
const XbShader* FindXbShader(uint32_t flags);

struct XbShaderGroup {
    const XbShader* slot[18] = {};
    // XBShaderGroup::getShader(gfx mode, point lights)
    const XbShader* Get(int gfxMode, int lights) const;
};

// XBMaterial::Setup's inputs: the class (+0x5d), the +0x5c byte after the class's Create (lighting mode bits 0..1),
// +0x5f, +0x60, whether the texture group's first surface exists (+0x28 -> +0x10), the material's bucket, and Setup's
// last flag (the decal classes: p4 -> bucket 4) and its second (p3) as the class Create passes them
struct XbSetupDesc {
    uint8_t cls = 9, b5c = 0, b5f = 0;
    uint32_t w60 = 0;
    bool textured = false;
    int bucket = 1;
    bool p3 = false;
};
XbShaderGroup SetupXbShaders(const XbSetupDesc& d);

}  // namespace fsw::scene
