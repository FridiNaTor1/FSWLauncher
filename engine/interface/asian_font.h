#pragma once
// The wide-character font of the Asian releases (C:/FSW/LIBRARIES/SOURCE/INTERFACE/Font_Asia.cpp, SLPM_662.63):
// LoadAsianFont 0x16bec8, InitAsianFont 0x410048, the lookup 0x4107e0, Collect 0x411a70 and Width 0x4119c8. One
// 512-texel-wide picture holds four glyph planes of 2 bits per texel (the original draws it with four palettes).
//   Language/JAPANESE.FON, KOREAN.FON (PS2): four palettes of 0x400 bytes (alpha of index i in palette k: bits 2k..2k+1
//     of i, times 0x55), the picture (512 x 512 / 512 x 256) in the GS's order for an upload as 32-bit texels, then the
//     glyph table: u32 count, first row's height, row height, count x {u16 character, u16 place, u8 width, u8 0}
//   Language/Japanese.font, Korean.font (Xbox): the picture (512 x 256, Morton order), the same table without the last
//     byte of a record, zero padding to 2 KiB
// place: x = bits 6..15, row = bits 2..5, plane = bits 0..1; the records are sorted by character. The PC's files of the
// same name have the table only and are refused.
// Decoded once at load; the glyphs go into the fonts' atlas like every other glyph (main/sharp_fonts.h).
#include <cstddef>
#include <cstdint>
#include <vector>

class AsianFont {
public:
    struct Glyph {
        uint16_t ch = 0, x = 0, y = 0;
        uint8_t plane = 0, width = 0, height = 0;
    };
    bool Read(const uint8_t* file, size_t size);
    const Glyph* Find(uint32_t ch) const;
    // Coverage 0..3 of the texel (x, y) inside the glyph's box, 0 outside.
    int At(const Glyph& g, int x, int y) const {
        if (x < 0 || y < 0 || x >= g.width || y >= g.height) return 0;
        const size_t at = size_t(g.y + y) * kWidth + size_t(g.x + x);
        return m_texels[at] >> (2 * g.plane) & 3;
    }
    int Height() const { return m_height; }  // HeightW 0x411a50
    size_t Count() const { return m_glyphs.size(); }

private:
    static constexpr int kWidth = 512;
    int m_height = 0;
    std::vector<Glyph> m_glyphs;
    std::vector<uint8_t> m_texels;
};
