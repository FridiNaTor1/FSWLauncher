#pragma once
// A level's textures as the GPU takes them: rows instead of the Xbox's order, and no format it has no counterpart of.
#include <cstdint>
#include <vector>

#include "import/wld.h"
#include "render/gpu.h"

namespace fswth {
// The original's names of the texel formats; "LIN" ones are addressed by texels, not by 0..1
enum _D3DFORMAT : int {
    D3DFMT_L8 = 0x00, D3DFMT_A1R5G5B5 = 0x02, D3DFMT_A4R4G4B4 = 0x04, D3DFMT_R5G6B5 = 0x05, D3DFMT_A8R8G8B8 = 0x06,
    D3DFMT_X8R8G8B8 = 0x07, D3DFMT_P8 = 0x0b, D3DFMT_DXT1 = 0x0c, D3DFMT_DXT3 = 0x0e, D3DFMT_DXT5 = 0x0f,
    D3DFMT_LIN_R5G6B5 = 0x11, D3DFMT_LIN_A8R8G8B8 = 0x12, D3DFMT_LIN_L8 = 0x13, D3DFMT_A8 = 0x19,
    D3DFMT_LIN_X1R5G5B5 = 0x1c, D3DFMT_LIN_X8R8G8B8 = 0x1e, D3DFMT_LIN_A8 = 0x1f, D3DFMT_YUY2 = 0x24,
    D3DFMT_G8B8 = 0x28, D3DFMT_LIN_D24S8 = 0x2e, D3DFMT_LIN_D16 = 0x30, D3DFMT_V16U16 = 0x33,
};
}  // namespace fswth

namespace fswth::import {
// Bytes of a texel; 0: blocks
unsigned TexelBytes(_D3DFORMAT format);
bool IsLinear(_D3DFORMAT format);
fsw::gpu::Format GpuFormat(_D3DFORMAT format);
// Rows of a format the GPU has no counterpart of, as blue, green, red, alpha. `palette`: 256 of those, for P8.
void ConvertTexels(_D3DFORMAT format, const uint8_t* in, int width, int height, uint32_t pitch, const uint8_t* palette, uint8_t* out);

struct GpuTexture {
    int width = 1, height = 1;       // as the game knows it: `info` may have fewer texels
    _D3DFORMAT format = D3DFMT_R5G6B5;  // the pak's
    fsw::gpu::TextureInfo info;
    std::vector<uint8_t> pixels;     // TextureSize(info) bytes; empty: the surface has no texture
    const fsw::vita::Texture* native = nullptr;  // on the Vita: how its own order of them is to be read
};
// The texture of a SURFACE.
bool ReadTexture(const WldPak& pak, uint32_t surface, GpuTexture& out);
}  // namespace fswth::import
