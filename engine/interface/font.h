#pragma once
// Font (C:/FSW/LIBRARIES/SOURCE/INTERFACE/Font.cpp, SLES_531.14): a bitmap font, 256 glyph slots indexed by the
// character byte, one texture. Ported: Font::Font 0x40e160, Read 0x40e4c0 (the .fnt file: a 0x40-byte header
// "FNT2", glyph count at +4, the texture name at +8; then count glyph records of 0x18 bytes, each stored at its
// character's slot), Width 0x40e210 / 0x40e250, Draw 0x40e7e8 (6 vertices per character: two triangles), DrawShadow
// 0x40e750, DrawOutline 0x40e650 and the wide-character variants (0x40ec08...: the low byte of each character,
// at most 255). A level .pak stores its fonts already read (0x1990-byte Font objects, WldHeader+0xe8): `FromRecord`.
// Font::Init 0x40e280 looks the texture up by name (XBVideo::UseSurface) and keeps half a texel (+0x1944 / +0x1948,
// used by Draw3D, not by Draw); the caller does the lookup (PakView::FindSurface) and passes the texture's size.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

class Font {
public:
    struct Glyph {        // 0x18 bytes at +0x40 + ch * 0x18
        uint8_t ch = 0;       // +0
        uint8_t advance = 0;  // +1
        uint8_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // +2..+5: the quad, relative to the pen
        float u0 = 0, v0 = 0, u1 = 0, v1 = 0;    // +8..+0x14
    };
    struct Vertex {  // what Draw writes into its PS2VertexRecord: position (z 0), colour, texture coordinate
        float x, y;
        uint32_t colour;  // ZeroColor as given
        float u, v;
    };
    static constexpr size_t kRecordSize = 0x1990, kFileHeader = 0x40, kGlyphSize = 0x18;
    static constexpr uint32_t kMagic = 0x32544e46;  // "FNT2"

    Font();
    bool Read(const uint8_t* file, size_t size, const char* path = "");  // .fnt
    bool FromRecord(const uint8_t* record, size_t size);  // a pak's Font object
    void Init(int textureWidth, int textureHeight);       // the half-texel fields of Font::Init

    int Width(const char* text, int count) const;
    int Width(int ch) const;
    int Width(const uint16_t* text, int count) const;  // 0x40ed80

    // Appends the triangles Font::Draw sends for `count` characters at pen (x, y).
    void Draw(std::vector<Vertex>& out, int x, int y, const char* text, unsigned count, uint32_t colour) const;
    void Draw(std::vector<Vertex>& out, int x, int y, const uint16_t* text, unsigned count, uint32_t colour) const;
    void DrawShadow(std::vector<Vertex>& out, int x, int y, const char* text, unsigned count, uint32_t colour, uint32_t shadow) const;
    void DrawOutline(std::vector<Vertex>& out, int x, int y, const char* text, unsigned count, uint32_t colour, uint32_t outline) const;
    void DrawShadow(std::vector<Vertex>& out, int x, int y, const uint16_t* text, unsigned count, uint32_t colour, uint32_t shadow) const;

    const Glyph& glyph(int ch) const { return m_glyphs[ch & 0xff]; }
    // QoL (outline fonts, main/sharp_fonts.h): characters past the 256 slots come from a glyph source when one is
    // set; without one (or for a character it lacks) the low byte indexes the slots, as the original does.
    struct WideGlyphs {
        virtual ~WideGlyphs() = default;
        virtual const Glyph* Find(uint32_t ch) = 0;  // may rasterise the character into the font's texture
    };
    void SetWideGlyphs(WideGlyphs* source) { m_wide = source; }
    const Glyph& glyphW(uint32_t ch) const {
        if (ch > 0xff && m_wide)
            if (const Glyph* g = m_wide->Find(ch)) return *g;
        return m_glyphs[ch & 0xff];
    }
    // True when the font can draw `ch` itself: a filled slot (<= 0xff) or one the glyph source has (text from outside
    // the game, e.g. the online news ticker, shows a stand-in character for the rest).
    bool hasGlyph(uint32_t ch) const {
        if (ch > 0xff) return m_wide && m_wide->Find(ch);
        const Glyph& g = m_glyphs[ch];
        return g.advance != 0 || g.x1 > g.x0;
    }
    // The outline fonts' atlas replaces the texture: the slots' texture coordinates and Init's half texel follow it.
    void SetGlyph(int slot, const Glyph& g) { m_glyphs[slot & 0xff] = g; }
    void SetHalfTexel(float u, float v) { m_halfU = u, m_halfV = v; }
    int glyphCount() const { return m_count; }
    const std::string& textureName() const { return m_texture; }
    const std::string& path() const { return m_path; }
    float halfTexelU() const { return m_halfU; }
    float halfTexelV() const { return m_halfV; }
    // the .fnt header's byte `i` (+5: the line height the menu code centres text with, Font[5])
    uint8_t headerByte(int i) const { return m_header[i & (kFileHeader - 1)]; }

private:
    void readGlyph(const uint8_t* p);
    uint8_t m_header[kFileHeader] = {};
    int m_count = 0;
    std::string m_texture, m_path;
    Glyph m_glyphs[256];
    float m_halfV = 0, m_halfU = 0;  // +0x1944 (0.5 / (height - 1)), +0x1948 (0.5 / (width - 1))
    WideGlyphs* m_wide = nullptr;
    template <typename Ch> void DrawT(std::vector<Vertex>& out, int x, int y, const Ch* text, unsigned count, uint32_t colour) const;
};
