#pragma once
// Bitmap fonts redrawn from outline fonts at any size (both games' sharp fonts): pictures of glyphs, their placement on
// the bitmap's letters, and how alike two pictures are.
#include <algorithm>
#include <cstdint>
#include <vector>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-qual"
#endif
#include "../../third_party/imgui/imstb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace fsw::outline {

struct Face {
    stbtt_fontinfo info{};
    bool ok = false;
    void load(const unsigned char* data) {
        ok = stbtt_InitFont(&info, data, stbtt_GetFontOffsetForIndex(data, 0)) != 0;
    }
    int glyph(uint32_t cp) const { return ok && cp ? stbtt_FindGlyphIndex(&info, int(cp)) : 0; }
};

// A coverage picture (0..1)
struct Plane {
    int w = 0, h = 0;
    std::vector<float> a;
    Plane() = default;
    Plane(int w_, int h_) : w(w_), h(h_), a(size_t(std::max(0, w_ * h_)), 0.0f) {}
    float at(int x, int y) const { return x < 0 || y < 0 || x >= w || y >= h ? 0.0f : a[size_t(y * w + x)]; }
};

struct Box { float x0 = 0, y0 = 0, x1 = 0, y1 = 0; };  // units, y up
struct Ink { int x0 = 0, y0 = 0, x1 = 0, y1 = 0; bool any = false; };

// A placement of a glyph into a part of a cell (font pixels, cell-relative)
struct Placed {
    const Face* face = nullptr;
    int glyph = 0;
    float sx = 0, sy = 0, ox = 0, oy = 0;  // font pixels per unit, origin (y down)
    float clipTop = -1e6f;                 // rows above are not drawn (font pixels)
};

// Draws glyph `glyph` of `face` scaled (sx, sy) (pixels per unit) with its origin at (ox, oy) (y down, the baseline)
// into `p`, inside the rectangle [cx0, cx1) x [cy0, cy1) (coverage summed, capped at 1)
void Rasterise(const Face& face, int glyph, float sx, float sy, float ox, float oy, Plane& p, int cx0, int cy0, int cx1,
               int cy1);
bool GlyphBox(const Face& f, int glyph, Box& b);
Ink InkOf(const Plane& p, int rx0, int ry0, int rx1, int ry1);
// The glyph at the font's scale, its baseline at `baseline`, centred on `centre`, squeezed into [left, right) x
// [top, bottom)
Placed PlaceText(const Face& f, int glyph, float scale, float baseline, float centre, float left, float right, float top,
                 float bottom);
// The glyph fitted (aspect kept) into the box, centred
Placed PlaceFit(const Face& f, int glyph, float bx0, float by0, float bx1, float by1);
void Draw(const Placed& g, float scale, float offX, float offY, Plane& p, int cx0, int cy0, int cx1, int cy1);
// how alike two coverages are: the correlation of their 3 x 3 blurred pictures (1: the same shape; a pixel off still
// scores high, another letter low)
float Similarity(const Plane& a, const Plane& b);

}  // namespace fsw::outline
