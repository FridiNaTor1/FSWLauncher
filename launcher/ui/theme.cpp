// See theme.h.
#include "theme.h"

#include "assets.h"
#include "embedded_font_cjk_jp.h"
#include "embedded_font_cjk_kr.h"
#include "embedded_font_cyrillic.h"
#include "l10n.h"

namespace fsw::ui {
namespace {
// Latin-1 and Latin Extended-A, plus the punctuation the launcher prints.
const ImWchar* glyphRanges() {
    static const ImWchar ranges[] = { 0x0020, 0x017F, 0x2013, 0x2014, 0x2018, 0x201E, 0x2022, 0x2022, 0x2026, 0x2026,
                                      0x25B8, 0x25B8, 0 };
    return ranges;
}
// The CJK glyphs of the launcher's language (only its text's characters, launcher/ui/l10n_cjk.inc) and of the language
// names in the language list, which every language shows: Japanese from the JP font, Hangul from the KR font.
struct CjkRanges {
    ImVector<ImWchar> jp, kr;
};
CjkRanges& cjkRanges() {
    static CjkRanges r;
    return r;
}
void buildCjkRanges(const std::string& language) {
    ImFontGlyphRangesBuilder jp, kr;
    jp.AddText("日本語");
    kr.AddText("한국어");
    const std::string text = launcher::l10n::cjkText(language);
    (language == "KOR" ? kr : jp).AddText(text.c_str());
    // the Latin faces draw everything below U+3000
    for (int i = 0; i < 0x3000 / 32; ++i) jp.UsedChars[i] = kr.UsedChars[i] = 0;
    CjkRanges& r = cjkRanges();
    r.jp.clear(), r.kr.clear();
    jp.BuildRanges(&r.jp);
    kr.BuildRanges(&r.kr);
}
ImFont* addFont(Asset which, float pixels, float rasterScale) {
    const Blob b = asset(which);
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    config.OversampleH = 2;
    config.OversampleV = 1;
    ImFont* f = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(b.data), int(b.size),
                                                           std::round(pixels * rasterScale), &config, glyphRanges());
    // Merge the same OFL Cyrillic glyphs into each face, including the headings.
    static const ImWchar russian[] = {0x0401, 0x0401, 0x0410, 0x044f, 0x0451, 0x0451, 0};
    config.MergeMode = true;
    ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(fsw_font_cyrillic), sizeof fsw_font_cyrillic,
                                                std::round(pixels * rasterScale), &config, russian);
    // and the OFL Noto Sans Mono CJK glyphs
    config.OversampleH = 1;
    const CjkRanges& cjk = cjkRanges();
    ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(fsw_font_cjk_jp), sizeof fsw_font_cjk_jp,
                                                std::round(pixels * rasterScale), &config, cjk.jp.Data);
    ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(fsw_font_cjk_kr), sizeof fsw_font_cjk_kr,
                                                std::round(pixels * rasterScale), &config, cjk.kr.Data);
    f->Scale = 1.0f / rasterScale;
    return f;
}
}  // namespace

void loadFonts(float scale, float rasterScale, const std::string& language) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    buildCjkRanges(language);
    Fonts& f = theme().font;
    auto s = [&](float v) { return std::round(v * scale); };
    f.body = addFont(Asset::FontBody, s(18), rasterScale);  // first: ImGui's default font
    f.bodyBold = addFont(Asset::FontBodyBold, s(18), rasterScale);
    f.caption = addFont(Asset::FontBody, s(15), rasterScale);
    f.button = addFont(Asset::FontStencil, s(18), rasterScale);
    f.heading = addFont(Asset::FontStencil, s(22), rasterScale);
    f.title = addFont(Asset::FontStencil, s(34), rasterScale);
    f.mono = addFont(Asset::FontMono, s(16), rasterScale);
    f.monoSmall = addFont(Asset::FontMono, s(13), rasterScale);
    f.monoLarge = addFont(Asset::FontMono, s(44), rasterScale);
    io.Fonts->Build();
    theme().scale = scale;
}

void applyStyle(float scale) {
    ImGuiStyle s;
    s.WindowPadding = { 0, 0 };
    s.WindowRounding = 0;
    s.WindowBorderSize = 0;
    s.ChildRounding = 0;
    s.ChildBorderSize = 1;
    s.PopupRounding = 0;
    s.PopupBorderSize = 1;
    s.FramePadding = { 10, 8 };
    s.FrameRounding = 0;
    s.FrameBorderSize = 1;
    s.ItemSpacing = { 12, 10 };
    s.ItemInnerSpacing = { 8, 6 };
    s.CellPadding = { 10, 6 };
    s.ScrollbarSize = 8;
    s.ScrollbarRounding = 0;
    s.GrabMinSize = 14;
    s.GrabRounding = 0;
    s.DisabledAlpha = 0.40f;
    s.SelectableTextAlign = { 0, 0.5f };
    auto* c = s.Colors;
    c[ImGuiCol_Text] = vec(color::text);
    c[ImGuiCol_TextDisabled] = vec(color::muted);
    c[ImGuiCol_WindowBg] = vec(color::bg);
    c[ImGuiCol_ChildBg] = vec(0, 0);
    c[ImGuiCol_PopupBg] = vec(0x10140C);
    c[ImGuiCol_Border] = vec(color::border);
    c[ImGuiCol_BorderShadow] = vec(0, 0);
    c[ImGuiCol_FrameBg] = vec(color::input);
    c[ImGuiCol_FrameBgHovered] = vec(0x1A2113);
    c[ImGuiCol_FrameBgActive] = vec(0x1F2717);
    c[ImGuiCol_TitleBg] = vec(color::surface);
    c[ImGuiCol_TitleBgActive] = vec(color::raised);
    c[ImGuiCol_ScrollbarBg] = vec(0, 0);
    c[ImGuiCol_ScrollbarGrab] = vec(color::border);
    c[ImGuiCol_ScrollbarGrabHovered] = vec(color::borderStrong);
    c[ImGuiCol_ScrollbarGrabActive] = vec(color::accent);
    c[ImGuiCol_CheckMark] = vec(color::accent);
    c[ImGuiCol_SliderGrab] = vec(color::accent);
    c[ImGuiCol_SliderGrabActive] = vec(color::focus);
    c[ImGuiCol_Button] = vec(color::primary);
    c[ImGuiCol_ButtonHovered] = vec(color::primaryHover);
    c[ImGuiCol_ButtonActive] = vec(color::primaryActive);
    c[ImGuiCol_Header] = vec(color::accent, 0.16f);
    c[ImGuiCol_HeaderHovered] = vec(color::raised);
    c[ImGuiCol_HeaderActive] = vec(color::accent, 0.26f);
    c[ImGuiCol_Separator] = vec(color::border);
    c[ImGuiCol_ResizeGrip] = vec(0, 0);
    c[ImGuiCol_ResizeGripHovered] = vec(0, 0);
    c[ImGuiCol_ResizeGripActive] = vec(0, 0);
    c[ImGuiCol_PlotHistogram] = vec(color::accent);
    c[ImGuiCol_TableRowBgAlt] = vec(0xFFFFFF, 0.02f);
    c[ImGuiCol_TextSelectedBg] = vec(color::accent, 0.35f);
    c[ImGuiCol_NavHighlight] = vec(color::focus);
    c[ImGuiCol_NavWindowingHighlight] = vec(color::focus, 0.7f);
    c[ImGuiCol_NavWindowingDimBg] = vec(color::bg, 0.6f);
    c[ImGuiCol_ModalWindowDimBg] = vec(0x000000, 0.66f);
    s.ScaleAllSizes(scale);
    if (const float touch = theme().touch; touch > 0) {
        s.FramePadding.y = std::max(s.FramePadding.y, std::ceil((touch - fonts().body->FontSize) * 0.5f));
        s.GrabMinSize = touch * 0.5f;
    }
    ImGui::GetStyle() = s;
}
}  // namespace fsw::ui
