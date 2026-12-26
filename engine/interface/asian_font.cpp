#include "interface/asian_font.h"

#include <algorithm>
#include <cstring>

namespace {
uint32_t U32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint16_t U16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }

// The byte of an 8-bit texel in a picture uploaded to the GS as 32-bit texels of half the width and height.
size_t Ps2Texel(size_t x, size_t y, size_t width) {
    const size_t block = (y & ~size_t(15)) * width + (x & ~size_t(15)) * 2;
    const size_t swap = (((y + 2) >> 2) & 1) * 4;
    const size_t row = (((y & ~size_t(3)) >> 1) + (y & 1)) & 7;
    return block + row * width * 2 + ((x + swap) & 7) * 4 + ((y >> 1) & 1) + ((x >> 2) & 2);
}

// The Xbox's texel order for a picture twice as wide as high: the bits of x and y interleaved, x first.
size_t XboxTexel(size_t x, size_t y, size_t height) {
    size_t at = 0, bit = 0;
    for (size_t i = 1; i < height * 2; i <<= 1) {
        if (x & i) at |= size_t(1) << bit;
        ++bit;
        if (i >= height) continue;
        if (y & i) at |= size_t(1) << bit;
        ++bit;
    }
    return at;
}
}  // namespace

bool AsianFont::Read(const uint8_t* file, size_t size) {
    *this = {};
    struct Layout { size_t palettes, height, record, padding; };
    // (the padding tells how many bytes may follow the table)
    static constexpr Layout kLayouts[] = {{0x1000, 512, 6, 0}, {0x1000, 256, 6, 0}, {0, 256, 5, 2047}};
    for (const Layout& l : kLayouts) {
        const size_t table = l.palettes + l.height * kWidth;
        if (size < table + 12) continue;
        const uint32_t count = U32(file + table), first = U32(file + table + 4), row = U32(file + table + 8);
        if (!count || count > 0x10000 || !first || first > 64 || !row || row > 64) continue;
        const size_t end = table + 12 + size_t(count) * l.record;
        if (end > size || size - end > l.padding) continue;
        std::vector<Glyph> glyphs(count);
        bool valid = true;
        for (size_t i = 0; valid && i < count; ++i) {
            const uint8_t* r = file + table + 12 + i * l.record;
            Glyph& g = glyphs[i];
            const uint16_t place = U16(r + 2);
            const unsigned line = place >> 2 & 15;
            g.ch = U16(r), g.x = uint16_t(place >> 6), g.plane = uint8_t(place & 3), g.width = r[4];
            g.y = uint16_t(line ? first + (line - 1) * row : 0), g.height = uint8_t(line ? row : first);
            valid = (!i || glyphs[i - 1].ch < g.ch) && g.x + g.width <= kWidth && size_t(g.y + g.height) <= l.height;
        }
        if (!valid) continue;
        m_texels.resize(l.height * kWidth);
        for (size_t y = 0; y < l.height; ++y)
            for (size_t x = 0; x < kWidth; ++x)
                m_texels[y * kWidth + x] = file[l.palettes + (l.palettes ? Ps2Texel(x, y, kWidth) : XboxTexel(x, y, l.height))];
        m_glyphs = std::move(glyphs);
        m_height = int(row);
        return true;
    }
    return false;
}

const AsianFont::Glyph* AsianFont::Find(uint32_t ch) const {
    const auto it = std::lower_bound(m_glyphs.begin(), m_glyphs.end(), ch, [](const Glyph& g, uint32_t c) { return g.ch < c; });
    return it != m_glyphs.end() && it->ch == ch ? &*it : nullptr;
}
