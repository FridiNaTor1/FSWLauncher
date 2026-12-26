#pragma once
// QoL: sharp text (Display > Sharp fonts, fsw.ini [display] sharp_fonts, on by default). The game's fonts are 256-slot
// bitmaps (OCR-A Extended 10 / 12 / 14 and Console, a Lucida Sans face; engine/interface/font.h) drawn scaled up from
// 640 x 480, so text is soft at high resolutions. With the option on, each level font's texture is replaced by an
// atlas at the output's scale: every slot keeps its glyph box, advance and texture window (the same layout, only more
// texels), and its picture is redrawn from an outline font into that box:
//   - the slot's character (Windows-1252) when the outline font has it and its shape matches the original's bitmap
//     (a blurred overlap test against the original slot; other slots hold the game's own symbols);
//     an en / em dash it lacks: its hyphen at the original's length;
//   - else an accented letter built from the letter and its accent, both placed in the original's two parts;
//   - else the original bitmap, scaled up smoothly (the game's own symbols, empty-box slots).
// Off: the fonts keep the game's own textures, untouched.
// Japanese / Korean characters (past the 256 slots; the port's own languages) come from a glyph cache in the same
// atlas, filled on first use from a CJK outline font, the least recently used cells reused (Font::WideGlyphs); with
// the option off the Latin slots are then the original bitmaps scaled up, and the characters the Asian releases' own
// font has are drawn from it (interface/asian_font.h; other installs keep the outline font's).
// The atlases follow the output's size (SetOutputHeight), the option and the language, rebuilt from the original
// bitmaps kept at load; replaced textures are destroyed once no shown frame can use them.
// The outline fonts are embedded (fsw/data/fonts/, rebuilt by tools/fonts/build_fonts.py): OCRA.ttf (OCR-A, John
// Sauter, public domain) for ocraext*, NotoSans-Console.ttf (Noto Sans Medium, OFL) for Console,
// SmallCaps-FSW.ttf (drawn for the port by tools/fonts/small_caps.py) for cpg12 / cpg14, the PC version's menus (not on
// the Vita: its two atlases would take about 0.6 MB),
// NotoSansMonoCJKjp-FSW.otf / NotoSansMonoCJKkr-FSW.otf (Noto Sans Mono CJK, OFL, cut down to the characters of the
// text tables) for Japanese / Korean.
#include <cstddef>
#include <cstdint>

class Font;
class LoadedLevel;

namespace fsw::sharpfonts {

void SetOutputHeight(int height);    // the output picture's height (the atlas scale: height / 480, in eighths)
void SetSharp(bool on);              // the option
bool Sharp();
bool CoversLanguage(int language);   // Japanese / Korean: the CJK font for it is there
bool HasCharacter(int language, uint32_t ch);  // the language's CJK font has the character (tests)
bool DrawnFromOutline(const Font* font, int slot);  // the slot is redrawn sharp in the font's atlas (tests)
void LanguageChanged();              // SetupLanguage: Japanese / Korean need the glyph cache
void Build(LoadedLevel& level);      // InitLevel, after the fonts: replaces their textures
void Release();                      // FreeLevel: the atlases' textures
void Flush();                        // once per frame, after drawing: cache uploads, replaced textures freed

struct Stats {
    int fonts = 0;                    // fonts with an atlas
    size_t textureBytes = 0;          // the atlases' RGBA texels (for a cache atlas the store's copy is the only one)
    size_t originalBytes = 0;         // the original bitmaps kept for rebuilds (one byte per texel)
    int wideCells = 0, wideUsed = 0;  // the glyph caches' cells
};
Stats GetStats();

}  // namespace fsw::sharpfonts
