#pragma once
// A model of the GS's 4 MiB local memory: the swizzled page/block/column arrangement of every pixel storage mode the
// game's data uses, host->local transfers (what the original's GIF image packets do), texel reads and texture
// decoding with CLUTs, as the GS samples them.
//
// Why a memory model: the game stores its textures as GS memory images. `GifDma_LoadTexture` 0x3d7618 uploads most
// of them as PSMCT32 rectangles of a size chosen so that the bytes land where a PSMT8 / PSMT4 texture of the real
// size is read from (TEXTURE flag 0x40, "already swizzled"), and the CLUT as a PSMCT32 16x16 / 8x2 rectangle. Doing
// exactly that transfer here and reading the texture back with its TEX0 reproduces every texel and palette entry as
// the GS sees it, without a per-format unswizzle table. The arrangement tables are the GS's documented ones (GS
// User's Manual, "Memory arrangement"); verified against PCSX2 VRAM in a savestate (notes/RE.md, "Textures").
#include <cstddef>
#include <cstdint>
#include <vector>

#include "import/ps2/gs_regs.h"

namespace fsw::gs {

class LocalMemory {
public:
    static constexpr size_t kBytes = 4u << 20;
    LocalMemory();

    uint8_t* data() { return mem_.data(); }
    const uint8_t* data() const { return mem_.data(); }
    void clear();

    // Byte address of pixel (x, y) in a buffer at block `bp` (256-byte units) with width `bw` (64-pixel units).
    // For PSMT4 the result is a nibble address (byte address * 2 + high nibble). Wraps at 4 MiB.
    static uint32_t address(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t x, uint32_t y);
    static int bitsPerPixel(uint32_t psm);

    // Host -> local transfer of a w x h rectangle at (dx, dy) of the buffer (dbp, dbw, dpsm). `src` is the packed
    // image as the GIF sends it: rows in order, pixels of the PSM's size (4-bit: low nibble first). Returns false if
    // `srcBytes` is too short or the mode is not supported.
    bool upload(uint32_t dbp, uint32_t dbw, uint32_t dpsm, int dx, int dy, int w, int h, const void* src,
                size_t srcBytes);

    // Raw value of a pixel (32/24/16/8/4-bit fields as the PSM stores them; PSMT8H/T4HL/T4HH return the index).
    uint32_t readPixel(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) const;
    void writePixel(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t x, uint32_t y, uint32_t value);

    // The colour a texel of a texture with this TEX0 (and TEXA for 24/16-bit colours) has, as R | G << 8 | B << 16 |
    // A << 24 with the GS's raw values (alpha 0x80 = 1.0). CLUT modes read the palette at CBP (CSM1: the GS's
    // index arrangement; CSM2: the row given by `texclut`), i.e. as after a CLUT load from that address.
    uint32_t texel(const Tex0& tex0, const Texa& texa, uint32_t x, uint32_t y, uint64_t texclut = 0) const;
    uint32_t clutEntry(const Tex0& tex0, const Texa& texa, uint32_t index, uint64_t texclut = 0) const;

    // Whole texture (or one mip level of `w` x `h` at TEX0.TBP0 with TEX0.TBW): `w * h` texels, row-major.
    std::vector<uint32_t> decode(const Tex0& tex0, const Texa& texa, int w, int h, uint64_t texclut = 0) const;

private:
    std::vector<uint8_t> mem_;
};

// 16-bit GS colour (A1 B5 G5 R5) -> R | G << 8 | B << 16 | A << 24, 5 -> 8 bits as the GS expands (value << 3).
inline uint32_t expand16(uint32_t v, const Texa& texa) {
    const uint32_t r = (v & 0x1fu) << 3, g = ((v >> 5) & 0x1fu) << 3, b = ((v >> 10) & 0x1fu) << 3;
    uint32_t a;
    if (v & 0x8000u) a = texa.ta1;
    else a = (texa.aem && (v & 0x7fffu) == 0) ? 0 : texa.ta0;
    return r | g << 8 | b << 16 | a << 24;
}

}  // namespace fsw::gs
