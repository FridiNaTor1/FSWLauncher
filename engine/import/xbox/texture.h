#pragma once
// D3D8 texture images as the Xbox and PC builds of Pandemic's engine store them: a D3DBaseTexture's packed format word
// (bits 4-7 dimension, 8-15 X_D3DFORMAT, 16-19 mip levels, 20-31 log2 of the sizes) and the levels one after the other,
// biggest first. Used by both games' importers (fsw/import/pc, fswth/import).
#include "import/xbox/bytes.h"
#include "render/display_list.h"

namespace fsw::import::xbox {
enum Format : unsigned {
    kFormatL8 = 0x00,        // swizzled luminance (the volume textures)
    kFormatA4R4G4B4 = 0x04,
    kFormatA8R8G8B8 = 0x06,  // swizzled on the Xbox, linear in the PC paks
    kFormatDXT1 = 0x0c,
    kFormatDXT5 = 0x0f,
};
struct FormatWord {
    explicit constexpr FormatWord(uint32_t word) : packed(word) {}
    uint32_t packed;
    constexpr unsigned dimension() const { return (packed >> 4) & 15; }
    constexpr unsigned format() const { return (packed >> 8) & 255; }
    constexpr unsigned levels() const { return (packed >> 16) & 15; }
    constexpr unsigned logWidth() const { return (packed >> 20) & 15; }
    constexpr unsigned logHeight() const { return (packed >> 24) & 15; }
    constexpr unsigned logDepth() const { return packed >> 28; }
};
// The bytes every level of a 2D texture takes together; 0 for a format or size the decoder does not know.
size_t ImageBytes(uint32_t packed);
// Every level as RGBA8 with 0x80 = opaque (the native texture store's alpha). `swizzled`: A8R8G8B8 texels are in the
// Xbox's Morton order. False for unknown formats and short data; `out` is then untouched.
bool DecodeImage(Bytes data, uint32_t packed, render::TextureImage& out, bool swizzled);

// The texel index of (x, y, z) in a swizzled image: the coordinates' bits interleaved from the lowest up, an axis that
// has run out of bits skipped.
uint32_t SwizzleIndex(unsigned x, unsigned y, unsigned z, unsigned width, unsigned height, unsigned depth);

// A one-level luminance volume texture (dimension 3, L8) in x, y, z order.
struct Volume {
    unsigned width = 0, height = 0, depth = 0;
    std::vector<uint8_t> texels;
};
bool DecodeVolume(Bytes data, uint32_t packed, Volume& out, bool swizzled);
}  // namespace fsw::import::xbox
