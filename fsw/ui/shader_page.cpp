#include "ui/shader_page.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "font_cjk_jp.h"
#include "font_cjk_kr.h"
#include "font_console.h"
#include "interface/crc.h"
#include "interface/outline_font.h"
#include "main/location.h"
#include "main/menu_text.h"
#include "render/draw2d.h"

namespace ui {
using namespace fsw;

namespace {
constexpr float kWidth = 640, kHeight = 448;             // the picture, shown as 4:3
constexpr float kNarrow = kHeight * 4 / 3 / kWidth;      // how much narrower than high its pixels are
constexpr float kLetters = 17, kLine = 24;               // an em and the line around it
constexpr float kBarWidth = 260, kBarHeight = 7, kBarTop = 232, kTextTop = 200;
}  // namespace

ShaderPage::ShaderPage(int language, int pictureHeight) {
    std::u16string text;
    for (const int l : {language, int(kLanguageEnglish)}) {
        menutext::Setup(l);
        if (const char16_t* found = menutext::Find(CalcStrCRC("page.shaders")); found && text.empty()) text = found;
    }
    menutext::Clear();  // (the start of the game loads its own)

    outline::Face latin, asian;
    latin.load(font_console);
    if (language == kLanguageJapanese) asian.load(font_cjk_jp);
    if (language == kLanguageKorean) asian.load(font_cjk_kr);
    struct Letter { const outline::Face* face; int glyph; float scale, x; };
    std::vector<Letter> letters;
    const float pixels = float(std::max(pictureHeight, 240)) / kHeight;
    float x = 2;
    for (const char16_t c : text) {
        const outline::Face& face = asian.glyph(c) ? asian : latin;
        const int glyph = face.glyph(c);
        const float scale = stbtt_ScaleForMappingEmToPixels(&face.info, kLetters * pixels);
        int advance = 0;
        stbtt_GetGlyphHMetrics(&face.info, glyph, &advance, nullptr);
        letters.push_back({&face, glyph, scale, x});
        x += float(advance) * scale;
    }
    outline::Plane plane(int(std::ceil(x)) + 2, int(std::ceil(kLine * pixels)));
    for (const Letter& l : letters)
        outline::Rasterise(*l.face, l.glyph, l.scale, l.scale, l.x, 0.75f * float(plane.h), plane, 0, 0, plane.w, plane.h);
    std::vector<uint32_t> texels(plane.a.size());
    for (size_t i = 0; i < texels.size(); ++i) texels[i] = 0xffffffu | uint32_t(std::lround(plane.a[i] * 0x80)) << 24;
    m_text = render::Textures().create(plane.w, plane.h, {std::move(texels)});
    m_width = float(plane.w) / pixels / kNarrow;
    m_height = float(plane.h) / pixels;
}

ShaderPage::~ShaderPage() { render::Textures().destroy(m_text); }

void ShaderPage::Draw(float done) {
    render::Display& display = render::GetDisplay();
    display.BeginFrame();
    render::DisplayList& list = display.list();
    render::Material2D m;
    m.space = render::Space2D::Frame;
    const float left = (kWidth - kBarWidth) / 2, right = left + kBarWidth, bottom = kBarTop + kBarHeight;
    const auto box = [&](float x0, float y0, float x1, float y1, uint32_t colour) {
        render::DrawQuad2D(list, m, x0, y0, x1, y1, 0, 0, 0, 0, colour);
    };
    constexpr uint32_t kDim = 0xff4a5548, kBright = 0xffb4c4ae;
    constexpr float kEdge = 1;
    box(left, kBarTop, right, kBarTop + kEdge, kDim), box(left, bottom - kEdge, right, bottom, kDim);
    box(left, kBarTop, left + kEdge, bottom, kDim), box(right - kEdge, kBarTop, right, bottom, kDim);
    const float inside = left + 2 * kEdge, full = kBarWidth - 4 * kEdge;
    box(inside, kBarTop + 2 * kEdge, inside + full * std::clamp(done, 0.0f, 1.0f), bottom - 2 * kEdge, kBright);
    m.texture = m_text;
    m.texAlpha = true;
    const float x = (kWidth - m_width) / 2;
    render::DrawQuad2D(list, m, x, kTextTop, x + m_width, kTextTop + m_height, 0, 0, 1, 1, kBright);
    display.EndFrame();
}

}  // namespace ui
