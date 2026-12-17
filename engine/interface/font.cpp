#include "interface/font.h"

#include <cstring>

namespace {
uint32_t rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
float rdf(const uint8_t* p) {
    const uint32_t v = rd32(p);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}
std::string cstr(const uint8_t* p, size_t max) {
    size_t n = 0;
    while (n < max && p[n]) ++n;
    return std::string(reinterpret_cast<const char*>(p), n);
}
}  // namespace

Font::Font() = default;

void Font::readGlyph(const uint8_t* p) {
    Glyph g;
    g.ch = p[0];
    g.advance = p[1];
    g.x0 = p[2], g.y0 = p[3], g.x1 = p[4], g.y1 = p[5];
    g.u0 = rdf(p + 8), g.v0 = rdf(p + 0xc), g.u1 = rdf(p + 0x10), g.v1 = rdf(p + 0x14);
    m_glyphs[g.ch] = g;
}

bool Font::Read(const uint8_t* file, size_t size, const char* path) {
    if (!file || size < kFileHeader) return false;
    *this = Font();
    m_path = path ? std::string(path).substr(0, 0xff) : std::string();
    std::memcpy(m_header, file, kFileHeader);
    if (rd32(m_header) != kMagic) return false;
    m_count = m_header[4];
    if (kFileHeader + size_t(m_count) * kGlyphSize > size) return false;
    for (int i = 0; i < m_count; ++i) readGlyph(file + kFileHeader + size_t(i) * kGlyphSize);
    m_texture = cstr(m_header + 8, kFileHeader - 8);
    return true;
}

bool Font::FromRecord(const uint8_t* rec, size_t size) {
    if (!rec || size < kRecordSize || rd32(rec) != kMagic) return false;
    *this = Font();
    std::memcpy(m_header, rec, kFileHeader);
    m_count = m_header[4];
    for (int c = 0; c < 256; ++c) {
        const uint8_t* p = rec + kFileHeader + size_t(c) * kGlyphSize;
        Glyph g;
        g.ch = p[0];
        g.advance = p[1];
        g.x0 = p[2], g.y0 = p[3], g.x1 = p[4], g.y1 = p[5];
        g.u0 = rdf(p + 8), g.v0 = rdf(p + 0xc), g.u1 = rdf(p + 0x10), g.v1 = rdf(p + 0x14);
        m_glyphs[c] = g;  // the slot, as stored (an unused slot is all zero)
    }
    m_texture = cstr(m_header + 8, kFileHeader - 8);
    m_path = cstr(rec + 0x1840, 0x100);
    m_halfV = rdf(rec + 0x1944);
    m_halfU = rdf(rec + 0x1948);
    return true;
}

void Font::Init(int w, int h) {
    m_halfV = 0.5f / float(h - 1);
    m_halfU = 0.5f / float(w - 1);
}

int Font::Width(const char* text, int count) const {
    int w = 0;
    for (int i = 0; i < count; ++i) w += m_glyphs[uint8_t(text[i])].advance;
    return w;
}

int Font::Width(int ch) const {
    if (ch > 0xff && m_wide)
        if (const Glyph* g = m_wide->Find(uint32_t(ch))) return g->advance;
    return (unsigned(ch) + 0x80u < 0x180u) ? m_glyphs[ch & 0xff].advance : 0;
}

int Font::Width(const uint16_t* text, int count) const {
    int w = 0;
    for (int i = 0; i < count; ++i) w += glyphW(text[i]).advance;
    return w;
}

template <typename Ch>
void Font::DrawT(std::vector<Vertex>& out, int x, int y, const Ch* text, unsigned count, uint32_t colour) const {
    int penX = x;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned ch = sizeof(Ch) == 1 ? unsigned(uint8_t(text[i])) : unsigned(text[i]);
        const Glyph& g = ch == 10 ? m_glyphs[0x20] : glyphW(ch);  // a newline draws the space glyph
        const float l = float(penX + g.x0), t = float(y + g.y0), r = float(penX + g.x1), b = float(y + g.y1);
        out.push_back({l, t, colour, g.u0, g.v0});
        out.push_back({r, t, colour, g.u1, g.v0});
        out.push_back({r, b, colour, g.u1, g.v1});
        out.push_back({l, t, colour, g.u0, g.v0});
        out.push_back({r, b, colour, g.u1, g.v1});
        out.push_back({l, b, colour, g.u0, g.v1});
        penX += g.advance;
        if (ch == 10) {
            // line height: |'A'.y0 - 'A'.y1| * 3 / 2 (bytes +0x65b / +0x65d)
            int h = int(m_glyphs['A'].y0) - int(m_glyphs['A'].y1);
            if (h < 0) h = -h;
            y += (h * 3) / 2;
            penX = x;
        }
    }
}

void Font::Draw(std::vector<Vertex>& out, int x, int y, const char* text, unsigned count, uint32_t colour) const {
    DrawT(out, x, y, text, count, colour);
}

void Font::Draw(std::vector<Vertex>& out, int x, int y, const uint16_t* text, unsigned count, uint32_t colour) const {
    // the original copies the low bytes into a 256-byte buffer (at most 255 characters); a glyph source (outline
    // fonts) answers the characters past the slots
    const unsigned n = count < 0x100 ? count : 0xff;
    if (!m_wide) {
        char buf[256];
        for (unsigned i = 0; i < n; ++i) buf[i] = char(text[i] & 0xff);
        DrawT(out, x, y, buf, n, colour);
        return;
    }
    DrawT(out, x, y, text, n, colour);
}

void Font::DrawShadow(std::vector<Vertex>& out, int x, int y, const char* text, unsigned count, uint32_t colour, uint32_t shadow) const {
    Draw(out, x + 2, y + 2, text, count, shadow);
    Draw(out, x, y, text, count, colour);
}

void Font::DrawShadow(std::vector<Vertex>& out, int x, int y, const uint16_t* text, unsigned count, uint32_t colour, uint32_t shadow) const {
    Draw(out, x + 2, y + 2, text, count, shadow);
    Draw(out, x, y, text, count, colour);
}

void Font::DrawOutline(std::vector<Vertex>& out, int x, int y, const char* text, unsigned count, uint32_t colour, uint32_t outline) const {
    Draw(out, x - 2, y, text, count, outline);
    Draw(out, x + 2, y, text, count, outline);
    Draw(out, x, y - 2, text, count, outline);
    Draw(out, x, y + 2, text, count, outline);
    Draw(out, x, y, text, count, colour);
}
