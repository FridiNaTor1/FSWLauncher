#include "import/uifont.h"

#include <algorithm>
#include <bit>

#include "import/ps2/gs_memory.h"
#include "import/xbox/texture.h"

namespace fswth::import {
using namespace fsw::import::xbox;

bool UIFont::read(Bytes file, std::string* error) {
    *this = {};
    auto fail = [&](const char* what) {
        *this = {};
        if (error) *error = what;
        return false;
    };
    const uint32_t count = U32(file, 0), w = U32(file, 20), h = U32(file, 24);
    if (file.size() < 28 || !count || count > 0xffff || !w || !h || w > 4096 || h > 4096 || !std::has_single_bit(w) || !std::has_single_bit(h)) return fail("not a font file");
    // The PS2's: records of 6 bytes, the palettes of the four planes, then the image as the GS takes it
    const size_t texelCount = size_t(w) * h, ps2Image = ((28 + size_t(count) * 6 + 3) & ~size_t(3)) + 4 * 1024;
    const bool ps2 = Fits(file, ps2Image, texelCount) && file.size() < ps2Image + texelCount + 4;
    const size_t stride = ps2 ? 6 : 5, image = ps2 ? ps2Image : (28 + size_t(count) * 5 + 3) & ~size_t(3);
    // The PC's: 16 bits for a texel, row by row, with four bits for every plane
    const bool pc = !ps2 && Fits(file, image, texelCount * 2) && file.size() < image + texelCount * 2 + 4;
    if (!Fits(file, image, texelCount)) return fail("the font file is cut off");
    height = I32(file, 4);
    height1 = I32(file, 8);
    height1rows = I32(file, 12);
    height2 = I32(file, 16);
    bmpWidth = int(w);
    bmpHeight = int(h);
    if (height <= 0 || height > 255 || height1 <= 0 || height1 > 255 || height2 <= 0 || height2 > height1 || height1rows < 0 ||
        height1rows > 64) return fail("impossible font heights");
    chars.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        const size_t at = 28 + size_t(i) * stride;
        const unsigned place = U16(file, at + 2), last = file[at + 4];
        const Char c{U16(file, at), uint8_t(place & 63), uint8_t(last & 3), uint8_t(last >> 2), uint16_t(place >> 6)};
        const Cell box = cell(c);
        if (box.x + box.width > bmpWidth || box.y + box.height > bmpHeight) return fail("a character lies outside the font image");
        if (i && chars.back().code >= c.code) return fail("the characters are not sorted");
        chars.push_back(c);
    }
    const Bytes texels = file.subspan(image, pc ? texelCount * 2 : texelCount);
    bitmap.resize(texelCount);
    if (ps2) {
        fsw::gs::LocalMemory memory;
        if (w < 128 || h < 2 || !memory.upload(0, w / 128, fsw::gs::PSMCT32, 0, 0, int(w / 2), int(h / 2), texels.data(), texels.size()))
            return fail("the font image has an unknown size");
        // Its exporter swizzled the image from 0 to 3 bytes before its start, and left as many behind it.
        const size_t early = file.size() - (image + texelCount);
        for (size_t i = early; i < texelCount; ++i) bitmap[i - early] = uint8_t(memory.readPixel(fsw::gs::PSMT8, 0, w / 64, uint32_t(i % w), uint32_t(i / w)));
        return true;
    }
    if (pc) {
        for (size_t i = 0; i < texelCount; ++i) {
            const unsigned t = U16(texels, i * 2);
            // The highest plane has its four values as 0, 5, 10, 15, the others as 7, 10, 12, 15
            const auto low = [&](int plane) { const unsigned v = t >> (4 * plane) & 15; return v < 9 ? 0u : v < 11 ? 1u : v < 14 ? 2u : 3u; };
            bitmap[i] = uint8_t(low(0) | low(1) << 2 | low(2) << 4 | (t >> 12) / 5 << 6);
        }
        return true;
    }
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) bitmap[size_t(y) * w + x] = texels[SwizzleIndex(x, y, 0, w, h, 1)];
    return true;
}

const UIFont::Char& UIFont::find(uint16_t code) const {
    const auto it = std::lower_bound(chars.begin(), chars.end(), code, [](const Char& c, uint16_t v) { return c.code < v; });
    return it != chars.end() && it->code == code ? *it : chars.front();
}

UIFont::Cell UIFont::cell(const Char& c) const {
    if (c.row < height1rows) return {c.x, c.row * height1, c.width, height1, 0};
    return {c.x, height1rows * height1 + (c.row - height1rows) * height2, c.width, height2, height1 - height2};
}

fsw::render::TextureImage UIFont::planes() const {
    fsw::render::TextureImage image;
    image.width = bmpWidth;
    image.height = bmpHeight * 4;
    auto& out = image.levels.emplace_back();
    out.reserve(bitmap.size() * 4);
    for (int plane = 0; plane < 4; ++plane)
        for (uint8_t b : bitmap) out.push_back(0xffffffu | uint32_t((((b >> (2 * plane)) & 3) * 128 + 1) / 3) << 24);
    return image;
}
}  // namespace fswth::import
