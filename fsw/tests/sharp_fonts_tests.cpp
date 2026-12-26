// Tests for the sharp fonts (main/sharp_fonts.h) on a level's own fonts (FSW_TEST_INSTALL, else skipped with 77):
// the atlases at the output's scale, rebuilt on a size change with the old textures freed once no shown frame uses
// them, the original textures back when the option is off, and the glyph cache of a Japanese / Korean language
// (grows only when one frame needs more cells, otherwise reuses the least recently used ones).
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "interface/font.h"
#include "main/fswfile.h"
#include "main/level.h"
#include "main/location.h"
#include "main/settings.h"
#include "main/sharp_fonts.h"
#include "mmi/system.h"
#include "render/display_list.h"

static int g_failures = 0, g_checks = 0;
#define CHECK(cond)                                                                 \
    do {                                                                            \
        ++g_checks;                                                                 \
        if (!(cond)) {                                                              \
            ++g_failures;                                                           \
            std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
        }                                                                           \
    } while (0)

namespace sf = fsw::sharpfonts;
using fsw::render::Textures;

// a shown frame (the display's serial moves on) and the frame's Flush
static void frame() {
    auto& d = fsw::render::GetDisplay();
    d.BeginFrame();
    d.EndFrame();
    sf::Flush();
}

int main() {
    const char* env = std::getenv("FSW_TEST_INSTALL");
    if (!env || !*env) {
        std::puts("sharp_fonts_tests: FSW_TEST_INSTALL not set, skipped");
        return 77;
    }
    MMI::SetBOLTPath(env);
    MMI::SetBootLogSink([](const char* line) { if (std::getenv("SHARP_FONTS_LOG")) std::fprintf(stderr, "%s\n", line); });
    ResetFSWFileSystem();
    CHECK(SetupLanguage(kLanguageEnglish));
    sf::SetSharp(true);
    sf::SetOutputHeight(1080);
    GameState state;
    CHECK(LoadLevel("D:\\Chapters\\training1.pak", state));
    if (g_failures) return g_failures;
    InitLevel();
    LoadedLevel& L = *CurrentLevel();
    struct Entry { Font* font; XBSurfaceRef* surface; fsw::render::TextureId texture; float u, v; };
    std::vector<Entry> fonts;
    for (auto& f : L.fonts)
        if (f.surface >= 0) fonts.push_back({&f.font, &L.surfaces[size_t(f.surface)], 0, 0, 0});
    CHECK(fonts.size() == 4);

    // 1080 lines: x2.25 atlases for the three fonts that match their outline fonts (PAL's ocraext10 keeps its own)
    auto stats = sf::GetStats();
    CHECK(stats.fonts == 3 && stats.wideCells == 0);
    int atlases = 0;
    for (auto& e : fonts) {
        e.texture = e.surface->material.texture;
        const auto* img = Textures().get(e.texture);
        CHECK(img != nullptr);
        if (img && e.surface->width && img->width != e.surface->width) {
            ++atlases;
            CHECK(img->width == int(e.surface->width * 2.25f + 0.5f) && !img->dynamic);
        }
        e.u = e.font->glyph('A').u0, e.v = e.font->glyph('A').v0;
    }
    CHECK(atlases == 3);

    // a new output size: new atlases at once, the old textures kept until no shown frame draws them
    sf::SetOutputHeight(1440);
    for (auto& e : fonts) {
        const auto* img = Textures().get(e.surface->material.texture);
        if (e.surface->material.texture != e.texture) CHECK(img && img->width == e.surface->width * 3);
        CHECK(e.font->glyph('A').u0 == e.u && e.font->glyph('A').v0 == e.v);  // the same layout
    }
    std::vector<fsw::render::TextureId> old;
    for (auto& e : fonts)
        if (e.surface->material.texture != e.texture) old.push_back(e.texture);
    CHECK(old.size() == 3);
    frame();
    for (auto id : old) CHECK(Textures().get(id) != nullptr);
    for (int i = 0; i < 4; ++i) frame();
    for (auto id : old) CHECK(Textures().get(id) == nullptr);

    // off: the game's own textures and glyph tables
    sf::SetSharp(false);
    CHECK(sf::GetStats().fonts == 0);
    for (auto& e : fonts) {
        const auto* img = Textures().get(e.surface->material.texture);
        CHECK(img && img->width == e.surface->width);
        CHECK(e.font->glyph('A').u0 == e.u && e.font->glyph('A').v0 == e.v);
        CHECK(e.font->halfTexelV() > 0);
    }

    // Japanese (a PS2 install: the menus' text over English): a glyph cache in every font, also with the option off
    LocationCleanup();
    CHECK(SetupLanguage(kLanguageJapanese) && LocationCurrLanguage() == kLanguageJapanese);
    stats = sf::GetStats();
    CHECK(stats.fonts == 4);
    std::vector<uint32_t> kanji;
    for (uint32_t c = 0x4e00; c < 0xa000 && kanji.size() < 600; ++c)
        if (sf::HasCharacter(kLanguageJapanese, c)) kanji.push_back(c);
    CHECK(kanji.size() >= 400);
    Font& font = *fonts[3].font;
    const uint16_t a = 0x3042;  // HIRAGANA LETTER A
    CHECK(font.Width(a) > 0 && font.glyphW(a).y1 > font.glyphW(a).y0 && font.glyphW(a).u1 > font.glyphW(a).u0);
    CHECK(font.glyphW(0x4e00 - 1).advance == font.glyph(0xff).advance);  // a character the font lacks: the low byte
    // one frame with 300 characters: the cache doubles until they fit
    for (size_t i = 0; i < 300; ++i) font.glyphW(kanji[i]);
    stats = sf::GetStats();
    CHECK(stats.wideCells >= 300 && stats.wideCells < 600);  // 512 cells in whole rows
    const int cells = stats.wideCells;
    // later frames with other characters: cells of characters no recent frame drew are reused
    for (int f = 0; f < 4; ++f) frame();
    for (size_t i = 300; i < kanji.size() && i < 600; ++i) font.glyphW(kanji[i]);
    CHECK(sf::GetStats().wideCells == cells);
    // a character drawn again after its cell went: drawn anew
    for (int f = 0; f < 4; ++f) frame();
    const Font::Glyph g = font.glyphW(kanji[0]);
    CHECK(g.u1 > g.u0 && g.v1 > g.v0);
    std::printf("sharp fonts: %d atlases, %zu KB texels, %zu KB originals, %d / %d cells\n", sf::GetStats().fonts,
                sf::GetStats().textureBytes / 1024, sf::GetStats().originalBytes / 1024, sf::GetStats().wideUsed,
                sf::GetStats().wideCells);

    // Both a package and the unpacked fallback need all four atlases with sharp fonts on or off.
    LocationCleanup();
    const auto available = AvailableLanguages();
    CHECK(std::find(available.begin(), available.end(), kLanguageRussian) != available.end());
    CHECK(SetupLanguage(kLanguageRussian));
    for (bool sharp : {false, true}) {
        sf::SetSharp(sharp);
        CHECK(sf::GetStats().fonts == 4);
        for (auto& e : fonts)
            for (char16_t c : std::u16string_view(u"Ёжик Щука Йод ё"))
                if (c != u' ') {
                    const auto& glyph = e.font->glyphW(c);
                    CHECK(glyph.advance && glyph.u1 > glyph.u0 && glyph.v1 > glyph.v0);
                }
        frame();
    }
    sf::SetSharp(false);
    // back to English: no atlases with the option off
    LocationCleanup();
    CHECK(SetupLanguage(kLanguageEnglish));
    CHECK(sf::GetStats().fonts == 0);
    sf::SetSharp(true);
    CHECK(sf::GetStats().fonts == 3);
    FreeLevel();
    CHECK(sf::GetStats().fonts == 0);

    // The PC version's own menu fonts (cpg12 / cpg14: the pause menu), and characters that resemble themselves turned
    // round (OCR-A's '5', Console's '1' and 'J') are drawn from outlines, in every font of a mission.
    if (const char* pc = std::getenv("FSW_TEST_PC_INSTALL"); pc && *pc) {
        MMI::SetBOLTPath(pc);
        ResetFSWFileSystem();
        CHECK(SetupLanguage(kLanguageEnglish));
        GameState mission;
        CHECK(LoadLevel("D:\\Chapters\\Chapter1_2.pak", mission));
        InitLevel();
        int menus = 0;
        for (auto& f : CurrentLevel()->fonts) {
            menus += std::string(f.font.path()).find("cpg") != std::string::npos;
            for (int c = '!'; c <= '~'; ++c)
                if (std::isalnum(c) || c == '.' || c == ',' || c == '?' || c == '!' || c == '-' || c == ':' || c == '_') CHECK(sf::DrawnFromOutline(&f.font, c));
            for (int c : {0xc4, 0xd6, 0xdc, 0xe4, 0xf6, 0xfc, 0xe0, 0xe8, 0xe9, 0xea, 0xe7, 0xf1, 0xf3, 0xf9}) CHECK(sf::DrawnFromOutline(&f.font, c));
        }
        CHECK(menus == 2 && sf::GetStats().fonts == int(CurrentLevel()->fonts.size()));
        FreeLevel();
    }
    std::printf("sharp_fonts_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures;
}
