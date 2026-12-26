#include "render/draw2d.h"

#include <algorithm>

namespace fsw::render {

OrthoPoint OrthoToFrame(float x, float y) {
    return {(x - kOrthoWidth * 0.5f) * kOrthoScaleX * (kFrameWidth / kOrthoWidth) + kFrameWidth * 0.5f,
            (y - kOrthoHeight * 0.5f) * kOrthoScaleY * (kFrameHeight / kOrthoHeight) + kFrameHeight * 0.5f};
}

namespace {
void Draw2D(DisplayList& list, const Material2D& m, const Font::Vertex* v, size_t n, PrimType prim,
            const float* reciprocalDepth = nullptr, const float* height = nullptr) {
    DrawState s = Display::defaults();
    s.texture = m.texture;
    s.texFunc = m.texFunc;
    s.texAlpha = m.texAlpha;
    s.sampler = m.sampler;
    for (int i = 0; i < 4; ++i) s.region[i] = m.region[i];
    s.lod = m.lod;
    s.blend = m.blend;
    s.alphaTest = m.alphaTest;
    s.alphaRef = m.alphaRef;
    s.alphaFail = m.alphaFail;
    s.anchor = m.anchor;
    s.wide = m.wide;
    // the halved colour is what the GS's MODULATE needs (0x80 = 1.0); an untextured draw shows the vertex colour as it
    // is (the HUD frames' 0xc0ffff00 corners read (192, 192, 2) over a dark ground in PCSX2), its alpha still halved
    const int rgbShift = m.texture != 0 ? kZeroColourShift : 0;
    // Complete line pairs and triangles only. The list coalesces adjacent
    // glyphs and HUD quads with identical state, including across chunks.
    constexpr size_t capacity = 96;
    Vertex out[capacity];
    while (n) {
        const size_t count = std::min(n, capacity);
        for (size_t i = 0; i < count; ++i) {
            const OrthoPoint p = m.space == Space2D::Ortho ? OrthoToFrame(v[i].x, v[i].y) : OrthoPoint{v[i].x, v[i].y};
            Vertex& o = out[i];
            o.x = p.x;
            o.y = p.y;
            o.z = height ? height[i] : 0;
            const uint32_t c = v[i].colour;  // ZeroColor 0xAARRGGBB (the game writes e.g. TextColor 0xffaaaaaa)
            o.r = uint8_t(((c >> 16) & 0xff) >> rgbShift);
            o.g = uint8_t(((c >> 8) & 0xff) >> rgbShift);
            o.b = uint8_t((c & 0xff) >> rgbShift);
            o.a = uint8_t(((c >> 24) & 0xff) >> kZeroColourShift);
            o.q = reciprocalDepth ? reciprocalDepth[i] : 1.0f;
            o.s = v[i].u * o.q;
            o.t = v[i].v * o.q;
        }
        list.add(s, prim, out, count);
        n -= count;
        v += count;
        if (reciprocalDepth) reciprocalDepth += count;
        if (height) height += count;
    }
}
}  // namespace

void DrawTriangles2D(DisplayList& list, const Material2D& m, const Font::Vertex* v, size_t n,
                     const float* reciprocalDepth, const float* height) {
    Draw2D(list, m, v, n, PrimType::Triangles, reciprocalDepth, height);
}

void DrawLines2D(DisplayList& list, const Material2D& m, const Font::Vertex* v, size_t n) {
    Draw2D(list, m, v, n, PrimType::Lines);
}

void DrawQuad2D(DisplayList& list, const Material2D& m, float x0, float y0, float x1, float y1, float u0, float v0,
                float u1, float v1, uint32_t c) {
    const Font::Vertex q[6] = {{x0, y0, c, u0, v0}, {x1, y0, c, u1, v0}, {x1, y1, c, u1, v1},
                               {x0, y0, c, u0, v0}, {x1, y1, c, u1, v1}, {x0, y1, c, u0, v1}};
    DrawTriangles2D(list, m, q, 6);
}

}  // namespace fsw::render
