#include "main/sharp_fonts.h"
#include "import/pc/pak.h"
#ifdef __vita__
#include "platform/gxm_texture.h"
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "interface/asian_font.h"
#include "interface/font.h"
#include "interface/outline_font.h"
#include "main/level.h"
#include "main/location.h"
#include "mmi/system.h"
#include "render/compact_texture.h"
#include "render/display_list.h"
#include "render/draw2d.h"

// the bundled outline fonts (fsw/data/fonts/)
#include "font_ocra.h"
#include "font_console.h"
#ifndef __vita__
#include "font_caps.h"
#endif
#include "font_cjk_jp.h"
#include "font_cjk_kr.h"

namespace fsw::sharpfonts {
namespace {

using namespace fsw::outline;
using fsw::render::Textures;
using fsw::render::TextureId;

Face gOcr, gConsole, gCaps, gJp, gKr;
bool gLoaded = false;

void LoadFaces() {
    if (gLoaded) return;
    gLoaded = true;
    gOcr.load(font_ocra);
    gConsole.load(font_console);
#ifndef __vita__  // (two more atlases, about 0.6 MB there: the Vita keeps the PC version's bitmaps)
    gCaps.load(font_caps);
#endif
    gJp.load(font_cjk_jp);
    gKr.load(font_cjk_kr);
    MMI::BootLog("sharp fonts: OCR-A %d, Console %d, small caps %d, CJK jp %d kr %d", gOcr.ok, gConsole.ok, gCaps.ok, gJp.ok, gKr.ok);
}

// The slots' characters: Windows-1252 (the fonts hold its 0x80..0x9f letters: Euro, OE, S / Z caron, trade mark...)
uint32_t SlotCodepoint(int slot) {
    static const uint16_t k80[32] = {0x20ac, 0, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160,
                                     0x2039, 0x0152, 0, 0x017d, 0, 0, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013,
                                     0x2014, 0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0, 0x017e, 0x0178};
    if (slot < 0x20 || slot == 0x7f) return 0;
    if (slot >= 0x80 && slot < 0xa0) return k80[slot - 0x80];
    return uint32_t(slot);
}

// Latin-1 letters as letter + accent (Unicode's canonical decompositions); the accent's spacing forms
struct Decomposition { uint16_t ch, base; char mark; };
constexpr Decomposition kDecompositions[] = {
    {0xc0, 'A', 'G'}, {0xc1, 'A', 'A'}, {0xc2, 'A', 'C'}, {0xc3, 'A', 'T'}, {0xc4, 'A', 'D'}, {0xc5, 'A', 'R'},
    {0xc7, 'C', 'Z'}, {0xc8, 'E', 'G'}, {0xc9, 'E', 'A'}, {0xca, 'E', 'C'}, {0xcb, 'E', 'D'}, {0xcc, 'I', 'G'},
    {0xcd, 'I', 'A'}, {0xce, 'I', 'C'}, {0xcf, 'I', 'D'}, {0xd1, 'N', 'T'}, {0xd2, 'O', 'G'}, {0xd3, 'O', 'A'},
    {0xd4, 'O', 'C'}, {0xd5, 'O', 'T'}, {0xd6, 'O', 'D'}, {0xd9, 'U', 'G'}, {0xda, 'U', 'A'}, {0xdb, 'U', 'C'},
    {0xdc, 'U', 'D'}, {0xdd, 'Y', 'A'}, {0xe0, 'a', 'G'}, {0xe1, 'a', 'A'}, {0xe2, 'a', 'C'}, {0xe3, 'a', 'T'},
    {0xe4, 'a', 'D'}, {0xe5, 'a', 'R'}, {0xe7, 'c', 'Z'}, {0xe8, 'e', 'G'}, {0xe9, 'e', 'A'}, {0xea, 'e', 'C'},
    {0xeb, 'e', 'D'}, {0xec, 0x131, 'G'}, {0xed, 0x131, 'A'}, {0xee, 0x131, 'C'}, {0xef, 0x131, 'D'},
    {0xf1, 'n', 'T'}, {0xf2, 'o', 'G'}, {0xf3, 'o', 'A'}, {0xf4, 'o', 'C'}, {0xf5, 'o', 'T'}, {0xf6, 'o', 'D'},
    {0xf9, 'u', 'G'}, {0xfa, 'u', 'A'}, {0xfb, 'u', 'C'}, {0xfc, 'u', 'D'}, {0xfd, 'y', 'A'}, {0xff, 'y', 'D'},
    {0x9f, 'Y', 'D'},
};
// the accent glyphs to try, in order (spacing accents, then ASCII's)
const uint16_t* MarkCodepoints(char mark) {
    static const uint16_t g[] = {0x2cb, 0x60, 0}, a[] = {0xb4, 0x2ca, 0}, c[] = {0x2c6, 0x5e, 0},
                          t[] = {0x2dc, 0x7e, 0}, d[] = {0xa8, 0}, r[] = {0x2da, 0xb0, 0}, z[] = {0xb8, 0};
    switch (mark) {
    case 'G': return g;
    case 'A': return a;
    case 'C': return c;
    case 'T': return t;
    case 'D': return d;
    case 'R': return r;
    default: return z;
    }
}

// the original's slot as coverage (GS alpha 0x80 = 1)
// A slot's texels: its texture window holds the centres of the box's first and last texels (Draw3D widens it by half
// a texel each side), so the cell is one texel wider and taller than the box; (offX, offY) is the box's corner in it.
struct Cell { int x = 0, y = 0, w = 0, h = 0; float offX = 0, offY = 0; };

// below: the slot holds another picture than the character (a blurred overlap of about 0.5 or more is the same
// letter in the two designs; thin strokes and punctuation score lower)
constexpr float kMinSimilarity = 0.1f;
constexpr float kInkEdge = 0.2f;  // font pixels a letter keeps from the first edges of its cell
constexpr float kMinFontSimilarity = 0.6f;  // the median of A-Z, a-z: the font's table and texture agree
// The glyph cache's first size, in cells: a full Japanese / Korean menu page or briefing shows fewer different
// characters; the least recently used cells are reused, and the cache doubles only when one frame needs more.
constexpr int kWideInitialCells = 64;
constexpr uint32_t kWideKeepFrames = 3;  // a cell used this recently is not reused (shown frames may still draw it)
constexpr uint64_t kRetireFrames = 3;    // shown frames after which a replaced texture is no longer drawn

uint32_t Texel(float a) {
    return a > 0 ? 0x00ffffffu | uint32_t(std::lround(std::min(1.0f, a) * 128.0f)) << 24 : 0;
}
float Coverage(uint32_t px) { return float(px >> 24) / 128.0f; }

// What a font's slots become, found once per font (at the original's size; the same at every output scale)
struct Analysis {
    bool ok = false;
    float fontScale = 0;  // font pixels per outline unit
    float baselinePen = 0;
    struct Slot {
        bool cell = false;     // the slot has a box and texels
        bool outline = false;  // redrawn from the outline font (else the original scaled up)
        Cell c;
        std::vector<Placed> parts;
        Ink markFromOriginal;  // an accent the outline font lacks: the original's texels in this box
    } slots[256];
    int counts[4] = {};  // outline, composed, scaled bitmap, empty
    std::string fallbacks;
};
std::map<uint64_t, std::shared_ptr<const Analysis>> gAnalyses;  // by font and bitmap (the same in every level)

// The original texture's coverage, one byte per texel (GS alpha, 0x80 = 1)
bool ReadAlpha(const fsw::render::TextureImage& img, std::vector<uint8_t>& out) {
    const size_t W = size_t(img.width), H = size_t(img.height);
    out.assign(W * H, 0);
    if (!img.levels.empty() && img.levels[0].size() >= W * H) {
        for (size_t i = 0; i < W * H; ++i) out[i] = uint8_t(std::min<uint32_t>(img.levels[0][i] >> 24, 0xff));
        return true;
    }
#ifndef __vita__
    if (img.compact) {
        const auto top = fsw::render::ExpandCompact(*img.compact, img.width, img.height, 1);
        if (top.size() != W * H) return false;
        for (size_t i = 0; i < W * H; ++i) out[i] = uint8_t(top[i] >> 24);
        return true;
    }
#endif
#ifdef __vita__
    if (const auto* p = img.prepared.get(); p && p->format) {  // a PC / Xbox level's UBC blocks
        fsw::render::TextureImage decoded;
        if (!fsw::pc::decodePrepared({p->format, p->bits, p->offset, unsigned(W), unsigned(H), unsigned(img.levels.size()),
                                      p->bytes}, decoded) || decoded.levels[0].size() < W * H) return false;
        for (size_t i = 0; i < W * H; ++i) out[i] = uint8_t(std::min<uint32_t>(decoded.levels[0][i] >> 24, 0xff));
        return true;
    }
    if (const auto* p = img.prepared.get())
        return fsw::gxm::TextureCoverage(*p, unsigned(W), unsigned(H), out);
#endif
    return false;
}

uint64_t Hash(const std::string& name, const std::vector<uint8_t>& alpha, int w) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&h](uint8_t b) { h = (h ^ b) * 1099511628211ull; };
    for (char c : name) mix(uint8_t(c));
    for (int i = 0; i < 4; ++i) mix(uint8_t(w >> (i * 8)));
    for (uint8_t a : alpha) mix(a);
    return h;
}

// A level font and its atlas
class FontState final : public Font::WideGlyphs {
public:
    Font* font = nullptr;
    XBSurfaceRef* surface = nullptr;
    std::string name;
    // the original, restored when the atlas goes
    fsw::render::Material2D material;
    Font::Glyph glyphs[256];
    float halfU = 0, halfV = 0;
    int W = 0, H = 0;
    std::vector<uint8_t> alpha;
    const Face* face = nullptr;  // the outline font for its slots
    std::shared_ptr<const Analysis> analysis;
    int em = 0;
    // the atlas
    TextureId texture = 0;
    bool dynamic = false;  // a glyph cache (written in place)
    float scale = 1;
    int width = 0, latinHeight = 0, height = 0;
    // the glyph cache: cells of an em square (plus the draws' half texel each side) below the Latin area
    int cellW = 0, pad = 0, columns = 0, capacity = 0, used = 0;
    struct Wide { Font::Glyph g; int cell; float v0px, v1px; uint32_t lastUse; };
    std::unordered_map<uint32_t, Wide> wide;
    std::unordered_set<uint32_t> missing;
    std::vector<uint32_t> cellOwner;
    bool dirty = false;

    float orig(int x, int y) const {
        return x < 0 || y < 0 || x >= W || y >= H ? 0.0f : std::min(1.0f, float(alpha[size_t(y * W + x)]) / 128.0f);
    }
    const Font::Glyph* Find(uint32_t ch) override;
    void Analyse();
    void Restore();
    void Apply(float scale, bool sharp, bool wideGlyphs);
    void Grow(int cells);
    void ApplyV();
};

std::vector<std::unique_ptr<FontState>> gFonts;
struct Retired { TextureId id; uint64_t serial; };
std::vector<Retired> gRetired;
bool gSharp = true;
int gOutputHeight = 480;
float gScale = 0;                  // the atlases' scale (0: none built)
// The faces for the characters past the slots: the menu language's, then the loaded table's when that is another one
// (Japanese lessons under English menus on the Japanese disc).
struct WideFaces {
    const Face *menu = nullptr, *table = nullptr;
    explicit operator bool() const { return menu || table; }
    bool operator==(const WideFaces&) const = default;
};
WideFaces gCjkApplied;             // the faces the atlases were built for
uint32_t gFrame = 0;

void Retire(TextureId id) {
    if (id) gRetired.push_back({id, fsw::render::GetDisplay().shownSerial()});
}

const Face* FaceOf(int language) {
    LoadFaces();
    const Face* f = language == kLanguageJapanese ? &gJp : language == kLanguageKorean ? &gKr :
                    language == kLanguageRussian ? &gConsole : nullptr;
    return f && f->ok ? f : nullptr;
}

WideFaces CjkFaces() {
    WideFaces r{FaceOf(LocationCurrLanguage()), FaceOf(LocationTableLanguage())};
    if (r.menu == r.table) r.table = nullptr;
    return r;
}

// The install's own font of a language (interface/asian_font.h), read when first needed; null when it has none.
struct DiscFont {
    AsianFont font;
    int baseline = 0;  // below the last row of 'H'
};
const DiscFont* DiscFontOf(int language) {
    static std::map<int, std::unique_ptr<DiscFont>> fonts;
    if (language != kLanguageJapanese && language != kLanguageKorean) return nullptr;
    const auto [it, first] = fonts.try_emplace(language);
    if (!first) return it->second.get();
    auto d = std::make_unique<DiscFont>();
    const std::vector<uint8_t> file = LocationLanguageFont(language);
    if (file.empty() || !d->font.Read(file.data(), file.size())) return nullptr;
    d->baseline = d->font.Height() * 4 / 5;
    if (const auto* g = d->font.Find('H'))
        for (int y = 0; y < g->height; ++y)
            for (int x = 0; x < g->width; ++x)
                if (d->font.At(*g, x, y) > 1) d->baseline = y + 1;
    MMI::BootLog("sharp fonts: the disc's %s font, %zu characters of %d rows", LocationGetLanguageName(language), d->font.Count(),
                 d->font.Height());
    it->second = std::move(d);
    return it->second.get();
}

float ScaleFor(int height) {
    // atlas texels per original texel: the output's scale of the 640 x 480 picture, in eighths
    return std::clamp(std::ceil(float(height) / 480.0f * 8.0f) / 8.0f, 1.0f, 8.0f);
}

void FontState::Analyse() {
    auto a = std::make_shared<Analysis>();
    analysis = a;
    if (!face || !face->ok) return;
    auto cellOf = [&](int c, Cell& cell) {
        const Font::Glyph& g = glyphs[c];
        if (g.x1 <= g.x0 || g.y1 <= g.y0 || g.u1 <= g.u0 || g.v1 <= g.v0) return false;
        const float u0 = g.u0 * float(W), v0 = g.v0 * float(H);
        cell.x = std::max(0, int(std::floor(u0 - 0.499f))), cell.y = std::max(0, int(std::floor(v0 - 0.499f)));
        cell.offX = u0 - float(cell.x), cell.offY = v0 - float(cell.y);
        const int bw = int(std::lround((g.u1 - g.u0) * float(W))), bh = int(std::lround((g.v1 - g.v0) * float(H)));
        cell.w = std::min(int(std::ceil(u0 + float(bw) + 0.499f)), W) - cell.x;
        cell.h = std::min(int(std::ceil(v0 + float(bh) + 0.499f)), H) - cell.y;
        return cell.w > 0 && cell.h > 0 && bw == g.x1 - g.x0 && bh == g.y1 - g.y0;
    };
    Plane original(W, H);
    for (int i = 0; i < W * H; ++i) original.a[size_t(i)] = orig(i % W, i / W);
    // the font's scale and baseline from 'H': its ink against the outline's cap height
    Cell hc;
    Box hb;
    if (!cellOf('H', hc) || !GlyphBox(*face, face->glyph('H'), hb)) return;
    const Ink hi = InkOf(original, hc.x, hc.y, hc.x + hc.w, hc.y + hc.h);
    if (!hi.any) return;
    a->fontScale = float(hi.y1 - hi.y0) / (hb.y1 - hb.y0);
    a->baselinePen = float(glyphs['H'].y0) + float(hi.y1 - hc.y) - hc.offY;  // pen-relative

    std::vector<float> letterScores;
    for (int c = 0; c < 256; ++c) {
        Analysis::Slot& slot = a->slots[c];
        Cell& cell = slot.c;
        if (!cellOf(c, cell)) continue;
        slot.cell = true;
        const Font::Glyph& g = glyphs[c];
        Plane ref(cell.w, cell.h), mine(cell.w, cell.h);
        for (int y = 0; y < cell.h; ++y)
            for (int x = 0; x < cell.w; ++x) ref.a[size_t(y * cell.w + x)] = orig(cell.x + x, cell.y + y);
        const Ink ink = InkOf(ref, 0, 0, cell.w, cell.h);
        if (!ink.any) {
            ++a->counts[3];
            continue;
        }
        const float baseline = a->baselinePen - float(g.y0) + cell.offY;
        const float centre = float(ink.x0 + ink.x1) * 0.5f;
        std::vector<Placed>& parts = slot.parts;
        Ink markInk;
        bool markOriginal = false;
        const uint32_t cp = SlotCodepoint(c);
        const int direct = face->glyph(cp);
        const int dash = c == 0x96 || c == 0x97 ? face->glyph('-') : 0;
        Box db;
        if (direct && cp != ' ') {
            // (the original's ink: from the cell's first texel up to its last, which is the gap to the next cell)
            parts.push_back(PlaceText(*face, direct, a->fontScale, baseline, centre, kInkEdge, float(cell.w) - 1, kInkEdge,
                                      float(cell.h) - 1));
        } else if (GlyphBox(*face, dash, db)) {
            // a dash the outline font lacks (OCR-A's en / em dash): its hyphen at the original's length
            Placed r;
            r.face = face, r.glyph = dash, r.sy = a->fontScale;
            r.sx = float(ink.x1 - ink.x0) / (db.x1 - db.x0);
            r.ox = float(ink.x0) - db.x0 * r.sx;
            r.oy = float(ink.y0 + ink.y1) * 0.5f + (db.y0 + db.y1) * 0.5f * r.sy;
            parts.push_back(r);
        } else {
            for (const Decomposition& d : kDecompositions) {
                if (d.ch != c) continue;
                int base = face->glyph(d.base);
                const bool dotless = !base && d.base == 0x131;  // 'i' without its dot (the rows above the letter)
                if (dotless) base = face->glyph('i');
                if (!base) break;
                // the original's two parts: the letter's rows (as tall as the letter's own slot; dotless i: 'x')
                // and the accent's rows above them (the cedilla: below)
                const bool below = d.mark == 'Z';
                Cell bc;
                if (!cellOf(d.base == 0x131 ? 'x' : d.base, bc)) break;
                const Ink bi = InkOf(original, bc.x, bc.y, bc.x + bc.w, bc.y + bc.h);
                const int letterH = bi.any ? bi.y1 - bi.y0 : 0;
                if (letterH <= 0 || letterH >= ink.y1 - ink.y0) break;
                const int split = below ? ink.y0 + letterH : ink.y1 - letterH;
                const Ink letter = below ? InkOf(ref, 0, ink.y0, cell.w, split) : InkOf(ref, 0, split, cell.w, cell.h);
                markInk = below ? InkOf(ref, 0, split, cell.w, cell.h) : InkOf(ref, 0, 0, cell.w, split);
                if (!letter.any || !markInk.any) break;
                if (dotless) {
                    parts.push_back(PlaceText(*face, base, a->fontScale, baseline, float(letter.x0 + letter.x1) * 0.5f,
                                              kInkEdge, float(cell.w) - 1, kInkEdge, float(cell.h) - 1));
                    parts.back().clipTop = float(split);
                } else {
                    parts.push_back(PlaceText(*face, base, a->fontScale, baseline, float(letter.x0 + letter.x1) * 0.5f,
                                              kInkEdge, float(cell.w) - 1, below ? kInkEdge : float(split),
                                              below ? float(split) : float(cell.h) - 1));
                }
                int mark = 0;
                for (const uint16_t* m = MarkCodepoints(d.mark); *m && !mark; ++m) mark = face->glyph(*m);
                if (mark)
                    parts.push_back(PlaceFit(*face, mark, float(markInk.x0), float(markInk.y0), float(markInk.x1),
                                             float(markInk.y1)));
                else
                    markOriginal = true;
                break;
            }
        }
        // the parts at the original's size against the original
        bool outline = !parts.empty() && parts.front().face;
        if (outline) {
            for (const Placed& p : parts) Draw(p, 1.0f, 0, 0, mine, 0, 0, cell.w, cell.h);
            if (markOriginal)
                for (int y = markInk.y0; y < markInk.y1; ++y)
                    for (int x = markInk.x0; x < markInk.x1; ++x)
                        mine.a[size_t(y * cell.w + x)] = std::max(mine.a[size_t(y * cell.w + x)], ref.at(x, y));
            const float s = Similarity(ref, mine);
            if (std::isalpha(c) && c < 0x80) letterScores.push_back(s);
            // the outline font's character turned round (OCR-A's U+00BF is a '?' of ANSI X3.17's alternates). Only this
            // slot: a '5', or a 'J' or '1' a pixel off, also resembles its own turned picture more.
            if (c == 0xbf) {
                Plane turned(mine.w, mine.h);
                for (size_t i = 0; i < mine.a.size(); ++i) turned.a[i] = mine.a[mine.a.size() - 1 - i];
                if (Similarity(ref, turned) > s + 0.1f) outline = false;
            }
            if (s < kMinSimilarity) outline = false;
        }
        slot.outline = outline;
        if (outline) {
            ++a->counts[markOriginal || parts.size() > 1 ? 1 : 0];
            if (markOriginal) slot.markFromOriginal = markInk;
        } else {
            ++a->counts[2];
            parts.clear();
            char b[8];
            std::snprintf(b, sizeof b, " %02x", c);
            a->fallbacks += b;
        }
    }
    if (!letterScores.empty()) {
        std::nth_element(letterScores.begin(), letterScores.begin() + letterScores.size() / 2, letterScores.end());
        const float median = letterScores[letterScores.size() / 2];
        if (median < kMinFontSimilarity) {
            // (PAL's ocraext10: its glyph table belongs to another export of the texture; the game does not use it)
            MMI::BootLog("sharp fonts: %s kept: its letters do not match the outline font (median %.2f)", name.c_str(),
                         double(median));
            return;
        }
    }
    a->ok = true;
    MMI::BootLog("sharp fonts: %s: %d outline, %d composed, %d scaled bitmap, %d empty%s%s", name.c_str(),
                 a->counts[0], a->counts[1], a->counts[2], a->counts[3], a->fallbacks.empty() ? "" : "; bitmap slots",
                 a->fallbacks.c_str());
}

void FontState::Restore() {
    if (!texture) return;
    for (int c = 0; c < 256; ++c) font->SetGlyph(c, glyphs[c]);
    font->SetHalfTexel(halfU, halfV);
    font->SetWideGlyphs(nullptr);
    surface->material = material;
    Retire(texture);
    texture = 0;
    wide.clear();
    missing.clear();
    cellOwner.clear();
    capacity = used = 0;
    dirty = false;
}

void FontState::ApplyV() {
    for (int c = 0; c < 256; ++c) {
        if (glyphs[c].v1 <= glyphs[c].v0) continue;
        Font::Glyph g = font->glyph(c);
        g.v0 = glyphs[c].v0 * float(latinHeight) / float(height);
        g.v1 = glyphs[c].v1 * float(latinHeight) / float(height);
        font->SetGlyph(c, g);
    }
    font->SetHalfTexel(halfU, halfV * float(latinHeight) / float(height));
    for (auto& [ch, w] : wide) {
        w.g.v0 = w.v0px / float(height);
        w.g.v1 = w.v1px / float(height);
    }
}

// The atlas at `scale`: the slots redrawn (sharp) or the original scaled up; with a glyph cache when asked for
void FontState::Apply(float atlasScale, bool sharp, bool wideGlyphs) {
    Restore();
    sharp = sharp && analysis && analysis->ok;
    if (!sharp && !wideGlyphs) return;
    scale = atlasScale;
    width = int(std::lround(float(W) * scale));
    latinHeight = height = int(std::lround(float(H) * scale));
    std::vector<uint32_t> pixels(size_t(width) * size_t(height), 0);
    auto put = [&](int x, int y, float a) {
        // (neighbouring cells share their edge texels: the larger coverage)
        uint32_t& px = pixels[size_t(y) * size_t(width) + size_t(x)];
        if (a > Coverage(px)) px = Texel(a);
    };
    auto orig1 = [&](const Cell& cell, int x, int y) {
        return x < 0 || y < 0 || x >= cell.w || y >= cell.h ? 0.0f : orig(cell.x + x, cell.y + y);
    };
    // the original slot scaled up (bilinear inside the slot), optionally only the box `only`; its outermost atlas texels stay empty (a neighbour's filtered draw reads that far)
    auto upscaled = [&](const Cell& cell, int ax0, int ay0, int ax1, int ay1, const Ink* only) {
        const int edge = scale > 1.0f ? 1 : 0;
        for (int y = ay0 + edge; y < ay1 - edge; ++y)
            for (int x = ax0 + edge; x < ax1 - edge; ++x) {
                const float sx = std::clamp((float(x) + 0.5f) / scale - float(cell.x) - 0.5f, 0.0f, float(cell.w - 1));
                const float sy = std::clamp((float(y) + 0.5f) / scale - float(cell.y) - 0.5f, 0.0f, float(cell.h - 1));
                const int ix = int(sx), iy = int(sy);
                const float fx = sx - float(ix), fy = sy - float(iy);
                auto at = [&](int px, int py) {
                    if (only && (px < only->x0 || py < only->y0 || px >= only->x1 || py >= only->y1)) return 0.0f;
                    return orig1(cell, px, py);
                };
                put(x, y, (at(ix, iy) * (1 - fx) + at(ix + 1, iy) * fx) * (1 - fy) +
                              (at(ix, iy + 1) * (1 - fx) + at(ix + 1, iy + 1) * fx) * fy);
            }
    };
    for (int c = 0; c < 256; ++c) {
        if (!analysis || !analysis->slots[c].cell) {
            // (no analysis: a font without an outline face, drawn scaled up for the glyph cache)
            if (analysis && analysis->ok) continue;
            const Font::Glyph& g = glyphs[c];
            if (g.u1 <= g.u0 || g.v1 <= g.v0) continue;
            Cell cell;
            cell.x = std::max(0, int(std::floor(g.u0 * float(W) - 0.499f)));
            cell.y = std::max(0, int(std::floor(g.v0 * float(H) - 0.499f)));
            cell.w = std::min(int(std::ceil(g.u1 * float(W) + 0.499f)), W) - cell.x;
            cell.h = std::min(int(std::ceil(g.v1 * float(H) + 0.499f)), H) - cell.y;
            if (cell.w <= 0 || cell.h <= 0) continue;
            upscaled(cell, int(std::lround(float(cell.x) * scale)), int(std::lround(float(cell.y) * scale)),
                     int(std::lround(float(cell.x + cell.w) * scale)), int(std::lround(float(cell.y + cell.h) * scale)),
                     nullptr);
            continue;
        }
        const Analysis::Slot& slot = analysis->slots[c];
        const Cell& cell = slot.c;
        const int ax0 = int(std::lround(float(cell.x) * scale)), ay0 = int(std::lround(float(cell.y) * scale));
        const int ax1 = int(std::lround(float(cell.x + cell.w) * scale));
        const int ay1 = int(std::lround(float(cell.y + cell.h) * scale));
        if (sharp && slot.outline) {
            Plane big(ax1 - ax0, ay1 - ay0);
            // (the cell's place in the atlas is not whole texels: the rest goes into the drawing, so all letters
            // of a line stand on the same height)
            const float fx = float(cell.x) * scale - float(ax0), fy = float(cell.y) * scale - float(ay0);
            for (const Placed& p : slot.parts) Draw(p, scale, fx, fy, big, 0, 0, big.w, big.h);
            // (clear of the cell's edges: the filtered draw of a neighbour in the atlas reads that far)
            const float left = fx + 0.5f, top = fy + 0.5f;
            const float right = fx + (float(cell.w) - 1) * scale, bottom = fy + (float(cell.h) - 1) * scale;
            for (int y = 0; y < big.h; ++y)
                for (int x = 0; x < big.w; ++x)
                    if (float(x) + 0.5f > left && float(x) + 0.5f < right && float(y) + 0.5f > top && float(y) + 0.5f < bottom)
                        put(ax0 + x, ay0 + y, big.at(x, y));
            if (slot.markFromOriginal.any) upscaled(cell, ax0, ay0, ax1, ay1, &slot.markFromOriginal);
        } else {
            upscaled(cell, ax0, ay0, ax1, ay1, nullptr);
        }
    }
    dynamic = wideGlyphs;
    if (dynamic) {
        texture = Textures().createDynamic(width, height);
        if (uint32_t* t = Textures().texels(texture)) std::copy(pixels.begin(), pixels.end(), t);
        // the cache's cells: an em square and the draws' half texel each side
        pad = int(std::ceil(scale * 0.5f)) + 1;
        cellW = int(std::ceil(float(em) * scale)) + 2 * pad;
        columns = std::max(1, width / cellW);
    } else {
        // a fixed picture: the store drops its texels once uploaded
        texture = Textures().create(width, height, {std::move(pixels)});
    }
    if (!texture) return;
    surface->material.texture = texture;
    surface->material.sampler.mag = surface->material.sampler.min = fsw::render::Filter::Linear;
    ApplyV();
    if (dynamic) font->SetWideGlyphs(this);
}

void FontState::Grow(int cells) {
    const int rows = (cells + columns - 1) / columns;
    const int newHeight = latinHeight + rows * cellW;
    if (newHeight <= height) return;
    const TextureId grown = Textures().createDynamic(width, newHeight);
    uint32_t* dst = Textures().texels(grown);
    const uint32_t* src = Textures().texels(texture);
    if (!dst || !src) {
        Textures().destroy(grown);
        return;
    }
    std::copy(src, src + size_t(width) * size_t(height), dst);
    std::fill(dst + size_t(width) * size_t(height), dst + size_t(width) * size_t(newHeight), 0u);
    Retire(texture);
    texture = grown;
    height = newHeight;
    capacity = rows * columns;
    cellOwner.resize(size_t(capacity), 0);
    surface->material.texture = texture;
    ApplyV();
    dirty = true;
    MMI::BootLog("sharp fonts: %s glyph cache %d x %d (%d cells of %d texels, em %d)", name.c_str(), width, height,
                 capacity, cellW, em);
}

const Font::Glyph* FontState::Find(uint32_t ch) {
    if (auto it = wide.find(ch); it != wide.end()) {
        it->second.lastUse = gFrame;
        return &it->second.g;
    }
    if (!dynamic || CjkFaces() != gCjkApplied || missing.count(ch)) return nullptr;
    // With sharp fonts off, the disc's own characters first; else the outline fonts, the language's before the others
    // (a mixed text), then the disc's.
    const DiscFont* disc = nullptr;
    const AsianFont::Glyph* bitmap = nullptr;
    auto fromDisc = [&] {
        for (int language : {LocationCurrLanguage(), LocationTableLanguage()})
            if (const DiscFont* d = bitmap ? nullptr : DiscFontOf(language); d && (bitmap = d->font.Find(ch))) disc = d;
    };
    if (!gSharp) fromDisc();
    const Face* f = nullptr;
    int glyph = 0;
    for (const Face* face : {gCjkApplied.menu, gCjkApplied.table, FaceOf(kLanguageJapanese), FaceOf(kLanguageKorean),
                             FaceOf(kLanguageRussian)})
        if (!bitmap && !glyph && face && (glyph = face->glyph(ch))) f = face;
    if (!bitmap && !glyph) fromDisc();
    if ((!bitmap && !glyph) || em <= 0) {
        missing.insert(ch);
        return nullptr;
    }
    // a free cell, else the least recently used one no recent frame drew, else a larger cache
    int cell = -1;
    if (used < capacity) cell = used++;
    else if (capacity) {
        auto lru = wide.end();
        for (auto it = wide.begin(); it != wide.end(); ++it)
            if (gFrame - it->second.lastUse >= kWideKeepFrames && (lru == wide.end() || it->second.lastUse < lru->second.lastUse))
                lru = it;
        if (lru != wide.end()) {
            cell = lru->second.cell;
            wide.erase(lru);
        }
    }
    if (cell < 0) {
        Grow(std::max(kWideInitialCells, capacity * 2));
        if (used < capacity) cell = used++;
    }
    uint32_t* texels = Textures().texels(texture);
    if (cell < 0 || !texels) return nullptr;
    cellOwner[size_t(cell)] = ch;
    // the cell: em wide, the face's typographic ascent / descent around the Latin baseline (a disc font's rows: its own
    // line height fitted to the em)
    int ascent = 0, descent, gap, advanceUnits, bearing;
    float units;
    if (disc) {
        units = float(em) / float(disc->font.Height());
        ascent = disc->baseline, advanceUnits = bitmap->width;
    } else {
        if (!stbtt_GetFontVMetricsOS2(&f->info, &ascent, &descent, &gap)) stbtt_GetFontVMetrics(&f->info, &ascent, &descent, &gap);
        units = stbtt_ScaleForMappingEmToPixels(&f->info, float(em));
        stbtt_GetGlyphHMetrics(&f->info, glyph, &advanceUnits, &bearing);
    }
    const int advance = std::clamp(int(std::lround(float(advanceUnits) * units)), 1, std::min(em, 255));
    const int baseline = int(std::lround(analysis && analysis->ok ? analysis->baselinePen : float(em) * 0.8f));
    Font::Glyph g;
    g.ch = uint8_t(ch);
    g.advance = uint8_t(advance);
    const int top = std::max(0, baseline - int(std::lround(float(ascent) * units)));
    g.x0 = 0, g.x1 = uint8_t(advance), g.y0 = uint8_t(std::min(top, 255)), g.y1 = uint8_t(std::min(top + em, 255));
    const int col = cell % columns, row = cell / columns;
    const int x0 = col * cellW, y0 = latinHeight + row * cellW;
    for (int y = 0; y < cellW; ++y) std::fill_n(texels + size_t(y0 + y) * size_t(width) + size_t(x0), cellW, 0u);
    const int side = int(std::ceil(float(em) * scale));
    Plane p(side, side);
    // the face's baseline at (baseline - top) below the cell's top, in atlas texels
    if (disc) {
        // the bitmap, bilinear, 4 x 4 samples per atlas texel (it is larger than the em at low resolutions)
        const float perTexel = 1.0f / (units * scale), rise = float(baseline - top) * scale - float(disc->baseline) * units * scale;
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x) {
                float sum = 0;
                for (int k = 0; k < 16; ++k) {
                    const float sx = (float(x) + (float(k % 4) + 0.5f) * 0.25f) * perTexel - 0.5f;
                    const float sy = (float(y) - rise + (float(k / 4) + 0.5f) * 0.25f) * perTexel - 0.5f;
                    const int ix = int(std::floor(sx)), iy = int(std::floor(sy));
                    const float fx = sx - float(ix), fy = sy - float(iy);
                    auto at = [&](int px, int py) { return float(disc->font.At(*bitmap, px, py)); };
                    sum += (at(ix, iy) * (1 - fx) + at(ix + 1, iy) * fx) * (1 - fy) +
                           (at(ix, iy + 1) * (1 - fx) + at(ix + 1, iy + 1) * fx) * fy;
                }
                p.a[size_t(y * side + x)] = sum / 48.0f;
            }
    } else {
        Rasterise(*f, glyph, units * scale, units * scale, 0.0f, float(baseline - top) * scale, p, 0, 0, side, side);
    }
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
            if (const float a = p.at(x, y); a > 0)
                texels[size_t(y0 + pad + y) * size_t(width) + size_t(x0 + pad + x)] = Texel(a);
    const float cx = float(x0 + pad), cy = float(y0 + pad);
    g.u0 = cx / float(width);
    g.u1 = (cx + float(advance) * scale) / float(width);
    Wide w{g, cell, cy, cy + float(em) * scale, gFrame};
    w.g.v0 = w.v0px / float(height);
    w.g.v1 = w.v1px / float(height);
    dirty = true;
    return &wide.emplace(ch, w).first->second.g;
}

void ApplyAll() {
    LoadFaces();
    gScale = ScaleFor(gOutputHeight);
    gCjkApplied = CjkFaces();
    for (auto& f : gFonts) f->Apply(gScale, gSharp, bool(gCjkApplied));
    const Stats s = GetStats();
    MMI::BootLog("sharp fonts: %s, x%.3f%s: %d atlases, %zu KB texels, %zu KB originals kept", gSharp ? "on" : "off",
                 double(gScale), gCjkApplied ? ", glyph cache" : "", s.fonts, s.textureBytes / 1024,
                 s.originalBytes / 1024);
}

}  // namespace

void SetOutputHeight(int height) {
    if (height <= 0 || height == gOutputHeight) return;
    gOutputHeight = height;
    if (!gFonts.empty() && ScaleFor(height) != gScale) ApplyAll();
}

void SetSharp(bool on) {
    if (on == gSharp) return;
    gSharp = on;
    if (!gFonts.empty()) ApplyAll();
}

bool Sharp() { return gSharp; }

bool CoversLanguage(int language) {
    LoadFaces();
    return (language == kLanguageRussian && gConsole.ok) || (language == kLanguageJapanese && gJp.ok) || (language == kLanguageKorean && gKr.ok);
}

bool HasCharacter(int language, uint32_t ch) {
    LoadFaces();
    const Face* f = FaceOf(language);
    return f && f->glyph(ch) != 0;
}

void LanguageChanged() {
    if (!gFonts.empty() && CjkFaces() != gCjkApplied) ApplyAll();
}

void Build(LoadedLevel& level) {
    Release();
    LoadFaces();
    for (auto& f : level.fonts) {
        if (f.surface < 0 || size_t(f.surface) >= level.surfaces.size()) continue;
        XBSurfaceRef& surface = level.surfaces[size_t(f.surface)];
        const fsw::render::TextureImage* img = Textures().get(surface.material.texture);
        if (!img || img->width <= 0 || img->height <= 0) continue;
        auto s = std::make_unique<FontState>();
        bool read = ReadAlpha(*img, s->alpha);
#ifdef __vita__
        // a PC / Xbox level's atlas already in GPU memory (level.cpp LoadPcCache): its cache record again
        if (fsw::render::TextureImage cached; !read && CachedPcTexels(surface.material.texture, cached))
            read = ReadAlpha(cached, s->alpha);
#endif
        if (!read) continue;
        s->font = &f.font, s->surface = &surface, s->material = surface.material;
        s->W = img->width, s->H = img->height;
        for (int c = 0; c < 256; ++c) s->glyphs[c] = f.font.glyph(c);
        s->halfU = f.font.halfTexelU(), s->halfV = f.font.halfTexelV();
        s->em = std::max(1, int(f.font.headerByte(5)));
        s->name = f.font.path();
        for (char& c : s->name) c = char(std::tolower(static_cast<unsigned char>(c)));
        s->face = s->name.find("ocraext") != std::string::npos ? &gOcr :
                  s->name.find("console") != std::string::npos ? &gConsole :
                  s->name.find("cpg") != std::string::npos && gCaps.ok ? &gCaps : nullptr;  // (the PC version's menus)
        const uint64_t key = Hash(s->name, s->alpha, s->W);
        if (auto it = gAnalyses.find(key); it != gAnalyses.end()) s->analysis = it->second;
        else {
            s->Analyse();
            gAnalyses[key] = s->analysis;
        }
        gFonts.push_back(std::move(s));
    }
    if (!gFonts.empty()) ApplyAll();
}

void Release() {
    if (gCjkApplied) {
        const Stats s = GetStats();
        MMI::BootLog("sharp fonts: level done: %zu KB texels, %d of %d cache cells used", s.textureBytes / 1024, s.wideUsed,
                     s.wideCells);
    }
    for (auto& f : gFonts) {
        if (f->font) f->font->SetWideGlyphs(nullptr);
        if (f->texture) Textures().destroy(f->texture);
    }
    // (the level's own textures go now too: nothing draws them any more)
    for (const Retired& r : gRetired) Textures().destroy(r.id);
    gRetired.clear();
    gFonts.clear();
    gScale = 0;
    gCjkApplied = {};
}

void Flush() {
    ++gFrame;
    for (auto& f : gFonts)
        if (f->dirty) {
            Textures().touch(f->texture);
            f->dirty = false;
        }
    const uint64_t shown = fsw::render::GetDisplay().shownSerial();
    size_t kept = 0;
    for (const Retired& r : gRetired) {
        if (shown >= r.serial + kRetireFrames) Textures().destroy(r.id);
        else gRetired[kept++] = r;
    }
    gRetired.resize(kept);
}

bool DrawnFromOutline(const Font* font, int slot) {
    for (const auto& f : gFonts)
        if (f->font == font && f->texture && f->analysis && f->analysis->ok) return slot >= 0 && slot < 256 && f->analysis->slots[slot].outline;
    return false;
}

Stats GetStats() {
    Stats s;
    for (auto& f : gFonts) {
        s.originalBytes += f->alpha.size();
        if (!f->texture) continue;
        ++s.fonts;
        s.textureBytes += size_t(f->width) * size_t(f->height) * 4;
        s.wideCells += f->capacity;
        s.wideUsed += int(f->wide.size());
    }
    return s;
}

}  // namespace fsw::sharpfonts
