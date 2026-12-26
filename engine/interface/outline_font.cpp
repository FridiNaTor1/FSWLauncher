#include "interface/outline_font.h"

#include <cmath>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wcast-qual"
#endif
#define STB_TRUETYPE_IMPLEMENTATION
#include "../../third_party/imgui/imstb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace fsw::outline {

void Rasterise(const Face& face, int glyph, float sx, float sy, float ox, float oy, Plane& p, int cx0, int cy0, int cx1,
               int cy1) {
    if (!glyph || sx <= 0 || sy <= 0) return;
    const float fx = std::floor(ox), fy = std::floor(oy);
    int x0, y0, x1, y1;
    stbtt_GetGlyphBitmapBoxSubpixel(&face.info, glyph, sx, sy, ox - fx, oy - fy, &x0, &y0, &x1, &y1);
    const int w = x1 - x0, h = y1 - y0;
    if (w <= 0 || h <= 0) return;
    std::vector<unsigned char> bits(size_t(w) * size_t(h));
    stbtt_MakeGlyphBitmapSubpixel(&face.info, bits.data(), w, h, w, sx, sy, ox - fx, oy - fy, glyph);
    for (int y = 0; y < h; ++y) {
        const int py = int(fy) + y0 + y;
        if (py < cy0 || py >= cy1 || py < 0 || py >= p.h) continue;
        for (int x = 0; x < w; ++x) {
            const int px = int(fx) + x0 + x;
            if (px < cx0 || px >= cx1 || px < 0 || px >= p.w) continue;
            float& d = p.a[size_t(py * p.w + px)];
            d = std::min(1.0f, d + float(bits[size_t(y) * size_t(w) + size_t(x)]) / 255.0f);
        }
    }
}

bool GlyphBox(const Face& f, int glyph, Box& b) {
    int x0, y0, x1, y1;
    if (!glyph || !stbtt_GetGlyphBox(&f.info, glyph, &x0, &y0, &x1, &y1) || x1 <= x0 || y1 <= y0) return false;
    b = {float(x0), float(y0), float(x1), float(y1)};
    return true;
}

Ink InkOf(const Plane& p, int rx0, int ry0, int rx1, int ry1) {
    Ink k{rx1, ry1, rx0, ry0, false};
    for (int y = ry0; y < ry1; ++y)
        for (int x = rx0; x < rx1; ++x)
            if (p.at(x, y) >= 0.25f) {
                k.any = true;
                k.x0 = std::min(k.x0, x), k.y0 = std::min(k.y0, y);
                k.x1 = std::max(k.x1, x + 1), k.y1 = std::max(k.y1, y + 1);
            }
    return k;
}

Placed PlaceText(const Face& f, int glyph, float scale, float baseline, float centre, float left, float right, float top,
                 float bottom) {
    Placed r;
    Box b;
    if (!GlyphBox(f, glyph, b)) return r;
    float sx = scale, sy = scale;
    const float w = right - left;
    if ((b.x1 - b.x0) * sx > w) sx = w / (b.x1 - b.x0);
    float oy = baseline;
    const float height = bottom - top;
    if ((b.y1 - b.y0) * sy > height) {
        sy = height / (b.y1 - b.y0);
        oy = top + b.y1 * sy;
    } else {
        // (a box a row short above, e.g. cpg14's small 'L': the letter a little lower in height, not off its line)
        if (const float up = baseline - top; b.y1 * sy > up && b.y1 * sy < up * 1.2f) sy = up / b.y1;
        if (oy - b.y1 * sy < top) oy = top + b.y1 * sy;
        if (oy - b.y0 * sy > bottom) oy = bottom + b.y0 * sy;
    }
    float ox = centre - (b.x0 + b.x1) * 0.5f * sx;
    ox = std::clamp(ox, left - b.x0 * sx, right - b.x1 * sx);
    r.face = &f, r.glyph = glyph, r.sx = sx, r.sy = sy, r.ox = ox, r.oy = oy;
    return r;
}

Placed PlaceFit(const Face& f, int glyph, float bx0, float by0, float bx1, float by1) {
    Placed r;
    Box b;
    if (!GlyphBox(f, glyph, b)) return r;
    const float s = std::min((bx1 - bx0) / (b.x1 - b.x0), (by1 - by0) / (b.y1 - b.y0));
    r.face = &f, r.glyph = glyph, r.sx = s, r.sy = s;
    r.ox = (bx0 + bx1) * 0.5f - (b.x0 + b.x1) * 0.5f * s;
    r.oy = (by0 + by1) * 0.5f + (b.y0 + b.y1) * 0.5f * s;
    return r;
}

void Draw(const Placed& g, float scale, float offX, float offY, Plane& p, int cx0, int cy0, int cx1, int cy1) {
    if (g.face)
        Rasterise(*g.face, g.glyph, g.sx * scale, g.sy * scale, offX + g.ox * scale, offY + g.oy * scale, p, cx0,
                  std::max(cy0, int(std::floor(offY + g.clipTop * scale))), cx1, cy1);
}

float Similarity(const Plane& a, const Plane& b) {
    auto blur = [](const Plane& p, int x, int y) {
        float s = 0;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) s += p.at(x + dx, y + dy);
        return s / 9.0f;
    };
    const int w = a.w + 2, h = a.h + 2;
    std::vector<float> u(size_t(w * h)), v(size_t(w * h));
    double mu = 0, mv = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            u[size_t(y * w + x)] = blur(a, x - 1, y - 1), v[size_t(y * w + x)] = blur(b, x - 1, y - 1);
            mu += u[size_t(y * w + x)], mv += v[size_t(y * w + x)];
        }
    mu /= double(u.size()), mv /= double(v.size());
    double suv = 0, suu = 0, svv = 0;
    for (size_t i = 0; i < u.size(); ++i) {
        const double du = u[i] - mu, dv = v[i] - mv;
        suv += du * dv, suu += du * du, svv += dv * dv;
    }
    return suu > 0 && svv > 0 ? float(suv / std::sqrt(suu * svv)) : 0.0f;
}

}  // namespace fsw::outline
