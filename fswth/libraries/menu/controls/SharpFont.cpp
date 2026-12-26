#include "fswth/libraries/menu/controls/SharpFont.h"

#include "font_console.h"
#include "font_th_pagella.h"
#include "font_th_sans.h"
#include "font_th_sofia.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace fswth::sharp_font {

using namespace fsw::outline;

struct Extent {
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
};

// Where the ink begins and ends; a grey row or column at the edge counts as the part of it that is covered
static std::optional<Extent> GetExtent(const Plane &cell) {
    std::vector<float> rows(cell.h), columns(cell.w);
    for (int y = 0; y < cell.h; y++)
        for (int x = 0; x < cell.w; x++) {
            rows[y] = std::max(rows[y], cell.at(x, y));
            columns[x] = std::max(columns[x], cell.at(x, y));
        }
    const auto range = [](const std::vector<float> &line, float &first, float &last) {
        int a = 0, b = static_cast<int>(line.size()) - 1;
        while (a <= b && line[a] < 0.1f)
            a++;
        while (b >= a && line[b] < 0.1f)
            b--;
        if (a > b)
            return false;
        first = static_cast<float>(a) + 1.0f - line[a];
        last = static_cast<float>(b) + line[b];
        return last > first;
    };
    Extent extent;
    if (!range(columns, extent.x0, extent.x1) || !range(rows, extent.y0, extent.y1))
        return std::nullopt;
    return extent;
}

static float GetMedian(std::vector<float> &values) {
    if (values.empty())
        return 0.0f;
    const auto middle = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
    std::nth_element(values.begin(), middle, values.end());
    return *middle;
}

static bool IsLetter(int code) {
    return (code >= 'A' && code <= 'Z') || (code >= 'a' && code <= 'z');
}

static Plane Cut(const import::UIFont &font, const import::UIFont::Char &c) {
    const import::UIFont::Cell box = font.cell(c);
    Plane cell(box.width, box.height);
    for (int y = 0; y < box.height; y++)
        for (int x = 0; x < box.width; x++)
            cell.a[y * box.width + x] = static_cast<float>(font.bitmap[(box.y + y) * font.bmpWidth + box.x + x] >> (2 * c.plane) & 3) / 3.0f;
    return cell;
}

// The outline font's height and line on a bitmap font come from the H, its width from all letters
struct Size {
    float sx = 0.0f, sy = 0.0f;  // the bitmap's pixels for a unit
    float base = 0.0f;           // from the top of the line
};

static std::optional<Size> Measure(const import::UIFont &font, const Face &face) {
    const import::UIFont::Char &capital = font.find('H');
    const std::optional<Extent> h = GetExtent(Cut(font, capital));
    Box hBox;
    if (!h || !GlyphBox(face, face.glyph('H'), hBox))
        return std::nullopt;
    std::vector<float> widths;
    for (const import::UIFont::Char &c : font.chars) {
        Box box;
        if (!IsLetter(c.code) || !GlyphBox(face, face.glyph(c.code), box))
            continue;
        if (const std::optional<Extent> ink = GetExtent(Cut(font, c)))
            widths.push_back((ink->x1 - ink->x0) / (box.x1 - box.x0));
    }
    return Size{GetMedian(widths), (h->y1 - h->y0) / (hBox.y1 - hBox.y0), static_cast<float>(font.cell(capital).top) + h->y1};
}

// The outline's character in the place of the bitmap's; without a face: it has none, or one that is not alike
struct Fit {
    Placed placed;
    float likeness = 0.0f;
};

static Fit FitCharacter(const import::UIFont &font, const import::UIFont::Char &c, const Plane &cell, const Extent &ink, const Face &face,
        const Size &size) {
    Fit fit;
    Box box;
    const int glyph = face.glyph(c.code);
    if (!GlyphBox(face, glyph, box))
        return fit;
    const float width = static_cast<float>(cell.w);
    Placed &placed = fit.placed;
    placed = {&face, glyph, std::min(size.sx, width / (box.x1 - box.x0)), size.sy};
    const float half = (box.x0 + box.x1) * 0.5f * placed.sx;
    placed.ox = std::clamp((ink.x0 + ink.x1) * 0.5f - half, -box.x0 * placed.sx, std::max(width - box.x1 * placed.sx, -box.x0 * placed.sx));
    placed.oy = size.base - static_cast<float>(font.cell(c).top);
    Plane mine(cell.w, cell.h);
    fsw::outline::Draw(placed, 1.0f, 0.0f, 0.0f, mine, 0, 0, mine.w, mine.h);
    fit.likeness = Similarity(cell, mine);
    if (fit.likeness < 0.3f)
        placed.face = nullptr;
    return fit;
}

Picture Draw(const import::UIFont &font, const Face &face, float scale) {
    Picture picture;
    const std::optional<Size> size = Measure(font, face);
    if (!size)
        return picture;
    picture.width = static_cast<int>(std::lround(static_cast<float>(font.bmpWidth) * scale));
    picture.height = static_cast<int>(std::lround(static_cast<float>(font.bmpHeight) * scale));
    picture.pixels.resize(static_cast<size_t>(picture.width) * picture.height);
    static constexpr int SHIFTS[4] = {16, 8, 0, 24};
    std::vector<float> likeness;
    for (const import::UIFont::Char &c : font.chars) {
        const Plane cell = Cut(font, c);
        const std::optional<Extent> ink = GetExtent(cell);
        if (!ink)
            continue;
        const import::UIFont::Cell place = font.cell(c);
        const float width = static_cast<float>(place.width), height = static_cast<float>(place.height);
        const Fit fit = FitCharacter(font, c, cell, *ink, face, *size);
        const Placed &placed = fit.placed;
        if (placed.glyph && IsLetter(c.code))
            likeness.push_back(fit.likeness);
        // The cell's own pixels in the new picture. Their outermost row stays free: a neighbour's edge is filtered
        const float left = static_cast<float>(place.x) * scale, top = static_cast<float>(place.y) * scale;
        const int x0 = static_cast<int>(std::floor(left)), y0 = static_cast<int>(std::floor(top));
        const int x1 = std::min(static_cast<int>(std::ceil(left + width * scale)), picture.width);
        const int y1 = std::min(static_cast<int>(std::ceil(top + height * scale)), picture.height);
        Plane big(x1 - x0, y1 - y0);
        const float dx = left - static_cast<float>(x0), dy = top - static_cast<float>(y0);
        if (placed.face) {
            fsw::outline::Draw(placed, scale, dx, dy, big, 0, 0, big.w, big.h);
            picture.outline++;
        } else {
            picture.bitmap++;
            for (int y = 0; y < big.h; y++)
                for (int x = 0; x < big.w; x++) {
                    const float fx = (static_cast<float>(x) + 0.5f - dx) / scale - 0.5f, fy = (static_cast<float>(y) + 0.5f - dy) / scale - 0.5f;
                    const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
                    const float rx = fx - static_cast<float>(ix), ry = fy - static_cast<float>(iy);
                    big.a[y * big.w + x] = (cell.at(ix, iy) * (1.0f - rx) + cell.at(ix + 1, iy) * rx) * (1.0f - ry) +
                            (cell.at(ix, iy + 1) * (1.0f - rx) + cell.at(ix + 1, iy + 1) * rx) * ry;
                }
        }
        const int shift = SHIFTS[c.plane & 3];
        for (int y = 0; y < big.h; y++)
            for (int x = 0; x < big.w; x++) {
                const float px = static_cast<float>(x) + 0.5f - dx, py = static_cast<float>(y) + 0.5f - dy;
                if (px < 0.5f || py < 0.5f || px > width * scale - 0.5f || py > height * scale - 0.5f)
                    continue;
                picture.pixels[static_cast<size_t>(y0 + y) * picture.width + x0 + x] |=
                        static_cast<uint32_t>(std::lround(std::clamp(big.at(x, y), 0.0f, 1.0f) * 255.0f)) << shift;
            }
    }
    picture.likeness = GetMedian(likeness);
    return picture;
}

// Some copies have other drawings of a font with other widths (the PS2's menu letters are thinner). They are made anew
// in the size of the others, so that a page looks the same whatever the copy: numbers of our own for the outline font.
struct Design {
    CRC font;
    int height, cell;         // of a line, of its picture
    Size size;
    float advance, bearing;   // the width of a character: units, pixels
    int space;
};

std::optional<import::UIFont> Remake(const import::UIFont &font, CRC name) {
    static const Design DESIGNS[] = {{CRC("MyriadWebBold12"), 20, 21, {0.0181f, 0.0178f, 16.0f}, 0.0171f, 0.6f, 3},
            {CRC("BookAntiguaBold14"), 20, 21, {0.0164f, 0.0170f, 16.0f}, 0.01642f, 0.3f, 4}};
    const auto design = std::ranges::find(DESIGNS, name, &Design::font);
    const Face *const pFace = FindFace(name);
    if (design == std::end(DESIGNS) || !pFace)
        return std::nullopt;
    const std::optional<Size> size = Measure(font, *pFace);
    if (!size || (font.height == design->height && std::fabs(size->sy / design->size.sy - 1.0f) < 0.04f))
        return std::nullopt;
    import::UIFont out;
    out.height = design->height;
    out.height1 = out.height2 = design->cell;
    out.bmpWidth = font.bmpWidth;
    out.bmpHeight = font.bmpHeight;
    out.height1rows = out.bmpHeight / out.height1;
    out.bitmap.resize(font.bitmap.size());
    int row = 0, plane = 0, at = 0;
    for (const import::UIFont::Char &c : font.chars) {
        const Plane cell = Cut(font, c);
        const std::optional<Extent> ink = GetExtent(cell);
        const int glyph = pFace->glyph(c.code);
        // A character without ink, the space, has a width as well
        const bool bOutline = glyph && (!ink || FitCharacter(font, c, cell, *ink, *pFace, *size).placed.face);
        int width = c.code == ' ' ? design->space : c.width;
        if (bOutline && c.code != ' ') {
            int units = 0;
            stbtt_GetGlyphHMetrics(&pFace->info, glyph, &units, nullptr);
            width = std::clamp(static_cast<int>(std::lround(static_cast<float>(units) * design->advance + design->bearing)), 1, 63);
        }
        if (at + width >= out.bmpWidth) {  // the last column stays free, too: CUIFont::Draw3D's coordinates end at the edge
            at = 0;
            if (++row == out.height1rows) {
                row = 0;
                if (++plane == 4)
                    return std::nullopt;
            }
        }
        Plane made(width, out.height1);
        if (Box box; bOutline && ink && GlyphBox(*pFace, glyph, box)) {
            Placed placed = {pFace, glyph, std::min(design->size.sx, static_cast<float>(width) / (box.x1 - box.x0)), design->size.sy};
            placed.ox = (static_cast<float>(width) - (box.x0 + box.x1) * placed.sx) * 0.5f;
            placed.oy = design->size.base;
            fsw::outline::Draw(placed, 1.0f, 0.0f, 0.0f, made, 0, 0, made.w, made.h);
        } else if (!bOutline) {
            const int down = static_cast<int>(std::lround(design->size.base - size->base)) + font.cell(c).top;  // on the same line
            for (int y = 0; y < made.h; y++)
                for (int x = 0; x < made.w; x++)
                    made.a[y * made.w + x] = cell.at(x, y - down);
        }
        for (int y = 0; y < made.h; y++)
            for (int x = 0; x < made.w; x++)
                out.bitmap[(row * out.height1 + y) * out.bmpWidth + at + x] |=
                        static_cast<uint8_t>(std::lround(std::clamp(made.at(x, y), 0.0f, 1.0f) * 3.0f) << (2 * plane));
        import::UIFont::Char record = c;
        record.row = static_cast<uint8_t>(row);
        record.plane = static_cast<uint8_t>(plane);
        record.width = static_cast<uint8_t>(width);
        record.x = static_cast<uint16_t>(at);
        out.chars.push_back(record);
        at += width + 1;  // one column between two, as in the discs' own: a filter sees half of it
    }
    return out;
}

const Face *FindFace(CRC font) {
    struct Entry {
        CRC font;
        const unsigned char *data;
        Face face = {};
    };
    static std::vector<Entry> entries = [] {
        std::vector<Entry> list = {{CRC("Console"), font_console}, {CRC("BookAntiguaBold12"), font_th_pagella}, {CRC("BookAntiguaBold14"), font_th_pagella},
                {CRC("MyriadWebBold12"), font_th_sofia}, {CRC("MyriadWebBold14"), font_th_sans}};
        for (Entry &entry : list)
            entry.face.load(entry.data);
        return list;
    }();
    const auto entry = std::ranges::find(entries, font, &Entry::font);
    return entry != entries.end() && entry->face.ok ? &entry->face : nullptr;
}

}  // namespace fswth::sharp_font
