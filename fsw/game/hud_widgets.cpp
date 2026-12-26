#include "dev_switch.h"
#include "platform/xr_rifle.h"
#include "game/movement_cursor.h"
#include "game/rifle.h"
#include "game/hud_widgets.h"
#include "game/vr_wrist.h"
#include "game/vr_body.h"
#include "game/vr_warning.h"
#include "game/vr_equipment.h"
#ifndef __vita__
#include "game/vr_grip.h"
#endif
#include "sound/sound_engine.h"
#include "game/spatial_hud.h"
#include "game/lesson_vr.h"
#include "game/vr_own_rifle.h"
#include "utility/zero_file.h"
#include "game/target_cursor.h"
#include "platform/xr_orders.h"
#include <cstdio>
#include "game/pc_options.h"
#include "network/session.h"
#include "network/presence.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "game/hud_cmd.h"
#include "game/hud_compass.h"
#include "game/hud_designators.h"
#include "game/hud_dpad.h"
#include "game/ai.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/rules_manager.h"
#include "game/weapon.h"
#include "game/zero_world.h"
#include "game/kbm_bindings.h"
#include "game/kbm_input.h"
#include "game/ui_config.h"
#include "interface/crc.h"
#include "interface/location_table.h"
#include "main/location.h"
#include "main/menu_text.h"
#include "render/draw2d.h"
#include "scene/viewport.h"
#include "ui/touch_ui.h"
#include "ui/ui_kbm.h"
#include "ui/shell.h"
#include "ui/vr_reference.h"

namespace fsw::game {

float g_HUDFlash[kHUDFlashCount] = {};
CHUDInfoText& HUDInfoText() {
    static CHUDInfoText widgets[2];
    return widgets[coop::Index()];
}
CHUDObjectiveBox& HUDObjectiveBox() {
    static CHUDObjectiveBox widgets[2];
    return widgets[coop::Index()];
}
CHUDCompassBox& HUDCompassBox() {
    static CHUDCompassBox widgets[2];
    return widgets[coop::Index()];
}

namespace {

size_t Len(const char16_t* s) {
    size_t n = 0;
    while (s && s[n]) ++n;
    return n;
}
void Copy(char16_t* dst, const char16_t* src, size_t cap) {  // wcsncpy(dst, src, cap - 1) + the last NUL
    size_t i = 0;
    for (; src && i + 1 < cap && src[i]; ++i) dst[i] = src[i];
    for (; i < cap; ++i) dst[i] = 0;
}
uint8_t Alpha(uint32_t c) { return uint8_t(c >> 24); }
uint32_t WithAlpha(uint32_t c, float scale) {  // clamp(scale * A, 0, 255), truncated
    const float a = std::clamp(scale * float(Alpha(c)), 0.0f, 255.0f);
    return (c & 0x00ffffffu) | uint32_t(uint8_t(int(a))) << 24;
}
int LineHeight(const Font* f) { return f ? f->headerByte(5) : 0; }
int Width(const Font* f, const char16_t* s, size_t n) {
    return f ? f->Width(reinterpret_cast<const uint16_t*>(s), int(n)) : 0;
}

render::Material2D OrthoMaterial(const HUDCanvas& c, const XBSurfaceRef* surface) {
    render::Material2D m;
    if (surface) m = surface->material;
    else m.texture = 0;
    m.blend.enable = true;
    m.space = render::Space2D::Ortho;
    m.anchor = c.anchor;
    return m;
}

// Font::DrawShadow with a wide string: the low byte of each character (the font's glyph slot; past 0xff the outline
// fonts' cache when it is on)
void DrawShadow(const HUDCanvas& c, const FontRef& font, int x, int y, const char16_t* text, size_t n, uint32_t colour,
                uint32_t shadow) {
    if (!c.list || !font.font || n == 0) return;
    std::vector<Font::Vertex> v;
    font.font->DrawShadow(v, x, y, reinterpret_cast<const uint16_t*>(text), unsigned(n), colour, shadow);
    render::DrawTriangles2D(*c.list, OrthoMaterial(c, font.surface), v.data(), v.size());
}

void Quad(std::vector<Font::Vertex>& v, float x0, float y0, float x1, float y1, uint32_t colour) {
    v.push_back({x0, y0, colour, 0, 0});
    v.push_back({x1, y0, colour, 0, 0});
    v.push_back({x1, y1, colour, 0, 0});
    v.push_back({x0, y0, colour, 0, 0});
    v.push_back({x1, y1, colour, 0, 0});
    v.push_back({x0, y1, colour, 0, 0});
}

}  // namespace

// ---- the helpers

// 0x1fd650
void HUDLinearUpdate(float& value, float target, float speed, float dt) {
    const float diff = target - value;
    if (std::fabs(std::fabs(speed) * dt) < std::fabs(diff)) {
        value += (diff < 0.0f ? -1.0f : 1.0f) * std::fabs(speed) * dt;
        return;
    }
    value = target;
}

// 0x1fd6c8
void HUDLinearSetup(float& value, float target, float& targetOut, float& speedOut, float time) {
    targetOut = target;
    if (time <= 0.0001f) {
        value = target;
        speedOut = 0.0f;
        return;
    }
    speedOut = (target - value) / time;
}

// 0x1fd798
void HUDFlash(int kind, float time) {
    if (kind >= 0 && kind < kHUDFlashCount) g_HUDFlash[kind] = time;
}

// 0x1fd7b0: the VU0 microprogram at 0xd88 gives the cosine of (t + t) * pi * 2
float GetHUDAlpha(int kind) {
    if (kind < 0 || kind >= kHUDFlashCount) return 1.0f;
    const float t = g_HUDFlash[kind];
    const float a = (t + t) * 3.1415927f;
    return (std::cos(a + a) + 1.0f) * 0.5f;
}

// 0x1fd820
void UpdateHUDFlash(float dt) {
    for (float& f : g_HUDFlash) {
        f -= dt;
        if (f < 0.0f) f = 0.0f;
    }
}

// 0x1fd2d0
HUDArea HUDCalcTextArea(const char16_t* text, const Font* font, int x, int y) {
    HUDArea a{x, y, x, y};
    if (font && text && text[0]) {
        const int w = Width(font, text, Len(text)), h = LineHeight(font);
        a.x0 = x - w / 2, a.y0 = y - (h >> 1);
        a.x1 = x + w / 2, a.y1 = y + (h >> 1);
    }
    return a;
}

// 0x1fd118
bool HUDWordWrap(const Font* font, const char16_t* text, int width, char16_t* out, unsigned outLen, unsigned* used) {
    *used = 0;
    if (!font || !text || width < 1 || !out || outLen == 0) return false;
    std::u16string lessonText;
    if (stereo::enabled && !CTrainingManager::Get()->Icons().empty() && LocationCurrLanguage()==kLanguageEnglish) {
        lessonText=xr::lesson::wording(text,xr::lesson::handsMode());
        text=lessonText.c_str();
    }
    char16_t* o = out;
    for (;;) {
        while (*text == u' ' || *text == u'\t') ++text;
        const char16_t* brk = nullptr;
        const char16_t* p = text;
        int w = 0;
        char16_t prev = u' ';
        for (; *p; ++p) {
            if ((*p == u' ' || *p == u'\t') && prev != u' ' && prev != u'\t') brk = p;
            if (p > text && LocationBreaksBefore(*p)) brk = p;  // (p > text: a line keeps its first character)
            prev = *p;
            w += font->Width(int(uint16_t(prev)));
            if (width < w) break;
        }
        if (!brk || *p == 0) brk = p;
        if (long(out + outLen - o) < long(brk - text) + 1) return false;
        while (text < brk) *o++ = *text++;
        *o++ = 0;
        if (*p == 0) {
            *used = unsigned(o - out);
            return true;
        }
    }
}

CHUDSubtitleManager HUDSubtitles;
static xr::lesson::Prompt spokenPrompt=xr::lesson::Count;
static float spokenTime=0;

// 0x210508, 0x210620, 0x2107d8. Wrapped lines share a start time.
// Earlier lines start fading sooner, in proportion to the text read.
void CHUDSubtitleManager::AddSubtitle(uint32_t speaker, int soundIndex, float duration) {
    const auto* font = HUDInfoText().font.font;
    if (!font) return;
    auto text = GetSubtitleText(soundIndex);
    if (stereo::enabled && !CTrainingManager::Get()->Icons().empty()) {
        // The training lip tables share sound ordinals across languages.
        // Read the English instruction for classification only.
        auto english=text;
        if (LocationCurrLanguage()!=kLanguageEnglish) {
            if (auto file=ZeroFile::FindMemFile("English.lip"))
                english=SubtitleFromLip(file->data,file->size,soundIndex);
        }
        const auto p=xr::lesson::spoken(menutext::Spoken(kLanguageEnglish,SubtitlesXbox(),std::move(english)));
        if (p!=xr::lesson::Count) {
            spokenPrompt=p;
            spokenTime=duration;
        }
    }
    // QoL: a lesson's line names the touch screen's buttons or the bound keys, not the pad's
    if (!CTrainingManager::Get()->Icons().empty()) text = menutext::Spoken(SubtitleLanguage(), SubtitlesXbox(), std::move(text));
    if (text.empty()) return;
    const char16_t* args[] = {LocationGetString(speaker), text.c_str()};
    char16_t formatted[1024], wrapped[1024];
    unsigned used = 0;
    if (!LocationFormatStringArray(formatted, 1024, LocationGetString(0x5f53fe56), args, 2) ||
        !HUDWordWrap(font, formatted, HUDConfig().Int(kHciSubtitleWrap), wrapped, 1024, &used)) return;
    if (count) duration = std::max(duration, lines[newest].duration - lines[newest].elapsed + 0.25f);
    duration = std::max(duration, 2.0f);
    // Attach a lone final character to the preceding line.
    if (used > 2 && !wrapped[used - 3]) {
        wrapped[used - 3] = wrapped[used - 2];
        wrapped[used - 2] = 0;
        --used;
    }
    for (size_t i = 0; i < used;) {
        const size_t n = Len(wrapped + i);
        if (n) {
            newest = (newest + 1) % lines.size();
            count = std::min(count + 1, lines.size());
            auto& line = lines[newest];
            line = {};
            line.duration = duration * (0.6f + 0.4f * float(i + n) / float(used));
            if (line.duration < 2.0f) line.duration = duration;
            Copy(line.text, wrapped + i, 128);
        }
        i += n + 1;
    }
}

// 0x2101f8. The oldest lines leave the ring as they fade.
void CHUDSubtitleManager::Update(float dt) {
    const auto& k = HUDConfig();
    const float in = k.Float(kHcfSubtitleFadeIn), out = k.Float(kHcfSubtitleFadeOut);
    for (size_t i = 0; i < count; ++i) {
        auto& line = lines[(newest + lines.size() - i) % lines.size()];
        line.elapsed += dt;
        if (line.elapsed < in) line.alpha = std::min(1.0f, line.alpha + dt / in);
        else if (line.elapsed > line.duration - out) {
            line.alpha -= dt / out;
            if (line.alpha < 0) {
                line.alpha = 0;
                --count;
            }
        } else line.alpha = 1;
    }
}

// 0x210310. The latest line sits at the bottom of the stack.
void CHUDSubtitleManager::Submit(const HUDCanvas& c) const {
    const auto& font = HUDInfoText().font;
    if (!HUDSubtitleManager || !font.font) return;
    const auto& k = HUDConfig();
    int y = k.Int(kHciSubtitleY);
    for (size_t i = 0; i < count; ++i) {
        const auto& line = lines[(newest + lines.size() - i) % lines.size()];
        y -= LineHeight(font.font);
        const auto colour = WithAlpha(k.Colour(kHccSubtitle), line.alpha);
        if (!Alpha(colour)) continue;
        const auto n = Len(line.text);
        const int x = k.Int(kHciSubtitleX) - Width(font.font, line.text, n) / 2;
        DrawShadow(c, font, x, y, line.text, n, colour, WithAlpha(k.Colour(kHccSubtitleShadow), line.alpha));
    }
}

// ---- CHUDFrame

// 0x1fa8c0
void CHUDFrame::Update(float dt) {
    for (int i = 0; i < 4; ++i) HUDLinearUpdate(cur[i], target[i], speed[i], dt);
    HUDLinearUpdate(alpha, alphaTarget, alphaSpeed, dt);
}

// 0x1fb178
void CHUDFrame::SetArea(const HUDAreaF& a, float time) {
    target[0] = a.x0, target[1] = a.y0, target[2] = a.x1, target[3] = a.y1;
    if (0.0001f < time) {
        const float inv = 1.0f / time;
        for (int i = 0; i < 4; ++i) speed[i] = std::fabs(target[i] - cur[i]) * inv;
    } else {
        for (int i = 0; i < 4; ++i) cur[i] = target[i], speed[i] = 0.0f;
    }
}

// 0x1fa950: the inside (if its alpha is not 0), then the eight corner pieces (two per corner, `line` thick, at most
// half the box long) when their alpha is not 0, the corners at least 1 and the half thickness at least 0.5
void CHUDFrame::Submit(const HUDCanvas& c, float line, float cornerX, float cornerY, uint32_t fill,
                       uint32_t border) const {
    if (!c.list) return;
    fill = WithAlpha(fill, alpha);
    const float l = cur[0], t = cur[1], r = cur[2], b = cur[3];
    if (r - l < 1.0f || b - t < 1.0f) return;
    std::vector<Font::Vertex> v;
    if (Alpha(fill) != 0) Quad(v, l, t, r, b, fill);
    const float h = line * 0.5f;
    border = WithAlpha(border, alpha);
    if (Alpha(border) != 0 && 1.0f <= cornerX && 1.0f <= cornerY && 0.5f <= h) {
        const float cx = std::min(cornerX, (r - l) * 0.5f), cy = std::min(cornerY, (b - t) * 0.5f);
        const float q[8][4] = {
            {l - h, t - h, l + cx, t + h}, {l - h, t + h, l + h, t + cy},  // top left
            {r - cx, t - h, r + h, t + h}, {r - h, t + h, r + h, t + cy},  // top right
            {l - h, b - h, l + cx, b + h}, {l - h, b - cy, l + h, b - h},  // bottom left
            {r - cx, b - h, r + h, b + h}, {r - h, b - cy, r + h, b - h},  // bottom right
        };
        for (const auto& e : q) Quad(v, e[0], e[1], e[2], e[3], border);
    }
    if (!v.empty()) render::DrawTriangles2D(*c.list, OrthoMaterial(c, nullptr), v.data(), v.size());
}

void CHUDFrame::SubmitDefault(const HUDCanvas& c) const {
    const CHUDConfig& k = HUDConfig();
    Submit(c, k.Float(kHcfFrameLine), k.Float(kHcfFrameCornerX), k.Float(kHcfFrameCornerY), k.Colour(kHccFrameFill),
           k.Colour(kHccFrameLine));
}

// ---- CHUDText / CHUDTextWordWrap

// 0x1fc720
void CHUDText::Submit(const HUDCanvas& c, const FontRef& font, uint32_t colour) const {
    if (!font.font) return;
    colour = WithAlpha(colour, alpha);
    const uint32_t shadow = WithAlpha(HUDConfig().Colour(kHccShadow), alpha);
    if ((Alpha(colour) != 0 || Alpha(shadow) != 0) && text[0]) DrawShadow(c, font, x, y, text, Len(text), colour, shadow);
}

void CHUDTextWordWrap::Clear() { *this = CHUDTextWordWrap{}; }

// 0x1fca38
void CHUDTextWordWrap::SetPos(int px, int py) {
    x = px, y = py;
    UpdateArea();
}

// 0x1fca68
void CHUDTextWordWrap::SetText(const char16_t* s) {
    if (!font.font || !s) return;
    if (s[0] == 0 || !HUDWordWrap(font.font, s, wrapWidth, buffer, 0x100, &used)) {
        ClearText();
        return;
    }
    int lines = 0;  // FUN_001fc858: the NULs up to the end
    for (unsigned i = 0; i < used; ++i) lines += buffer[i] == 0;
    width = CalcWidth();
    height = lines * LineHeight(font.font);
    UpdateArea();
}

// 0x1fcb20
void CHUDTextWordWrap::ClearText() {
    used = 0;
    width = height = 0;
    UpdateArea();
}

// 0x1fcb60
int CHUDTextWordWrap::CalcWidth() const {
    int w = 0;
    for (const std::u16string& l : Lines()) w = std::max(w, Width(font.font, l.c_str(), l.size()));
    return w;
}

// 0x1fcc10
void CHUDTextWordWrap::UpdateArea() {
    int px = x, py = y;
    if (flags & kCentreX) px -= width / 2;
    else if (flags & kRight) px -= width;
    if (flags & kCentreY) py -= height / 2;
    else if (flags & kBottom) py -= height;
    area = {px, py, px + width, py + height};
}

std::vector<std::u16string> CHUDTextWordWrap::Lines() const {
    std::vector<std::u16string> out;
    for (unsigned i = 0; i < used;) {
        std::u16string l(buffer + i);
        i += unsigned(l.size()) + 1;
        out.push_back(std::move(l));
    }
    return out;
}

// 0x1fc888: the lines from the area's top left, one line height apart
void CHUDTextWordWrap::Submit(const HUDCanvas& c, uint32_t colour) const {
    if (!font.font || used == 0) return;
    colour = WithAlpha(colour, alpha);
    const uint32_t shadow = WithAlpha(HUDConfig().Colour(kHccShadow), alpha);
    if (Alpha(colour) == 0 && Alpha(shadow) == 0) return;
    int py = area.y0;
    for (const std::u16string& l : Lines()) {
        if (!l.empty()) DrawShadow(c, font, area.x0, py, l.c_str(), l.size(), colour, shadow);
        py += LineHeight(font.font);
    }
}

// ---- CHUDInfoText

void CHUDInfoText::Reset() {  // CHUDInfoText::Clear 0x201ca0 (the font and colours stay: InitHandlerSetup's)
    const FontRef f = font;
    const uint32_t c = colours[2];
    *this = CHUDInfoText{};
    font = f;
    colours[2] = c;
}

HUDAreaF CHUDInfoText::CalcFrameArea(const HUDArea& a) const {  // 0x201bf8
    const CHUDConfig& k = HUDConfig();
    const int mx = k.Int(kHciInfoFrameX), my = k.Int(kHciInfoFrameY);
    return {float(a.x0 - mx), float(a.y0 - my), float(a.x1 + mx), float(a.y1 + my)};
}

namespace {
HUDArea InfoArea(const CHUDInfoText& t, const char16_t* text) {
    const CHUDConfig& k = HUDConfig();
    return HUDCalcTextArea(text, t.font.font, k.Int(kHciInfoTextX), k.Int(kHciInfoTextY));
}
}  // namespace

// 0x2011e8
void CHUDInfoText::Update(float dt) {
    foreTime -= dt;
    if (foreTime < 0.0f) {
        foreTime = 0.0f;
        if (state == 2) {
            const float t = HUDConfig().Float(kHcfInfoForeFade);
            CHUDText& f = lines[2];
            HUDLinearSetup(f.alpha, 0.0f, f.alphaTarget, f.alphaSpeed, t);
            CHUDText& b = lines[back];
            HUDLinearSetup(b.alpha, 1.0f, b.alphaTarget, b.alphaSpeed, t);
            SetArea(CalcFrameArea(InfoArea(*this, b.text)), t);
            state = 1;
        }
    }
    flashTime -= dt;
    if (flashTime < 0.0f) flashTime = 0.0f;
    CHUDFrame::Update(dt);
    for (CHUDText& l : lines) l.Update(dt);
}

// 0x201378
void CHUDInfoText::Submit(const HUDCanvas& c) const {
    SubmitDefault(c);
    const float flash = GetHUDAlpha(4);
    for (int i = 0; i < 3; ++i) {
        CHUDText l = lines[i];
        l.alpha *= flash;
        l.Submit(c, font, 0.0001f < flashTime ? flashColour : colours[i]);
    }
}

// 0x2014d0: the shown back line fades out, the other one takes the text and fades in (unless the fore line is up)
void CHUDInfoText::SetBackText(const char16_t* text) {
    const float t = HUDConfig().Float(kHcfInfoFade);
    CHUDText& old = lines[back];
    HUDLinearSetup(old.alpha, 0.0f, old.alphaTarget, old.alphaSpeed, t);
    back = back == 0 ? 1 : 0;
    CHUDText& n = lines[back];
    Copy(n.text, text, 0x80);
    const HUDArea a = InfoArea(*this, text);
    n.x = a.x0, n.y = a.y0;
    if (state < 2) {
        HUDLinearSetup(n.alpha, 1.0f, n.alphaTarget, n.alphaSpeed, t);
        SetArea(CalcFrameArea(a), t);
        HUDLinearSetup(alpha, 1.0f, alphaTarget, alphaSpeed, t);
        state = 1;
    }
}

// 0x201668: the team's name ("Alpha team" / "Bravo team" / the third), in the team colour
void CHUDInfoText::SetBackTextForTeam(int team) {
    static const uint32_t kNames[] = {0, 0x8f43ceca, 0xc5561432, 0xd2e1173f};
    if (team >= 1 && team <= 3) SetBackText(LocationGetString(kNames[team]));
    colours[back] = HUDConfig().Colour(kHccTeamText);
}

// 0x201740: both back lines fade out, the fore line shows for `time` seconds
void CHUDInfoText::SetForeText(const char16_t* text, float time) {
    const float t = HUDConfig().Float(kHcfInfoFade);
    HUDLinearSetup(lines[0].alpha, 0.0f, lines[0].alphaTarget, lines[0].alphaSpeed, t);
    HUDLinearSetup(lines[1].alpha, 0.0f, lines[1].alphaTarget, lines[1].alphaSpeed, t);
    CHUDText& f = lines[2];
    Copy(f.text, text, 0x80);
    HUDLinearSetup(f.alpha, 1.0f, f.alphaTarget, f.alphaSpeed, t);
    const HUDArea a = InfoArea(*this, text);
    f.x = a.x0, f.y = a.y0;
    SetArea(CalcFrameArea(a), t);
    HUDLinearSetup(alpha, 1.0f, alphaTarget, alphaSpeed, t);
    foreTime = time;
    state = 2;
}

// 0x2018a0
void CHUDInfoText::HideForeText() {
    if (state != 2) return;
    const float t = HUDConfig().Float(kHcfInfoFade);
    CHUDText& b = lines[back];
    HUDLinearSetup(b.alpha, 1.0f, b.alphaTarget, b.alphaSpeed, t);
    HUDLinearSetup(lines[2].alpha, 0.0f, lines[2].alphaTarget, lines[2].alphaSpeed, t);
    SetArea(CalcFrameArea(InfoArea(*this, b.text)), t);
    state = 1;
}

// 0x2019a8: everything fades, the frame shrinks to the text's centre point
void CHUDInfoText::HideAll() {
    if (state == 0) return;
    const CHUDConfig& k = HUDConfig();
    const float t = k.Float(kHcfInfoFade);
    CHUDText& b = lines[back];
    HUDLinearSetup(b.alpha, 0.0f, b.alphaTarget, b.alphaSpeed, t);
    HUDLinearSetup(lines[2].alpha, 0.0f, lines[2].alphaTarget, lines[2].alphaSpeed, t);
    state = 0;
    const float px = float(k.Int(kHciInfoTextX)), py = float(k.Int(kHciInfoTextY));
    SetArea({px, py, px, py}, t);
    HUDLinearSetup(alpha, 0.0f, alphaTarget, alphaSpeed, t);
}

// 0x201ac0
void CHUDInfoText::Show() {
    if (state != 0) return;
    const float t = HUDConfig().Float(kHcfInfoFade);
    CHUDText& b = lines[back];
    HUDLinearSetup(b.alpha, 1.0f, b.alphaTarget, b.alphaSpeed, t);
    const HUDArea a = InfoArea(*this, b.text);
    b.x = a.x0, b.y = a.y0;
    SetArea(CalcFrameArea(a), t);
    HUDLinearSetup(alpha, 1.0f, alphaTarget, alphaSpeed, t);
    state = 1;
}

// ---- CHUDObjectiveBox

void CHUDObjectiveBox::Reset() {
    const FontRef f = text.font;
    *this = CHUDObjectiveBox{};
    text.font = f;
}

// 0x2022d0: right-justified text, the frame closed at its hidden point
void CHUDObjectiveBox::Setup() {
    text.flags = CHUDTextWordWrap::kRight;
    SetHiddenArea(0.0f);
    state = 1;
}

// 0x202308: the frame opens (state 2), then the text fades in (3); closing (4): the text fades, then the frame
void CHUDObjectiveBox::Update(float dt) {
    CHUDFrame::Update(dt);
    HUDLinearUpdate(text.alpha, text.alphaTarget, text.alphaSpeed, dt);
    timer -= dt;
    if (0.0f < timer) return;
    timer = 0.0f;
    const CHUDConfig& k = HUDConfig();
    if (state == 2) {
        HUDLinearSetup(text.alpha, 1.0f, text.alphaTarget, text.alphaSpeed, k.Float(kHcfObjectiveTextFade));
        state = 3;
    } else if (state == 4) {
        SetHiddenArea(k.Float(kHcfObjectiveFrameTime));
        HUDLinearSetup(alpha, 0.0f, alphaTarget, alphaSpeed, k.Float(kHcfObjectiveFrameTime));
        state = 1;
    }
}

// 0x202410
void CHUDObjectiveBox::Submit(const HUDCanvas& c) const {
    SubmitDefault(c);
    text.Submit(c, HUDConfig().Colour(kHccText));
}

// 0x2024c0
void CHUDObjectiveBox::ShowText(const char16_t* s) {
    if (!s || !s[0]) {
        Hide();
        return;
    }
    const CHUDConfig& k = HUDConfig();
    text.SetPos(k.Int(kHciObjectiveX), k.Int(kHciObjectiveY));
    text.wrapWidth = k.Int(kHciObjectiveWrap);
    text.SetText(s);
    const int m = k.Int(kHciObjectiveMargin);
    const HUDArea& a = text.area;
    timer = k.Float(kHcfObjectiveFrameTime);
    SetArea({float(a.x0 - m), float(a.y0 - m), float(a.x1 + m), float(a.y1 + m)}, timer);
    HUDLinearSetup(alpha, 1.0f, alphaTarget, alphaSpeed, timer);
    state = 2;
}

// 0x202658
void CHUDObjectiveBox::Hide() {
    if (state == 1 || state == 4) return;
    const float t = HUDConfig().Float(kHcfObjectiveTextFade);
    HUDLinearSetup(text.alpha, 0.0f, text.alphaTarget, text.alphaSpeed, t);
    state = 4;
    timer = t;
}

// 0x2026d0
void CHUDObjectiveBox::SetHiddenArea(float time) {
    const CHUDConfig& k = HUDConfig();
    const float x = float(k.Int(kHciObjectiveX) + k.Int(kHciObjectiveMargin));
    const float y = float(k.Int(kHciObjectiveY) - k.Int(kHciObjectiveHiddenY));
    SetArea({x, y, x, y}, time);
}

// ---- CHUDCompassBox

void CHUDCompassBox::Reset() {
    const FontRef f = font, f2 = font2;
    *this = CHUDCompassBox{};
    font = f, font2 = f2;
}

// 0x1ffe48
void CHUDCompassBox::Update(float dt) {
    primary.Update(dt);
    secondary.Update(dt);
    frame.Update(dt);
}

// 0x1ffeb0
void CHUDCompassBox::Submit(const HUDCanvas& c) const {
    frame.SubmitDefault(c);
    const uint32_t colour = HUDConfig().Colour(kHccText);
    primary.Submit(c, font, colour);
    secondary.Submit(c, font2, colour);
}

// 0x1fff90: the hidden area is the point (kHciCompassX, kHciCompassY); a first state change starts both text areas
// there
void CHUDCompassBox::SetState(int s) {
    if (s == state) return;
    const CHUDConfig& k = HUDConfig();
    const float cx = float(k.Int(kHciCompassX)), cy = float(k.Int(kHciCompassY));
    const HUDAreaF point{cx, cy, cx, cy};
    if (state == 0) primaryArea = secondaryArea = point;
    state = s;
    const float t = k.Float(kHcfCompassFade);
    if (s == 2) {
        HUDLinearSetup(primary.alpha, 0.0f, primary.alphaTarget, primary.alphaSpeed, t);
        HUDLinearSetup(secondary.alpha, 0.0f, secondary.alphaTarget, secondary.alphaSpeed, t);
        HUDLinearSetup(frame.alpha, k.Float(kHcfCompassAlpha), frame.alphaTarget, frame.alphaSpeed, t);
        const int hw = k.Int(kHciCompassOpenW) / 2, hh = k.Int(kHciCompassOpenH) / 2;
        const int x = k.Int(kHciCompassX), y = k.Int(kHciCompassY);
        frame.SetArea({float(x - hw), float(y - hh), float(x + hw), float(y + hh)}, t);
    } else if (s == 1) {
        HUDLinearSetup(primary.alpha, 0.0f, primary.alphaTarget, primary.alphaSpeed, t);
        HUDLinearSetup(secondary.alpha, 0.0f, secondary.alphaTarget, secondary.alphaSpeed, t);
        HUDLinearSetup(frame.alpha, 0.0f, frame.alphaTarget, frame.alphaSpeed, t);
        frame.SetArea(point, t);
    } else if (s == 3) {
        HUDLinearSetup(primary.alpha, 1.0f, primary.alphaTarget, primary.alphaSpeed, t);
        HUDLinearSetup(secondary.alpha, 0.0f, secondary.alphaTarget, secondary.alphaSpeed, t);
        HUDLinearSetup(frame.alpha, 1.0f, frame.alphaTarget, frame.alphaSpeed, t);
        frame.SetArea(primaryArea, t);
    } else if (s == 4) {
        HUDLinearSetup(primary.alpha, 0.0f, primary.alphaTarget, primary.alphaSpeed, t);
        HUDLinearSetup(secondary.alpha, 1.0f, secondary.alphaTarget, secondary.alphaSpeed, t);
        HUDLinearSetup(frame.alpha, 1.0f, frame.alphaTarget, frame.alphaSpeed, t);
        frame.SetArea(secondaryArea, t);
    }
}

// 0x200368: the text centred on (kHciCompassX, kHciCompassY), the frame's state 3 area around it (the frame itself
// follows at the next SetState)
void CHUDCompassBox::SetPrimaryText(const char16_t* text) {
    if (!font.font) return;
    Copy(primary.text, text, 0x80);
    const CHUDConfig& k = HUDConfig();
    const HUDArea a = HUDCalcTextArea(text, font.font, k.Int(kHciCompassX), k.Int(kHciCompassY));
    primary.x = a.x0, primary.y = a.y0;
    primaryArea = CalcFrameArea(a);
}

// 0x200438
HUDAreaF CHUDCompassBox::CalcFrameArea(const HUDArea& a) const {
    const CHUDConfig& k = HUDConfig();
    const int mx = k.Int(kHciCompassFrameX), my = k.Int(kHciCompassFrameY);
    return {float(a.x0 - mx), float(a.y0 - my), float(a.x1 + mx), float(a.y1 + my)};
}

// ---- CHUDIconPanelEx

// 0x2f0078 / Init 0x2f00c8
CHUDIconPanelEx::CHUDIconPanelEx(const char* tex) : texture(tex) {
    const CHUDConfig& k = HUDConfig();
    surface = XBVideoUseSurface(tex);
    yScale = k.iconYScale;
    depth = k.iconDepth;
    SetCorners(-0.5f, -0.5f, 0.5f, 0.5f);
}

void CHUDIconPanelEx::Update(float) {
    counter = blink == 0 ? 0 : counter + 1;
    if (counter == 1) phase = !phase;
    drawn = visible && phase;
}

// ---- CTrainingManager
void CTrainingCursor::MarkFormation(ZeroWorld& world, const scene::Vec3& pos, bool useFormationHeight) {
    if (m_meshes[0] < 0) {
        m_meshes = {world.LoadMesh(-1, CalcStrCRC("GB_region"), false),
                    world.LoadMesh(-1, CalcStrCRC("GB_region_red"), false),
                    world.LoadMesh(-1, CalcStrCRC("GB_region_green"), false)};
    }
    auto& ai = *CAIManager::Get();
    const auto formation = ai.PreviewFormation(ai.GetTeamFromUI(CHUDCmd::Get()->GetCurrTeam()), pos, nullptr, true);
    m_visible = true;
    for (size_t i = 0; i < m_positions.size(); ++i) {
        if (!formation.occupied[i]) {
            m_visible = false;
            return;
        }
        m_positions[i] = formation.positions[i];
        if (!useFormationHeight) m_positions[i].y = pos.y;
    }
}

void CTrainingCursor::Submit(ZeroWorld& world, render::DisplayList& list, scene::RenderStats* stats) const {
    if (!m_visible) return;
    for (size_t i = 0; i < m_positions.size(); ++i) {
        const int mesh = m_meshes[i == 3 ? 0 : (m_active ? 2 : 1)];
        if (mesh < 0) continue;
        scene::Mat4 local;
        local.m[3][0] = m_positions[i].x;
        local.m[3][1] = m_positions[i].y;
        local.m[3][2] = m_positions[i].z;
        world.SetLocal(mesh, local);
        world.Scene().RenderNow(mesh, list, stats);
    }
}

// 0x2f0318 / Init 0x2f04b0
CTrainingArrow::CTrainingArrow(ZeroWorld& world, const scene::Vec3& pos, uint32_t meshCrc) : position(pos) {
    mesh = world.LoadMesh(-1, meshCrc, false);
    CalculatateContraction();
}

// 0x2f0530
void CTrainingArrow::CalculatateContraction() {
    for (int a = 0; a < 3; ++a)
        contraction[size_t(a)] = std::pow(base[size_t(a)] / (base[size_t(a)] * std::pow(rate[size_t(a)], float(growFrames[size_t(a)]))),
                                          1.0f / float(shrinkFrames[size_t(a)]));
}

// 0x2f0600, once a frame
void CTrainingArrow::Update() {
    for (size_t a = 0; a < 3; ++a) {
        const int n = ++counter[a];
        float f;
        if (growing[a]) {
            f = rate[a];
            if (growFrames[a] != 0 && n % growFrames[a] == 0) counter[a] = 0, growing[a] = false;
        } else {
            f = contraction[a];
            if (n % shrinkFrames[a] == 0) growing[a] = true, f = base[a] / scale[a], counter[a] = 0;
        }
        scale[a] *= f;  // ZeroMatrix::Scale
    }
}

CTrainingManager* CTrainingManager::Get() {
    static CTrainingManager m;
    return &m;
}

void CTrainingManager::Reset() {
    spokenTime=0;
    m_cursor = {};
    m_arrows.clear();
    m_props.clear();
    m_icons.clear();
    m_store.clear();
}

// 0x2f2430
CHUDIconPanelEx* CTrainingManager::AddTrainingIcon(const char* texture) {
    m_store.push_back(std::make_unique<CHUDIconPanelEx>(texture));
    m_icons.push_back(m_store.back().get());
    return m_icons.back();
}

// AddTrainingProp (0x2f2738) binds an instance from the current level.
void CTrainingManager::AddTrainingProp(const char* name) {
    std::string instanceName = std::string(name) + "_inst";
    if (FindTrainingProp(instanceName.c_str())) return;
    const CProp* prop = CPropManager::Get()->FindGenericProp(CalcStrCRC(instanceName.c_str()));
    if (!prop) return;
    m_props.push_back({std::move(instanceName), prop, prop->world->NodeAt(prop->node).local});
}

// FindTrainingProp (0x2f28e8) compares the exact instance name.
const CProp* CTrainingManager::FindTrainingProp(const char* instanceName) const {
    for (const TrainingProp& entry : m_props)
        if (entry.instanceName == instanceName) return entry.prop;
    return nullptr;
}

namespace {
void SetTrainingPropHeight(const CProp& prop, float height) {
    scene::Mat4 local = prop.world->NodeAt(prop.node).local;
    if (local.m[3][1] == height) return;
    local.m[3][1] = height;
    prop.world->SetLocal(prop.node, local);
}
}  // namespace

// Lesson3::ShowTarget 0x1df1d70 restores the placed transform before enabling the prop.
void CTrainingManager::SetTrainingPropRaised(const char* instanceName, bool raised) {
    for (TrainingProp& entry : m_props) {
        if (entry.instanceName != instanceName) continue;
        if (entry.raised == raised) return;
        entry.raised = raised;
        entry.down = entry.released = false;
        entry.forcedPose.reset();
        entry.solver.Deactivate();
        entry.tilt = -0.78539f;
        entry.prop->world->SetLocal(entry.prop->node, entry.placed);
        if (raised) {
            auto& world = *entry.prop->world;
            const int child = world.Find(entry.prop->node, CalcStrID("p_rigidbody"));
            entry.body = CHavokManager::Get()->ActivateHKObject(world, child);
        } else {
            if (entry.body >= 0) CHavokManager::Get()->DisableBody(entry.body);
            entry.body = -1;
            SetTrainingPropHeight(*entry.prop, entry.placed.m[3][1] - 10.0f);
        }
        return;
    }
}

bool CTrainingManager::TrainingPropRaised(uint32_t name) const {
    return std::any_of(m_props.begin(), m_props.end(), [name](const TrainingProp& entry) {
        return entry.raised && CalcStrCRC(entry.instanceName.c_str()) == name;
    });
}

bool CTrainingManager::TrainingPropDown(uint32_t name) const {
    for (const auto& entry : m_props)
        if (name == CalcStrCRC(entry.instanceName.c_str())) return entry.down;
    return false;
}

void CTrainingManager::ApplyTrainingForce(const scene::Vec3& pos, float radius, float strength) {
    for (auto& entry : m_props)
        if (entry.released) entry.solver.ApplyExplosion(pos, radius, strength);
}

void CTrainingManager::ApplyTrainingHavokExplosion(const scene::Vec3& pos, float size, float force) {
    for (auto& entry : m_props)
        if (entry.released) entry.solver.ApplyHavokExplosion(pos, size, force);
}

void CTrainingManager::ClearTrainingProps() {
    for (const TrainingProp& entry : m_props) {
        if (entry.body >= 0) CHavokManager::Get()->DisableBody(entry.body);
        entry.prop->world->SetLocal(entry.prop->node, entry.placed);
    }
    m_props.clear();
}

void CTrainingManager::UpdateProps() {
    // UpdateProps (0x2f10f0) keeps initially hidden props 10 m below their placed height.
    for (TrainingProp& entry : m_props) {
        if (!entry.raised) {
            SetTrainingPropHeight(*entry.prop, entry.placed.m[3][1] - 10.0f);
            continue;
        }
        auto& world = *entry.prop->world;
        const int root = entry.prop->node;
        auto& physics = *CHavokManager::Get();
        // TrainingProp +0x48, +0x4c. Rotate the up vector around the
        // prop's first axis until the next step would increase the tilt.
        const float next = entry.tilt + .05f;
        if (entry.released || std::fabs(next) > std::fabs(entry.tilt)) {
            if (!entry.released) {
                if (entry.body < 0) continue;
                scene::Mat4 inverseBody;
                const auto& body = physics.Bodies().at(size_t(entry.body));
                if (!scene::Inverse(body.matrix, &inverseBody)) continue;
                entry.rootFromBody = Mul(world.World(root), inverseBody);
                entry.released = physics.ReleaseBody(entry.body, entry.solver);
                if (!entry.released) continue;
                // UpdateProps 0x2f1ff8 registers the raised child before its first contact sweep.
                entry.forcedPose = body.matrix;
                entry.solver.PlaceBody(physics);
            } else {
                if (entry.solver.Sleeping()) continue;
                entry.solver.Step(physics);
            }
            if (entry.forcedPose && !entry.solver.ForcePosition(*entry.forcedPose))
                entry.forcedPose.reset();
            const auto& body = entry.solver.motion.front().world;
            const int parent = world.NodeAt(root).parent;
            scene::Mat4 inverseParent;
            if (parent >= 0 && !scene::Inverse(world.World(parent), &inverseParent)) continue;
            world.SetLocal(root, Mul(Mul(entry.rootFromBody, body), inverseParent));
            physics.SyncBodyPose(world, entry.body);
            // UpdateProps 0x2f10f0 removes the target from scoring only.
            if (body.Row(1).y < .98f) entry.down = true;
            continue;
        }
        entry.tilt = next;
        const auto axis = entry.placed.Row(0);
        const auto up = scene::Vec3{0, 1, 0} * std::cos(entry.tilt) +
                        scene::Cross(axis, scene::Vec3{0, 1, 0}) * std::sin(entry.tilt);
        const auto side = scene::Cross(axis, up);
        auto pose = entry.placed;
        pose.m[1][0] = up.x, pose.m[1][1] = up.y, pose.m[1][2] = up.z;
        pose.m[2][0] = side.x, pose.m[2][1] = side.y, pose.m[2][2] = side.z;
        entry.prop->world->SetLocal(entry.prop->node, pose);
        // UpdateProps positions the sleeping body from p_rigidbody, including
        // its offset from the animated base. Keep collision with the moving mesh.
        if (entry.body >= 0) physics.SyncBodyPose(world, entry.body);
    }
}

// 0x2f1010 (UpdateIcons 0x2f1078 and UpdateProps 0x2f10f0)
// 0x2f1010: UpdateIcons, UpdateProps, UpdateArrows 0x2f2330 (the cursor: its own task)
void CTrainingManager::Update(float dt) {
    if (spokenTime>0) spokenTime-=dt;
    for (CHUDIconPanelEx* i : m_icons) i->Update(dt);
    UpdateProps();
    for (auto& a : m_arrows) a->Update();
}

// 0x2f2b30
CTrainingArrow* CTrainingManager::AddTrainingCircle(ZeroWorld& world, const scene::Vec3& pos, uint32_t mesh) {
    auto& a = *m_arrows.emplace_back(std::make_unique<CTrainingArrow>(world, pos, mesh));
    a.growFrames = {10, 10, 10};
    a.shrinkFrames = {5, 5, 5};
    a.rate = {1.06f, 1.0f, 1.06f};
    a.CalculatateContraction();
    return &a;
}

void CTrainingManager::SubmitArrows(ZeroWorld& world, render::DisplayList& list, scene::RenderStats* stats) const {
    for (const auto& a : m_arrows) {
        if (a->hidden || a->mesh < 0) continue;
        scene::Mat4 local;
        for (int i = 0; i < 3; ++i) local.m[i][i] = a->scale[size_t(i)];
        local.m[3][0] = a->position.x, local.m[3][1] = a->position.y, local.m[3][2] = a->position.z;
        world.SetLocal(a->mesh, local);
        world.Scene().RenderNow(a->mesh, list, stats);
    }
}

namespace {

void PromptRect(const HUDCanvas& c, float x, float y, float w, float h, uint32_t colour) {
    render::Material2D m;
    m.space = render::Space2D::Frame;
    m.anchor = c.anchor;
    render::DrawQuad2D(*c.list, m, x, y, x + w, y + h, 0, 0, 0, 0, colour);
}

void PromptIcon(const HUDCanvas& c, render::Material2D m, const float uv[4], float x, float y, float w, float h) {
    m.space = render::Space2D::Frame;
    m.anchor = c.anchor;
    m.blend.enable = true;
    render::DrawQuad2D(*c.list, m, x - w / 2, y - h / 2, x + w / 2, y + h / 2,
                       uv[0], uv[1], uv[2], uv[3], 0xffffffffu);
}

void LabelKeycap(const HUDCanvas& c, const std::string& label, float x, float y, float w, float h) {
    const FontRef& font = HUDInfoText().font;
    PromptRect(c, x - w / 2, y - h / 2, w, h, 0xff202020u);
    if (!font.font || !font.surface) return;
    std::vector<Font::Vertex> vertices;
    font.font->Draw(vertices, 0, 0, label.c_str(), unsigned(label.size()), 0xffffffffu);
    float left = 0, top = 0, right = 0, bottom = 0;
    for (const auto& v : vertices) {
        left = std::min(left, v.x);
        top = std::min(top, v.y);
        right = std::max(right, v.x);
        bottom = std::max(bottom, v.y);
    }
    if (right <= left || bottom <= top) return;
    const float scale = std::min(w * 0.82f / (right - left), h * 0.72f / (bottom - top));
    for (auto& v : vertices) {
        v.x = x + (v.x - (left + right) / 2) * scale;
        v.y = y + (v.y - (top + bottom) / 2) * scale;
    }
    auto m = font.surface->material;
    m.space = render::Space2D::Frame;
    m.anchor = c.anchor;
    m.blend.enable = true;
    render::DrawTriangles2D(*c.list, m, vertices.data(), vertices.size());
}

const HUDInputPrompt* FindInputPrompt(const std::string& texture) {
    const CHUDConfig& config = HUDConfig();
    for (int i = 0; i < config.inputPromptCount; ++i)
        if (texture == config.inputPrompts[i].texture) return &config.inputPrompts[i];
    return nullptr;
}

// In an aim state prefer the bound mouse buttons, including CANCEL in the third default slot.
int AimPromptKey(int command) {
    if (kbm::KeyboardPointer() && (command == kbm::kActionButton || command == kbm::kCancel)) {
        const auto* state = CHUDCmd::Get()->State();
        if (state == &CHUDGrenadeState::s_Instance || state == &CHUDTeamTargetingState::s_Instance)
            for (int key : kbm::PlayerBindings().keys[size_t(command)])
                if (key >= kbm::kMouseBase && KeyAtlasCell(key) >= 0) return key;
    }
    return kbm::PromptKey(command, 0);
}

// The picture's command where it stands now: in team view the pad's Cross turns the team, the keyboard's FACING does.
int PromptCommand(const HUDInputPrompt& prompt, int i) {
    const int command = prompt.commands[i];
    if (command == kbm::kActionButton && prompt.pad == input::PadPrompt::South && kbm::KeyboardPointer() &&
        CHUDCmd::Get()->State() == &CHUDInactiveState::s_Instance)
        return kbm::kFacing;
    // in the special-item state the D-pad's arms are the items, which have keys of their own
    if (kbm::KeyboardPointer() && CHUDCmd::Get()->State() == &CHUDGrenadeState::s_Instance) switch (command) {
        case kbm::kSelectTL: return kbm::kIndirectFire;
        case kbm::kSelectG: return kbm::kM203Grenade;
        case kbm::kSelectAR: return kbm::kFragGrenade;
        case kbm::kSelectR: return kbm::kSmokeGrenade;
        default: break;
    }
    return command;
}

bool DrawInputPrompt(const HUDCanvas& c, const std::string& texture, float x, float y, float width, float height) {
    const CHUDConfig& config = HUDConfig();
    const HUDInputPrompt* prompt = FindInputPrompt(texture);
    if (!prompt) return false;
    render::Material2D m;
    float uv[4];
    const float w = width * config.keyPromptScale, h = height * config.keyPromptScale;
    if (ui::touch::PromptGlyph(texture, &m, uv)) {
        PromptIcon(c, m, uv, x, y, w, h);
        return true;
    }
    if (!prompt->count || ui::kbm::PromptFamily() != ui::kbm::Family::Keyboard) {
        if (!ui::kbm::PadPromptMaterial(prompt->pad, &m, uv)) return false;
        PromptIcon(c, m, uv, x, y, w, h);
        return true;
    }
    constexpr float offsets[4][2] = {{0, -1}, {-1, 0}, {0, 1}, {1, 0}};
    const bool single = prompt->count == 1;
    const float kw = single ? w : w * 0.5f, kh = single ? h : h * 0.5f;
    for (int i = 0; i < prompt->count; ++i) {
        const float cx = single ? x : x + offsets[i][0] * kw;
        const float cy = single ? y : y + offsets[i][1] * kh;
        const int key = AimPromptKey(PromptCommand(*prompt, i));
        if (ui::kbm::KeycapMaterial(KeyAtlasCell(key), &m, uv)) {
            if (key < kbm::kMouseBase)
                PromptRect(c, cx - kw * 0.4f, cy - kh * 0.4f, kw * 0.8f, kh * 0.8f, 0xff202020u);
            PromptIcon(c, m, uv, cx, cy, kw, kh);
        } else {
            LabelKeycap(c, kbm::KeyLabel(key), cx, cy, kw, kh);
        }
    }
    return true;
}

}  // namespace

bool InputPromptGlyph(const std::string& texture, render::Material2D* m, float uv[4], bool* keycap) {
    const HUDInputPrompt* prompt = FindInputPrompt(texture);
    if (!prompt || prompt->count > 1) return false;
    *keycap = false;
    if (ui::touch::PromptGlyph(texture, m, uv)) return true;
    if (prompt->count == 1 && ui::kbm::PromptFamily() == ui::kbm::Family::Keyboard) {
        const int key = AimPromptKey(PromptCommand(*prompt, 0));
        if (!ui::kbm::KeycapMaterial(KeyAtlasCell(key), m, uv)) return false;
        *keycap = key < kbm::kMouseBase;
        return true;
    }
    return ui::kbm::PadPromptMaterial(prompt->pad, m, uv);
}

// 0x2f2250: the training pictures on their camera-relative quads.
void CTrainingManager::RenderTrainingIcons(const HUDCanvas& c) const {
    if (!c.list) return;
    for (const CHUDIconPanelEx* i : m_icons) {
        if (!i->drawn) continue;
        if (stereo::immersive() && xr::lesson::lookup(i->texture)!=xr::lesson::Count) continue;
        float x0, y0, x1, y1;
        CamRelToFrame(i->left, i->top, i->depth, &x0, &y0);
        CamRelToFrame(i->right, i->bottom, i->depth, &x1, &y1);
        if (DrawInputPrompt(c, i->texture, (x0 + x1) * 0.5f, (y0 + y1) * 0.5f,
                            std::fabs(x1 - x0), std::fabs(y1 - y0))) continue;
        if (!i->surface) continue;
        auto m = i->surface->material;
        m.blend.enable = true;
        m.space = render::Space2D::Frame;
        m.anchor = c.anchor;
        constexpr uint32_t white = 0xffffffffu;
        const Font::Vertex quad[] = {{x0, y0, white, 0, 1}, {x0, y1, white, 0, 0}, {x1, y1, white, 1, 0},
                                     {x0, y0, white, 0, 1}, {x1, y1, white, 1, 0}, {x1, y0, white, 1, 1}};
        render::DrawTriangles2D(*c.list, m, quad, std::size(quad));
    }
}

// CCamRelStates::SetupStates 0x30a850: the 4:3 projection DAT_0072e8b0 (the UI camera's, ui/ui_core.cpp: a Zero
// projection times diag(1, s_TVScaleDown, s_TVScaleDown, 1)) through XBVideo::SetProjMatrix (x 1.1, y 1.07), the
// view the identity
scene::ZeroCameraView CamRelCamera() {
    constexpr float kTVScaleDown = 0.75f;  // s_TVScaleDown 0x70e6bc
    scene::ZeroCameraView cam;
    std::memset(cam.proj.m, 0, sizeof cam.proj.m);
    cam.proj.m[0][2] = 1.00008333f;
    cam.proj.m[0][3] = 1.0f;
    cam.proj.m[1][1] = 1.58900487f * kTVScaleDown;
    cam.proj.m[2][0] = 1.19175363f * kTVScaleDown;
    cam.proj.m[3][2] = -0.100008331f;
    return cam;
}

// a point (right, up, depth) -> GS -> frame
void CamRelToFrame(float right, float up, float depth, float* fx, float* fy) {
    static const scene::ViewportState vp = [] {
        scene::ViewportState s;
        scene::XbSetCamera(&s, CamRelCamera());
        return s;
    }();
    const float v[4] = {right, up, depth, 1};
    float c[4] = {0, 0, 0, 0};
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i) c[j] += v[i] * vp.proj.m[i][j];
    *fx = c[0] / c[3] - (2048.0f - render::kFrameWidth * 0.5f);
    *fy = c[1] / c[3] - (2048.0f - render::kFrameHeight * 0.5f);
}

// ---- the setup and the drawing

void HUDWidgetsSetup() {
    HUDConfigSetupUsingDefaults();
    // the compass draws in s_RINameColor, which ui.ini's [RoleIndicators] RINameColor replaces (Train1: 226, 138, 12)
    HUDConfig().compass.colour = UIConfig::Get()->riNameColor;
    {
        HUDDesignatorLook& d = HUDConfig().designators;
        const UIConfig* u = UIConfig::Get();
        d.colour = u->riNameColor;
        d.nameOffset = u->riNameOffset;
        d.triHeight = u->riTriHeight;
        d.triHalfWidth = u->riTriHalfWidth;
        d.separation = u->riSeparation;
    }
    const FontRef console = FontSysGetFont(CalcStrCRC("CONSOLE"));
    HUDSubtitles = {};
    HUDInfoText().font = console;
    HUDInfoText().colours[2] = HUDConfig().Colour(kHccTeamText);
    HUDCompassBox().font = HUDCompassBox().font2 = console;
    HUDObjectiveBox().text.font = console;
    HUDObjectiveBox().Setup();
}

// CReplayDisplay::Submit 0x210d70, including the repeated start marker.
// CUIIcon 0x1d51c8 floors the origin before applying centring flags.
void SubmitReplay(const HUDCanvas& c, uint32_t time, uint32_t duration, bool paused, bool fast) {
    if (!c.list || !duration || UIConfig::Get()->IsUIOpt(0x200)) return;
    auto icon = [&](const char* name, float x, float y, float w, float h, unsigned flags) {
        const auto* surface = XBVideoUseSurface(name);
        if (!surface) return;
        x = std::floor(x) - ((flags & 2) ? w * 0.5f : 0);
        y = std::floor(y) - ((flags & 4) ? h * 0.5f : 0);
        render::DrawQuad2D(*c.list, OrthoMaterial(c, surface), x, y, x + w, y + h, 0, 0, 1, 1, 0xffffffffu);
    };
    constexpr float left = 100, right = 540, y = 390;
    icon("replay_display.tga", 0, 480 * 0.7292f, 640, 480 * 0.16666f, 0);
    render::DrawQuad2D(*c.list, OrthoMaterial(c, nullptr), left, y, right, y + 3, 0, 0, 0, 0, 0xff000000u);
    for (float x : {left, right, left}) icon("start_end_img.tga", x, y + 1, 640 * 0.05f, 480 * 0.066f, 6);
    const float position = left + (right - left) * (float(time) / float(duration));
    icon(paused ? "ind_pause.tga" : fast ? "ind_2.tga" : "ind_1.tga", position, y - 48, 64, 48, 2);

    const auto font = FontSysGetFont(CalcStrCRC("ocraext12"));
    if (!font.font || !font.surface) return;
    std::vector<Font::Vertex> vertices;
    auto label = [&](int x, const char* key) {
        const auto* text = LocationGetString(CalcStrCRC(key));
        if (const auto n = Len(text))
            font.font->Draw(vertices, x, 401, reinterpret_cast<const uint16_t*>(text), unsigned(n), 0xffffffffu);
    };
    label(145, "code.misc.play_pause");
    label(360, "code.misc.fast_forward");
    render::DrawTriangles2D(*c.list, OrthoMaterial(c, font.surface), vertices.data(), vertices.size());
}

// Lines in the level that are as wide to the eye at any distance, in one draw
struct Lines {
    std::vector<render::Vertex>& v;
    scene::Vec3 eye;
    void beam(scene::Vec3 a,scene::Vec3 b,uint32_t colour,float width) {
        const auto side=Normalize(Cross(b-a,eye-a));
        const auto edge=[&](scene::Vec3 p) { return side*(width*scene::ik::distance(p-eye)); };
        const auto u=edge(a),w=edge(b);
        for (auto p:{a-u,a+u,b-w,b-w,a+u,b+w})
            v.push_back({p.x,p.y,p.z,uint8_t(colour>>16),uint8_t(colour>>8),uint8_t(colour),uint8_t(colour>>25)});
    }
    // `axes`: of its plane, right and up
    void ring(const scene::Mat4& axes,float radius,float part,uint32_t colour,float width=.0022f,int sides=48) {
        const auto point=[&](float t) { const float a=6.2831853f*t; return TransformPoint({radius*std::sin(a),radius*std::cos(a),0},axes); };
        for (int i=0;i<sides && i<sides*part;++i) beam(point(i/float(sides)),point(std::min(part,(i+1)/float(sides))),colour,width);
    }
    void submit(render::DisplayList& list,float reach=0) {
        if (v.empty()) return;
        render::DrawState state;
        state.depthTest=render::CompareOp::GreaterOrEqual;
        state.wide=true;
        state.reach=reach;
        state.blend=render::Material2D{}.blend;
        const auto camera=list.vertexCamera();
        list.setVertexCamera(stereo::worldCamera);
        list.add(state,render::PrimType::Triangles,v.data(),v.size());
        list.setVertexCamera(camera);
        v.clear();
    }
};

// What the teams have been shown (Marks, platform/xr_orders.h): where each man will stand, and over it a post with the team's name on it, which is found
// again from afar; round a man whom it is to fire at, four corners.
static void TeamMarks(render::DisplayList& list) {
    constexpr uint32_t colours[]{0,0xffffb440,0xff62c8ff,0xffa8e070};  // Alpha, Bravo, Charlie
    static std::vector<render::Vertex> room;
    const auto eye=spatial::head().Translation();
    Lines lines{room,eye};
    const auto faded=[](uint32_t c,float share) { return uint32_t(float(c>>24)*share)<<24|(c&0xffffffu); };
    const int current=CHUDCmd::Get()->GetCurrTeam()&3;
    for (int t=1;t<4;++t) {
        const auto& m=xr::marks[t];
        const auto colour=faded(colours[t],t==current ? 1.f : .55f);
        if (m.place.on) {
            const auto flat=[](scene::Vec3 p) { return scene::Mat4{{{1,0,0,0},{0,0,1,0},{0,1,0,0},{p.x,p.y+.03f,p.z,1}}}; };
            for (int i=0;i<m.place.count;++i) lines.ring(flat(m.place.men[i]),.32f,1,colour,.0016f,20);
            const auto foot=m.place.stand;
            const float far=std::max(.5f,scene::ik::distance(eye-foot)), size=std::clamp(.020f*far,.05f,.5f);
            const auto head=foot+scene::Vec3{0,1.05f+1.6f*size,0};
            lines.beam(foot+scene::Vec3{0,.03f,0},head-scene::Vec3{0,size,0},faded(colour,.7f),.0011f);
            const auto axes=spatial::facing(head);
            const auto at=[&](float x,float y) { return TransformPoint({x*size,y*size,0},axes); };
            const scene::Vec3 corner[]{at(0,1),at(1,0),at(0,-1),at(-1,0)};
            for (int i=0;i<4;++i) lines.beam(corner[i],corner[(i+1)%4],colour,.0018f);
            if (m.place.turned) {
                const auto way=Normalize(scene::Vec3{m.place.facing.x-foot.x,0,m.place.facing.z-foot.z}), aside=scene::Vec3{-way.z,0,way.x};
                const auto from=foot+scene::Vec3{0,.04f,0}, tip=from+way*1.5f;
                lines.beam(from+way*.5f,tip,colour,.0018f);
                for (float side:{-.35f,.35f}) lines.beam(tip,tip-way*.4f+aside*side,colour,.0018f);
            }
            const auto font=HUDInfoText().font;
            if (font.font && font.surface) {
                const char16_t name[]{char16_t(u'A'+t-1),0};
                render::DisplayList card;
                std::vector<Font::Vertex> text;
                font.font->Draw(text,-Width(font.font,name,1)/2,-LineHeight(font.font)/2,reinterpret_cast<const uint16_t*>(name),1,colour);
                auto ink=font.surface->material;
                ink.space=render::Space2D::Frame;
                ink.blend.enable=true;
                render::DrawTriangles2D(card,ink,text.data(),text.size());
                spatial::mount(list,card,axes,1.15f*size/float(LineHeight(font.font)),0,0);
            }
        }
        if (m.target.on) {
            const float far=std::max(.5f,scene::ik::distance(eye-m.target.at)), r=std::clamp(.030f*far,.35f,1.2f);
            const auto axes=spatial::facing(m.target.at);
            const auto at=[&](float x,float y) { return TransformPoint({x*r,y*r,0},axes); };
            for (float x:{-1.f,1.f}) for (float y:{-1.f,1.f}) {
                lines.beam(at(x,y),at(.55f*x,y),colour,.0024f);
                lines.beam(at(x,y),at(x,.55f*y),colour,.0024f);
            }
        }
    }
    lines.submit(list);
}

// The ray follows exactly the segments traced by the ordinary cursor input.
// Depth-tested ribbons survive both near clipping and stereo disparity.
static void Guidance(render::DisplayList& list) {
    const auto& s=xr::displaySample;
    if (!s.focused || CHUDCmd::Get()->State()==&CHUDGPSState::s_Instance) return;
    TeamMarks(list);
    const bool pointing=s.hand[1].valid, calls=xr::calling>.15f;
    const double spoke=s.time-xr::said.time;
    const bool says=xr::said.text && spoke>=0 && spoke<xr::said.stays(), holds=xr::holding.text;
    if (!pointing && !calls && !says && !holds && !xr::rifleControl.raised) return;
    const auto eye=spatial::head().Translation();
    constexpr uint32_t gold=0xffffd375,green=0xff91ffb6,ink=0xf213211d;
    static std::vector<render::Vertex> room;
    Lines lines{room,eye};
    // A part of the hand's line: its near end is in his hand, the other one where he points
    const auto held=[&](scene::Vec3 a,scene::Vec3 b,uint32_t colour,float width) {
        lines.beam(a,b,colour,width);
        const auto first=uint32_t(list.vertices().size());
        lines.submit(list);
        if (list.vertices().size()!=first+6) return;
        list.recordCarried(first,2), list.recordCarried(first+4,1);
        list.recordPointed(first+2,2), list.recordPointed(first+5,1);
    };
    // What is said at a hand stands beside it on the side of the eyes' middle, and always in view, also when that hand has gone down.
    const auto atHand=[&](int side,float width) {
        const auto& h=s.hand[side];
        scene::Mat4 inv;
        scene::Inverse(spatial::head(),&inv);
        auto p=h.valid ? TransformPoint(TransformPoint(h.tip,s.reference),inv) : scene::Vec3{side ? .24f : -.24f,-.30f,-.55f};
        const float z=std::max(.25f,-p.z);
        p.x=side ? std::clamp(p.x-.05f,width-.55f*z,.50f*z)-width : std::clamp(p.x+.05f,-.50f*z,.55f*z-width);
        p.y=std::clamp(p.y-.005f,-.62f*z,.35f*z);
        p.z=-z;
        return spatial::facing(TransformPoint(p,spatial::head()));
    };
    const auto words=[](const char* label) {
        const auto* own=menutext::Translate(std::string_view(label));
        return own ? std::u16string(own) : std::u16string(label,label+std::strlen(label));
    };
    const auto wide=[&](const std::u16string& str,float metres) {
        auto font=HUDInfoText().font;
        return font.font ? (18+Width(font.font,str.c_str(),str.size())+LineHeight(font.font))*metres : 0.f;
    };
    enum class Sign { Up, Down, Tick, Cross, There };
    // Towards what a lesson means, from straight up to the right: as the eyes see it, and what is behind him lies to one side
    const auto towards=[&] {
        scene::Mat4 inv;
        scene::Inverse(spatial::head(),&inv);
        const auto to=TransformPoint(xr::lesson::asks.at,inv);
        return std::atan2(to.x,to.z<0 ? to.y : 0.f);
    };
    auto badge=[&](scene::Mat4 axes,const std::u16string& str,float fraction,float metres,Sign sign=Sign::Up) {
        auto font=HUDInfoText().font;
        if (!font.font || !font.surface) return;
        int w=Width(font.font,str.c_str(),str.size()),h=LineHeight(font.font);
        render::DisplayList card;
        render::Material2D flat;
        flat.space=render::Space2D::Frame;
        render::DrawQuad2D(card,flat,-18,-14,18+w+h,14,0,0,1,1,ink);
        auto mat=font.surface->material;
        mat.space=render::Space2D::Frame;
        mat.blend.enable=true;
        std::vector<Font::Vertex> text;
        font.font->Draw(text,15,-h/2,reinterpret_cast<const uint16_t*>(str.c_str()),unsigned(str.size()),gold);
        render::DrawTriangles2D(card,mat,text.data(),text.size());
        const float reach=spatial::clear(card,axes,metres,0,0);
        spatial::mount(list,card,axes,metres,0,0,1,false,0,reach);
        lines.ring(axes,metres*9,1,0xff46544a);
        lines.ring(axes,metres*9,fraction,gold);
        // Collect the rising sweep at a fixed twelve o'clock index.
        auto tick=[&](float x,float y) { return TransformPoint({x*metres,y*metres,0},axes); };
        if (sign==Sign::Tick) {
            lines.beam(tick(-4,0),tick(-1,-4),green,.0024f);
            lines.beam(tick(-1,-4),tick(5,4),green,.0024f);
        } else if (sign==Sign::Cross) {
            for (float x:{-3.4f,3.4f}) lines.beam(tick(-x,-3.4f),tick(x,3.4f),0xffff6a50,.0024f);
        } else {
            const bool there=sign==Sign::There;
            const float turn=there ? towards() : sign==Sign::Down ? 3.1415927f : 0,along=std::cos(turn),across=std::sin(turn),width=there ? .0024f : .0016f;
            const auto way=[&](float x,float y) { return tick(x*along+y*across,y*along-x*across); };
            const uint32_t colour=there ? 0xffff6a50 : gold;
            lines.beam(way(-3,2),way(0,5),colour,width);
            lines.beam(way(0,5),way(3,2),colour,width);
            lines.beam(way(0,5),way(0,-4),colour,width);
        }
        lines.submit(list,reach);
    };
    const float size=1.f/std::max(1.f,xr::magnification);
    if (calls) {
        // Nobody sees the hand at the ear: how soon it has the handset, and time to take it away.
        render::CarriedScope carried(list);
        badge(spatial::facing(TransformPoint({-.29f*size,-.17f*size,-.65f},spatial::head())),
              LocationFromUtf8(ui::reference::name(ui::reference::Radio,LocationCurrLanguage())),xr::calling,.0016f*size);
    }
    if (xr::rifleControl.raised) {
        auto* actor=CHUDCmd::Get()->viewed;
        auto* weapon=actor && actor->human ? actor->human->weapons[0] : nullptr;
        if (weapon && weapon->clipSize>0) {
            render::CarriedScope carried(list);
            const bool fires=!rifle::locked();
            const auto dir=Normalize(TransformVector(xr::rifleControl.line,s.reference));
            // (who looks through the sights sees where it points)
#ifdef __vita__
            constexpr float aimed=0;
#else
            const float aimed=grip::gun.aimed;
#endif
            if (const auto shown=uint32_t(255*(1-aimed));shown>8) {
                lines.ring(spatial::facing(eye+dir*4.f),.037f,1,((fires && weapon->clip ? green : gold)&0xffffff)|shown<<24);
                lines.submit(list);
            }
            // The magazine, and what the team has left as the HUD's panel says it. (Before a lesson hands out rounds there is nothing to tell.)
            if (fires) {
                char ammo[48];
                std::snprintf(ammo,sizeof ammo,"%d   %d%%",weapon->clip,CHUDDPad::Get()->GetAmmoCount(CHUDCmd::Get()->GetCurrTeam()));
                auto str=std::u16string(ammo,ammo+std::strlen(ammo));
                // An empty one: what to do, and where the new one is.
                const auto& magazine=xr::rifleControl.magazine;
                if (weapon->clip<=weapon->clipSize/6 && xr::preferences.manualReload && !magazine.busy() && xr::rifleControl.rounds.spare>0) {
                    const int other=1-xr::Rifle::side();
                    // (over what it points at: there no arm is before it, and he looks there)
                    if (!weapon->clip) {
                        const auto what=words(!s.hand[other].tracked && s.hand[other].valid ? "GRIP AT THE BELT" : other ? "RIGHT HAND TO THE BELT" : "LEFT HAND TO THE BELT");
                        const auto over=spatial::facing(eye+dir*.8f+scene::Vec3{0,.12f,0});
                        badge(spatial::facing(TransformPoint({-.5f*wide(what,.0019f),0,0},over)),what,0,.0019f,Sign::Down);
                    }
                    const auto pouch=TransformPoint(TransformPoint(xr::reload::pouch(!other),xr::beltFrame(s)),s.reference);
                    lines.ring(spatial::facing(pouch),.055f+.012f*float(std::sin(s.time*5)),1,weapon->clip ? 0xa0ffd375 : gold);
                    lines.submit(list);
                }
                badge(spatial::roundsBoard(),str,float(weapon->clip)/weapon->clipSize,.0019f);
            }
            if (says && xr::said.kind!=xr::Said::Done && xr::said.time>=xr::rifleControl.came()) {
                const auto why=words(xr::said.text);
                const float metres=.00135f*size;
                badge(atHand(xr::said.side,wide(why,metres)),why,0,metres);
            }
        }
        return;
    }
    const auto& ray=xr::pointer;
    list.pointed=ray.newer;
    constexpr uint32_t red=0xffff6a50;
    using Mark=xr::Pointer::Mark;
    const uint32_t tone=ray.mark==Mark::Refused ? red : ray.mark==Mark::Enemy ? 0xffff9c40 : ray.mark==Mark::Good ? green : gold;
    // The line is thin and pale: the mark is what one looks at.
    if (pointing) for (unsigned i=1;i<ray.count;++i) {
        const auto colour=((ray.held ? 0xe0u : ray.show ? 0xa0u : 0x60u)<<24)|(tone&0xffffff);
        if (i==1) held(ray.path[0],ray.path[1],colour,.0011f);
        else {
            const render::PointedScope pointed(list,true);
            lines.beam(ray.path[i-1],ray.path[i],colour,.0014f);
            lines.submit(list);
        }
    }
    if (pointing && ray.show) {
        const render::PointedScope pointed(list);
        const auto flat=[&](scene::Vec3 pos,float radius) {
            return scene::Mat4{{{radius,0,0,0},{0,0,radius,0},{0,radius,0,0},{pos.x,pos.y+.05f,pos.z,1}}};
        };
        const auto distance=std::max(.1f,scene::ik::distance(eye-ray.target));
        const bool body=ray.mark==Mark::Enemy;
        // On the ground it lies flat, on a man or a wall it faces the eyes. It draws together while the fingers close.
        const float radius=distance*(body ? .034f : .017f)*(ray.held ? .8f : 1.f);
        const auto axes=body || !ray.lies ? spatial::facing(ray.target) : flat(ray.target,1);
        lines.ring(axes,radius,1,tone);
        if (ray.ring>0) lines.ring(axes,radius*(body ? 1.25f : 1.6f),ray.ring,0xffffffff);
        // The cursor could not follow: where it stands (now, not when the hand was read)
        const auto actual=ray.ground ? CMovementCursor::Get()->loc.pos : ray.actual;
        if (ray.lies && !body && scene::ik::distance(actual-ray.target)>.6f) {
            lines.beam(ray.target+scene::Vec3{0,.05f,0},actual+scene::Vec3{0,.05f,0},0x80000000|(tone&0xffffff),.0012f);
            lines.ring(flat(actual,1),distance*.011f,1,ray.accepted ? green : red);
        }
        lines.submit(list);
    }
    if (const double age=s.time-xr::answer.time;age>=0 && age<.6) {
        // An order went out or a mark was set (the ring opens), or not (it closes to a cross).
        const auto at=xr::answer.at;
        const float t=float(age/.6),distance=std::max(.1f,scene::ik::distance(eye-at)),size=distance*(xr::answer.yes ? .017f+.05f*t : .024f);
        const auto axes=spatial::facing(at+scene::Vec3{0,.05f,0});
        const uint32_t colour=(uint32_t(255*(1-t*t))<<24)|((xr::answer.yes ? green : red)&0xffffff);
        lines.ring(axes,size,1,colour);
        if (!xr::answer.yes) for (float side:{-1.f,1.f})
            lines.beam(TransformPoint({-size*.6f,-size*.6f*side,0},axes),TransformPoint({size*.6f,size*.6f*side,0},axes),colour,.0024f);
        lines.submit(list);
    }
    render::CarriedScope carried(list);  // (the line and the marks so far lie in the level, but for the line's end at the hand)
    const float metres=.00135f*size;
    if (holds) {
        const auto str=words(xr::holding.text);
        badge(atHand(xr::holding.side,wide(str,metres)),str,xr::holding.part,metres);
    } else if (pointing && ray.count && ray.label && !(says && xr::said.kind!=xr::Said::Done)) {
        const auto str=words(ray.label);
        badge(atHand(1,wide(str,metres)),str,ray.ring,metres);
    } else if (says) {
        const auto str=words(xr::said.text);
        const bool elsewhere=xr::lesson::asks.placed && !std::strcmp(xr::said.text,"Not that way");
        badge(atHand(xr::said.side,wide(str,metres)),str,0,metres,elsewhere ? Sign::There :
              xr::said.kind==xr::Said::Done ? Sign::Tick : xr::said.kind==xr::Said::No ? Sign::Cross : Sign::Up);
    } else if (pointing && ray.count && ray.hint && !xr::wristVisible(s)) {
        // Two words beside the hand, until the player has given their first orders
        const auto str=words(ray.hint==1 ? "Point" : ray.hint==2 ? "Pinch to mark" : xr::lesson::guides[xr::lesson::Action].hands);
        badge(atHand(1,wide(str,metres)),str,0,metres);
    }
}

// The radio's handset in the hand that took it from the ear, on its cord from the player's back. The game's own one, which GetRadio puts into
// the Team Leader's hand, is made to be seen from behind him. (A report is the Team Leader's: who takes the handset as another man is he at once.)
static void Handset([[maybe_unused]] render::DisplayList& list) {
#ifndef __vita__
    const auto& sample=xr::displaySample;
    if (!sample.focused || stereo::chase) return;
    grip::update(sample);
    if (!grip::handsetShown) return;
    const auto plane=Mul(grip::handset,sample.reference);
    equipment::handset(list,plane,equipment::cord(plane,TransformPoint(grip::radio.shoulder,sample.reference),
                                                  TransformPoint(grip::radio.hook,sample.reference)));
#endif
}

// Presentation only. The normal game cue selection can consume a random
// stream, so play this one directly in the output mixer.
static void ExposureWarning(render::DisplayList& list) {
    static xr::Exposure state;
    const auto& s=xr::displaySample;
    auto* hud=CHUDCmd::Get();
    auto* actor=hud->viewed;
    if (!s.focused || !xr::preferences.pinnedWarning || stereo::chase || !actor ||
        actor->IsDeadOrKnockedOut() || hud->State()==&CHUDGPSState::s_Instance) {
        state.update(0,s.time,false,0);
        return;
    }
    auto top=warning::cover(*actor);
    // A presentation fixture for repeatable head sweeps in an empty street.
    if (const char* at=fsw::DevSwitch("FSW_DEV_XR_COVER")) top=std::strtof(at,nullptr);
    auto head=spatial::head();
    const float clearance=head.Translation().y-top;
    if (state.update(actor->name,s.time,std::isfinite(top),clearance,xr::preferences.pinnedVeil)) {
        xr::warningTone.play(gfMMIAVolumeUI);
        if (fsw::DevSwitch("FSW_DEV_XR_LOG"))
            std::fprintf(stderr,"XR exposed %d actor %08x head %.3f cover %.3f\n",
                         s.frame,actor->name,double(head.Translation().y),double(top));
    }
    const float fade=float(state.opacity());
    if (!state.visible() && fade<=0) return;
    auto font=HUDInfoText().font;
    if (!font.font || !font.surface) return;
    render::CarriedScope carried(list);
    const auto alert=warning::message(LocationCurrLanguage());
    const auto text=state.visible() ? alert.cue : alert.danger;
    const int h=LineHeight(font.font),w=Width(font.font,text,std::char_traits<char16_t>::length(text));
    const float half=w*.5f+15;
    render::DisplayList card;
    render::Material2D flat;
    flat.space=render::Space2D::Frame;
    const float scale=1.f/std::max(1.f,xr::magnification);
    if (!state.visible()) {
        // Overscan both asymmetric frusta. Head space keeps text level
        // with the wearer even when leaning or looking straight up.
        const auto alpha=uint32_t(255*fade+.5f)<<24;
        render::DrawQuad2D(card,flat,-4096,-4096,4096,4096,0,0,1,1,alpha|0xdc5505);
        std::vector<Font::Vertex> glyphs;
        font.font->Draw(glyphs,-w/2,-h/2,reinterpret_cast<const uint16_t*>(text),
                        unsigned(Len(text)),alpha|0xffffff);
        auto ink=font.surface->material;
        ink.space=render::Space2D::Frame;
        ink.blend.enable=true;
        render::DrawTriangles2D(card,ink,glyphs.data(),glyphs.size());
        auto plane=xr::frame(head.Row(0),head.Row(1),head.Row(2),TransformPoint({0,0,-1.5f},head));
        spatial::mount(list,card,plane,scale*std::min(.009f,1.35f/std::max(w,1)),0,0,1,true);
        return;
    }
    render::DrawQuad2D(card,flat,-half,-h,half,h,0,0,1,1,0xf02f1712);
    render::DrawQuad2D(card,flat,-half,-h,half,-h+3,0,0,1,1,0xffffa339);
    const float remaining=float((state.until-s.time)/2.2);
    render::DrawQuad2D(card,flat,-half,h-3,-half+2*half*remaining,h,0,0,1,1,0xffffa339);
    std::vector<Font::Vertex> vertices;
    font.font->Draw(vertices,-w/2,-h/2,reinterpret_cast<const uint16_t*>(text),
                    unsigned(std::char_traits<char16_t>::length(text)),0xffffe5b1);
    auto mat=font.surface->material;
    mat.space=render::Space2D::Frame;
    mat.blend.enable=true;
    render::DrawTriangles2D(card,mat,vertices.data(),vertices.size());
    auto pos=TransformPoint({0,.46f*scale,-.86f},head);
    spatial::whole(list,card,spatial::facing(pos),.00235f*scale,0,0);
}

// Eyes in a wall see nothing (game/vr_body.h)
static void Darken(render::DisplayList& list) {
    const float dark=own::buried.value;
    if (dark<=0 || stereo::chase || !xr::displaySample.focused) return;
    render::CarriedScope carried(list);
    render::DisplayList card;
    render::Material2D flat;
    flat.space=render::Space2D::Frame;
    render::DrawQuad2D(card,flat,-4096,-4096,4096,4096,0,0,1,1,uint32_t(248*std::min(dark,1.f)+.5f)<<24);
    spatial::mount(list,card,Mul(scene::PoseMatrix({},{0,0,-1.5f}),spatial::head()),.009f,0,0,1,true);
}

void SubmitHeadset(render::DisplayList& list) {
    Darken(list);
    if (!xr::binoculars.held && !xr::binoculars.mask) wrist::draw(list);
    Handset(list);
    Guidance(list);
    const auto& icons=CTrainingManager::Get()->Icons();
    if (!icons.empty() || xr::lesson::asks.on || xr::lesson::ownRifle.about() || fsw::DevSwitch("FSW_DEV_XR_LESSON")) {
        using namespace xr::lesson;
        Prompt prompt=Count;
        for (auto i:icons) {
            if (!i->visible) continue;
            auto p=lookup(i->texture);
            if (p!=Count) prompt=p;
        }
        static Prompt picture=Count, words=Count;
        const bool same=prompt!=Count && prompt==std::exchange(picture,prompt);
        const bool target=CTargetCursor::Get()->active;
        const bool items=CHUDDPad::Get()->mode!=0;
        auto* state=CHUDCmd::Get()->State();
        if (prompt==Count && (target || state==&CHUDGrenadeState::s_Instance)) prompt=Aim;
        if (prompt==Count && spokenTime>0) prompt=spokenPrompt;
        prompt=context(prompt,target,state==&CHUDGPSState::s_Instance,items,handsMode(),asks);
        // What the script waits for says more than its picture, but for the direction; and what it asked for with this very picture still counts
        // when it only waits for the team.
        if (asks.on && asks.prompt!=Count) {
            if (!((asks.prompt==Face || asks.prompt==Camera) && prompt>=North && prompt<=West)) prompt=asks.prompt;
            words=prompt;
        } else if (same && words!=Count) prompt=words;
        else words=Count;
        if (asks.done) prompt=Count;
        if (ownRifle.about()) prompt=ownRifle.did ? Count : ownRifle.shows;
        // (from one step of the script to the next something else may stand for a tick or two)
        static Prompt next=Count, shown=Count;
        static double since=0;
        const double now=xr::displaySample.time;
        if (prompt!=std::exchange(next,prompt) || now<since) since=now;
        if (now-since>=.1) shown=next;
        render::CarriedScope carried(list);
        draw(list,shown);
    }
    {
        render::CarriedScope carried(list);
        equipment::optics(list);
    }
    ExposureWarning(list);
}

void SubmitHUD(render::DisplayList& list) {
    if (spatial::active()) {
        if (CHUDCmd::Get()->flags & 0x1000) return;
        CHUDDesignatorManager::Get()->Submit({&list});
        render::DisplayList messages;
        HUDCanvas panel{&messages};
        CHUDIncomingFireIndMgr::Get()->Submit(panel);
        CTrainingManager::Get()->RenderTrainingIcons(panel);
        if (!(CHUDCmd::Get()->flags & 0x800) && !UIConfig::Get()->IsUIOpt(0x4000)) {
            // (the hourglass that the instructor speaks of: the team is about its order)
            spatial::Symbol waits;
            CHUDCmd::Get()->busyIndicator.Submit(HUDCanvas{&waits.icon});
            if (waits.any()) waits.read(list);
            if (CRulesManager::CurrentDifficulty()!=CRulesManager::Difficulty::iron) {
                if (HUDInfoText().state==2) HUDInfoText().Submit(panel);
                if (HUDCompassBox().state>=3) HUDCompassBox().Submit(panel);
                HUDObjectiveBox().Submit(panel);
            }
        }
        spatial::read(list,messages);
        return;
    }
    switch (Options().hudAspect) {
    case HudAspect::Ratio4x3: list.hudAspect = 4.0f / 3; break;
    case HudAspect::Ratio16x9: list.hudAspect = 16.0f / 9; break;
    case HudAspect::Ratio16x10: list.hudAspect = 16.0f / 10; break;
    case HudAspect::Screen: list.hudAspect = 0; break;
    }
    // DrawInterfaces (0x30b050) gates all three HUD passes on the cineractive flag.
    if (CHUDCmd::Get()->flags & 0x1000) return;
    const CHUDConfig& k = HUDConfig();
    HUDCanvas c;
    c.list = &list;
    if (coop::PartnerVR()) LabelKeycap(c,"VR",560,45,32,17);
    // FUN_0030aed8 calls CHUDCmd::Submit with the video camera. Authentic
    // hides enemy, team and cover designators but keeps the radio flashes.
    c.anchor = k.AnchorOf(kHwDesignators);
    CHUDDesignatorManager::Get()->Submit(c);
    CHUDIncomingFireIndMgr::Get()->Submit(c);  // CHUDCmd::Submit's last draw
    c.anchor = k.AnchorOf(kHwTrainingIcons);
    CTrainingManager::Get()->RenderTrainingIcons(c);
    // CHUDCmd::SubmitCameraRelative 0x1f1c18.
    if (!(CHUDCmd::Get()->flags & 0x800) && !UIConfig::Get()->IsUIOpt(0x4000)) {
        // (The panels open, close and slide in steps of a tick, too.)
        static const render::Thing panels;
        const auto panel = [&](auto& widget, int which) {
            const render::MarkerScope at(list, panels, which);
            widget.Submit(c);
        };
        c.anchor = k.busy.anchor;
        panel(CHUDCmd::Get()->busyIndicator, 0);
        c.anchor = k.AnchorOf(kHwDPad);
        panel(*CHUDDPad::Get(), 1);
        if (CRulesManager::CurrentDifficulty() != CRulesManager::Difficulty::iron) {
            c.anchor = k.AnchorOf(kHwInfoText);
            panel(HUDInfoText(), 2);
            c.anchor = k.AnchorOf(kHwCompassBox);
            panel(HUDCompassBox(), 3);
            c.anchor = k.AnchorOf(kHwObjectiveBox);
            panel(HUDObjectiveBox(), 4);
        }
    }
    // FUN_0030b000: CUICompass::Render (the drawing half; its logic ran in the tick), CBreachUI (the breach task)
    c.anchor = k.AnchorOf(kHwCompass);
    CUICompass::Get()->Submit(c);
    // Captured pointer: put its centre on the same ray as UpdatePointer, including wide views.
    if (kbm::KeyboardPointer() && kbm::PointerState()) {
        const auto& p = kbm::Player();
        if (!p.pointerMoved || !p.pointerViewWidth || !p.pointerViewHeight) return;
        const auto l = render::ComputeFrameLayout(p.pointerViewWidth, p.pointerViewHeight);
        const float x = 320 + (p.pointerX * l.outW / 16384.f - l.centreX) / l.scaleX;
        const float y = 224 + (p.pointerY * l.outH / 16384.f - l.centreY) / l.scaleY;
        render::Material2D mat;
        mat.space = render::Space2D::Frame;
        auto cross = [&](float w, float r, uint32_t colour) {
            render::DrawQuad2D(list, mat, x - w, y - r, x + w, y + r, 0, 0, 0, 0, colour);
            render::DrawQuad2D(list, mat, x - r, y - w, x + r, y + w, 0, 0, 0, 0, colour);
        };
        cross(1.75f, 7, 0xff000000);
        cross(.75f, 6, 0xffffffff);
    }
}

}  // namespace fsw::game
