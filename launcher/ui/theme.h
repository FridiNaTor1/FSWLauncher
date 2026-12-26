#pragma once
// The launcher's look: olive / khaki / dark-green surfaces, stencil headings (Black Ops One), Atkinson Hyperlegible for
// body text, Share Tech Mono for the status readouts, and tactical HUD accents (corner brackets, thin grid lines).
// Structure (colour tokens, px() scaling, font set, style) follows SafeHouse's launcher/ui/theme.h (MIT, same author).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

#include <imgui.h>

namespace fsw::ui {
namespace color {
inline constexpr uint32_t bg = 0x0C0F09;         // page background (near-black olive)
inline constexpr uint32_t bgTop = 0x171C11;      // top of the page gradient
inline constexpr uint32_t rail = 0x090B07;       // left rail
inline constexpr uint32_t surface = 0x161B11;    // cards
inline constexpr uint32_t raised = 0x222A19;     // hovered rows, selected rail item
inline constexpr uint32_t input = 0x12160D;
inline constexpr uint32_t border = 0x34402A;
inline constexpr uint32_t borderStrong = 0x56663C;
inline constexpr uint32_t grid = 0x8FA35A;       // grid lines (drawn very faint)
inline constexpr uint32_t text = 0xE8E4CF;       // khaki white
inline constexpr uint32_t text2 = 0xBDB592;      // khaki
inline constexpr uint32_t muted = 0x7E8164;
inline constexpr uint32_t primary = 0x46572A;    // olive buttons
inline constexpr uint32_t primaryHover = 0x5A6F36;
inline constexpr uint32_t primaryActive = 0x37451F;
inline constexpr uint32_t cta = 0xD6B04A;        // brass: Play / Install
inline constexpr uint32_t ctaHover = 0xEDC65C;
inline constexpr uint32_t ctaActive = 0xB28F2C;
inline constexpr uint32_t ctaText = 0x15170E;
inline constexpr uint32_t accent = 0xA6C255;     // HUD green: brackets, selection, toggles
inline constexpr uint32_t focus = 0xD2EC74;      // keyboard / pad focus
inline constexpr uint32_t success = 0x86C45E;
inline constexpr uint32_t warning = 0xE2A83C;
inline constexpr uint32_t danger = 0xD6573C;
}  // namespace color

inline ImVec4 vec(uint32_t rgb, float alpha = 1.0f) {
    return { float((rgb >> 16) & 255) / 255.0f, float((rgb >> 8) & 255) / 255.0f, float(rgb & 255) / 255.0f, alpha };
}
inline ImU32 u32(uint32_t rgb, float alpha = 1.0f) {
    return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, int(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f));
}
// Honours ImGui's disabled alpha, so custom-drawn widgets fade like the stock ones inside BeginDisabled().
inline ImU32 ink(uint32_t rgb, float alpha = 1.0f) { return u32(rgb, alpha * ImGui::GetStyle().Alpha); }

struct Fonts {
    ImFont* body = nullptr;     // Atkinson 18
    ImFont* bodyBold = nullptr; // Atkinson Bold 18
    ImFont* caption = nullptr;  // Atkinson 15
    ImFont* button = nullptr;   // Black Ops One 18: buttons, rail labels
    ImFont* heading = nullptr;  // Black Ops One 22: section headings
    ImFont* title = nullptr;    // Black Ops One 34: page titles
    ImFont* mono = nullptr;     // Share Tech Mono 16: readouts
    ImFont* monoSmall = nullptr;// Share Tech Mono 13: labels, tags
    ImFont* monoLarge = nullptr;// Share Tech Mono 44: progress percentage
};
struct Theme {
    float scale = 1.0f;
    float touch = 0;  // the least height of a control a finger can hit, in pixels; 0 on a computer
    Fonts font;
};
inline Theme& theme() {
    static Theme instance;
    return instance;
}
inline float px(float value) { return std::round(value * theme().scale); }
inline Fonts& fonts() { return theme().font; }

// Rebuilds the font atlas for a scale (the renderer's font texture is re-created by the caller). `rasterScale` is the
// framebuffer / window ratio (HiDPI): glyphs are rasterised at it and drawn back at 1 / it. `language` (the launcher's,
// l10n::language()): Japanese and Korean add their text's glyphs from the bundled CJK fonts.
void loadFonts(float scale, float rasterScale, const std::string& language = "ENG");
void applyStyle(float scale);  // (theme().touch too)

// ---------------------------------------------------------------- HUD drawing helpers
// Corner brackets around a rectangle ("[ ]" at each corner), `len` long.
inline void drawBrackets(ImDrawList* dl, ImVec2 a, ImVec2 b, float len, ImU32 col, float thickness) {
    dl->AddLine({ a.x, a.y }, { a.x + len, a.y }, col, thickness);
    dl->AddLine({ a.x, a.y }, { a.x, a.y + len }, col, thickness);
    dl->AddLine({ b.x, a.y }, { b.x - len, a.y }, col, thickness);
    dl->AddLine({ b.x, a.y }, { b.x, a.y + len }, col, thickness);
    dl->AddLine({ a.x, b.y }, { a.x + len, b.y }, col, thickness);
    dl->AddLine({ a.x, b.y }, { a.x, b.y - len }, col, thickness);
    dl->AddLine({ b.x, b.y }, { b.x - len, b.y }, col, thickness);
    dl->AddLine({ b.x, b.y }, { b.x, b.y - len }, col, thickness);
}
// Thin grid lines over a rectangle, `step` apart, with every fourth line a little stronger.
inline void drawGrid(ImDrawList* dl, ImVec2 a, ImVec2 b, float step, float alpha) {
    int i = 0;
    for (float x = a.x; x <= b.x; x += step, ++i) dl->AddLine({ x, a.y }, { x, b.y }, u32(color::grid, i % 4 ? alpha : alpha * 2.2f));
    i = 0;
    for (float y = a.y; y <= b.y; y += step, ++i) dl->AddLine({ a.x, y }, { b.x, y }, u32(color::grid, i % 4 ? alpha : alpha * 2.2f));
}
// A small mono label in a bracket tag: "[ TAG ]".
inline float tagWidth(const char* text) {
    ImGui::PushFont(fonts().monoSmall);
    const float w = ImGui::CalcTextSize(text).x + px(14);
    ImGui::PopFont();
    return w;
}
inline void drawTag(ImDrawList* dl, ImVec2 pos, const char* text, uint32_t rgb) {
    ImGui::PushFont(fonts().monoSmall);
    const ImVec2 size = ImGui::CalcTextSize(text);
    const ImVec2 b{ pos.x + size.x + px(14), pos.y + size.y + px(6) };
    dl->AddRectFilled(pos, b, u32(rgb, 0.12f));
    drawBrackets(dl, pos, b, px(5), u32(rgb), 1.0f);
    dl->AddText({ pos.x + px(7), pos.y + px(3) }, u32(rgb), text);
    ImGui::PopFont();
}
}  // namespace fsw::ui
