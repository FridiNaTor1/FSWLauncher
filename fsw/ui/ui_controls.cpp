// The CUI* controls (see ui_menu.h for the sources).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "interface/crc.h"
#include "main/level.h"
#include "main/location.h"
#include "main/menu_text.h"
#include "main/settings.h"
#include "mmi/trig.h"
#include "network/session.h"
#include "script/script.h"
#include "sound/sound_engine.h"
#include "platform/xr_menu.h"
#include "ui/display_menu.h"
#include "ui/shell.h"
#include "ui/ui_kbm.h"
#include "ui/ui_menu.h"
#include "main/controller_reconnect.h"
#include "ui/ui_video.h"

namespace {
// property names (CalcStrCRC)
enum : uint32_t {
    P_XPos = 0x6cde64a5u, P_YPos = 0xb0b3fe12u, P_Width = 0x2f6d7f50u, P_Height = 0x86010476u, P_Font = 0x78d5cfd4u,
    P_Justify = 0x5fd29cacu, P_Enabled = 0xa949c077u, P_Hidden = 0xc2e99543u, P_LegendButtons = 0x26072666u,
    P_UpControl = 0xba8d234eu, P_DownControl = 0xee2468b4u, P_LeftControl = 0x0b345d86u, P_RightControl = 0x01827becu,
    P_DataRef = 0x35e3ca78u,  // +0x148, also set by ReadCSVFile
    P_UpdateFunction = 0x9b41761fu, P_ActivatedFunction = 0x8c20a9f1u, P_AActive = 0xcd6d75a5u,
    P_XActive = 0x1771919eu, P_YActive = 0x5826f98fu, P_LeftActive = 0xe93cdbd2u, P_RightActive = 0x45f24e39u,
    P_UpActive = 0xf1e77b9au, P_DownActive = 0x6da3c371u, P_PosAnimation = 0xfdf8526bu,
    P_PositionalAnimationTime = 0x024b6514u, P_StartXPos = 0xd1bcef7au, P_StartYPos = 0x0dd175cdu,
    P_DestXPos = 0xe6188cf5u, P_DestYPos = 0x3a751642u, P_BlinkInterval = 0x301ae9deu, P_Text = 0xcb28d32du,
    P_TextColor = 0xf3e3c63fu, P_TextHighLightColor = 0xd6914477u, P_Image = 0x76802a4eu,
    P_HighlightImage = 0x8624d570u, P_Alpha = 0x59d598fcu, P_Bitmap = 0xe04b5bbcu, P_Function = 0x3dc5f7b9u,
    P_Menu = 0xe8fdc531u, P_ActivatedSound = 0x1c31f899u,
    P_FocusSound = 0x0cd061ebu, P_AppendItem = 0x1f4bff48u, P_DeleteItems = 0x9625dcb3u,
    P_CurrentSelectedItem = 0x08301feau, P_OverrideHDTV = 0xeb07ac63u, P_Video = 0xba6f1217u,
    P_StopAtEnd = 0xc7ac41f2u, P_Timer = 0x5ab44811u, P_Interrupt = 0x4c79a316u, P_NextMenu = 0xf5cc3583u,
};
uint32_t Crc(const char* s) { return CalcStrCRC(s); }
const uint32_t kCenterVert = Crc("CenterVert"), kTextVertOffset = Crc("TextVertOffset");

uint32_t ScaleAlpha(uint32_t c, float a) {
    return (c & 0x00ffffffu) | uint32_t(int(float(c >> 24) * a) & 0xff) << 24;
}
}  // namespace

// ---- CUIControl ----

CUIControl::CUIControl(uint32_t cls) : classCRC(cls) {
    font = CalcStrCRC("CONSOLE");
}

// 0x1b1c80. Inherit layout and navigation. Callbacks, data binding,
// focus, active animations and blinking belong to the new instance.
CUIControl::CUIControl(const CUIControl& o)
    : crc(o.crc), classCRC(o.classCRC), alpha(o.alpha), upControl(o.upControl), downControl(o.downControl),
      leftControl(o.leftControl), rightControl(o.rightControl), activatedFunction(o.activatedFunction),
      updateFunction(o.updateFunction), xPos(o.xPos), yPos(o.yPos), width(o.width), height(o.height),
      font(o.font), justify(o.justify), enabled(o.enabled), hidden(o.hidden), legendBits(o.legendBits),
      fontScaleX(o.fontScaleX), fontScaleY(o.fontScaleY), startX(o.startX), startY(o.startY),
      destX(o.destX), destY(o.destY), menu(o.menu) {
    SetPos(xPos, yPos);
}

void CUIControl::SetPos(float x, float y) { pos = ui::Convert(x, y); }

bool CUIControl::HiddenOrBlinkOff() const {
    if (hidden) return true;
    if (blinkInterval > 0.001f && std::fmod(blinkTime, blinkInterval + blinkInterval) < blinkInterval) return true;
    return false;
}

static uint32_t LegendListToBits(uint32_t crc) {
    const char* s = InvertCRC(crc);
    if (!s) return 0;
    auto has = [&](char ch) {
        for (const char* p = s; *p; ++p)
            if ((*p | 0x20) == (ch | 0x20)) return true;
        return false;
    };
    return (has('A') ? 1u : 0u) | (has('B') ? 2u : 0u) | (has('X') ? 4u : 0u) | (has('Y') ? 8u : 0u) |
           (has('L') ? 0x10u : 0u) | (has('R') ? 0x20u : 0u);
}

int CUIControl::SetProperty(uint32_t name, int v) {
    switch (name) {
    case P_DataRef: dataRef = uint32_t(v); return 0;
    case P_Font: font = uint32_t(v); return 0;
    case P_LegendButtons: legendBits = LegendListToBits(uint32_t(v)); return 0;
    case P_PositionalAnimationTime: animLength = float(v); return 0;
    case P_RightControl: rightControl = uint32_t(v); return 0;
    case P_LeftControl: leftControl = uint32_t(v); return 0;
    case P_UpControl: upControl = uint32_t(v); return 0;
    case P_DownControl: downControl = uint32_t(v); return 0;
    // 0x1b2128 tests callbacks against one, Enabled and Hidden against zero.
    case P_XActive: cbX.active = v == 1; return 0;
    case P_YActive: cbY.active = v == 1; return 0;
    case P_AActive: cbA.active = v == 1; return 0;
    case P_LeftActive: cbLeft.active = v == 1; return 0;
    case P_RightActive: cbRight.active = v == 1; return 0;
    case P_UpActive: cbUp.active = v == 1; return 0;
    case P_DownActive: cbDown.active = v == 1; return 0;
    case P_Justify:
        justify = uint32_t(v) == ui::kJustifyCenter || uint32_t(v) == ui::kJustifyRight ? uint32_t(v) : ui::kJustifyLeft;
        return 0;
    case P_Enabled: enabled = v != 0; return 0;
    case P_Hidden: hidden = v != 0; return 0;
    case P_UpdateFunction: updateFunction = uint32_t(v); return 0;
    case P_ActivatedFunction: activatedFunction = uint32_t(v); return 0;
    case P_PosAnimation: posAnimation = v != 0; return 0;
    default: return 2;
    }
}

int CUIControl::SetProperty(uint32_t name, float v) {
    switch (name) {
    case P_XPos: xPos = v; break;
    case P_YPos: yPos = v; break;
    case P_Width: width = ui::ConvertWidth(v); return 0;
    case P_Height: height = ui::ConvertHeight(v); return 0;
    case P_StartXPos: startX = v; return 0;
    case P_StartYPos: startY = v; return 0;
    case P_DestXPos: destX = v; return 0;
    case P_DestYPos: destY = v; return 0;
    case P_BlinkInterval: blinkInterval = v; return 0;
    default: return 2;
    }
    SetPos(xPos, yPos);
    return 0;
}

bool CUIControl::GetPropertyInt(uint32_t name, uint32_t* out) const {
    switch (name) {
    // 0x1b2490
    case P_DataRef: *out = dataRef; return true;
    case P_Font: *out = font; return true;
    case P_Justify: *out = justify; return true;
    case P_Enabled: *out = enabled; return true;
    case P_Hidden: *out = hidden; return true;
    case P_ActivatedFunction: *out = activatedFunction; return true;
    case P_UpdateFunction: *out = updateFunction; return true;
    case P_UpControl: *out = upControl; return true;
    case P_DownControl: *out = downControl; return true;
    case P_LeftControl: *out = leftControl; return true;
    case P_RightControl: *out = rightControl; return true;
    default: return false;
    }
}

int CUIControl::SetPropertyCSV(const char* line) {
    if (!line) return -2;
    char buf[0x400];
    std::strncpy(buf, line, sizeof buf - 1);
    buf[sizeof buf - 1] = 0;
    char* p = buf;
    while (*p == ',') ++p;
    if (!*p) return 3;
    char* e = p;
    while (*e && *e != ',') ++e;
    if (!*e || !e[1]) return 3;
    *e = 0;
    const uint32_t name = CalcStrCRC(p);
    CVariant v;
    if (v.ReadFromCSVString(e + 1) != 0) return -3;
    switch (v.type) {
    case CVariant::kFloat: return SetProperty(name, v.f);
    case CVariant::kCRC:
    case CVariant::kColor:
    case CVariant::kInt: return SetProperty(name, v.i);
    case CVariant::kString:
        SetProperty(name, v.s.c_str());
        return SetProperty(name, int(CalcStrCRC(v.s.c_str())));
    default: return -3;
    }
}

// GetNextControl 0x1b2b20: follows the link in the direction past disabled and hidden controls
static uint32_t GetNextControl(uint32_t dirName, uint32_t target) {
    for (int guard = 0; target && guard < 64; ++guard) {
        CUIControl* c = MenuManager()->FindControl(target);
        if (!c) return target;
        if (c->enabled && !c->HiddenOrBlinkOff()) return target;
        uint32_t next = 0;
        if (!c->GetPropertyInt(dirName, &next)) return 0;
        target = next;
    }
    return 0;
}

bool CUIControl::ProcessMessage(const CUIMessage& m) {
    uint32_t dir, target;
    switch (m.msg) {
    case kMsgUp: dir = P_UpControl, target = upControl; break;
    case kMsgDown: dir = P_DownControl, target = downControl; break;
    case kMsgLeft: dir = P_LeftControl, target = leftControl; break;
    case kMsgRight: dir = P_RightControl, target = rightControl; break;
    case kMsgInit:
    case kMsgReset: ResetPositionalAnimation(); return false;
    default: return false;
    }
    if (const uint32_t next = GetNextControl(dir, target)) MenuManager()->SetFocus(next);
    return true;
}

void CUIControl::Update(uint32_t ms) {
    if (posAnimation && animRunning) {
        animTime += float(ms);
        if (animLength == 0) {
            xPos = destX, yPos = destY;
        } else {
            const float t = std::clamp(animTime, 0.0f, animLength);
            xPos = ((animLength - t) * startX + t * destX) / animLength;
            yPos = ((animLength - t) * startY + t * destY) / animLength;
        }
        SetPos(xPos, yPos);
    }
    blinkTime += float(ms) * 0.001f;
    if (updateFunction) CallHelperFunction(updateFunction);
}

void CUIControl::CallHelperFunction(uint32_t f) {
    if (!CallControlHelper(f, this) && menu) menu->CallHelperFunction(f);
}

// ---- CUIStaticControl ----

CUIStaticControl::CUIStaticControl(uint32_t c) : CUIControl(c) {}

std::unique_ptr<CUIControl> CUIStaticControl::Clone() const {
    auto copy = std::make_unique<CUIStaticControl>(*this);
    copy->focused = focused;  // 0x1bb360 restores this after copying the base
    return copy;
}

int CUIStaticControl::SetProperty(uint32_t name, int v) {
    switch (name) {
    case P_Text: textCRC = uint32_t(v); return 0;
    case P_Bitmap:
        bitmap = uint32_t(v);
        icon.Load(InvertCRC(uint32_t(v)));
        return 0;
    case 0xdad23a78u: outline = v; return 0;
    case P_TextColor: textColor = uint32_t(v); return 0;
    default: return CUIControl::SetProperty(name, v);
    }
}

int CUIStaticControl::SetProperty(uint32_t name, const char* v) {
    if (name == P_Text) {
        text = v ? std::string(v).substr(0, 400) : std::string();
        wtext.clear();
    }
    return CUIControl::SetProperty(name, v);
}

int CUIStaticControl::SetPropertyW(uint32_t name, const char16_t* v) {
    if (name == P_Text) {
        wtext = v ? std::u16string(v).substr(0, 400) : std::u16string(u"NULL");
        text.clear();
    }
    return CUIControl::SetPropertyW(name, v);
}

void CUIStaticControl::Render() {
    const float xs = ui::ConvertPixelWidth(1) * fontScaleX, ys = ui::ConvertPixelHeight(1) * fontScaleY;
    if (HiddenOrBlinkOff()) return;
    ui::Vec2 p = GetPos();
    if (bitmap) {
        icon.SetPos(p);
        icon.width = width, icon.height = height;
        icon.Submit(false, false, false);
        return;
    }
    const FontRef f = FontSysGetFont(font);
    if (!f.font) return;
    const float ol = outline ? xs + xs : 0.0f;
    if (dataRef) {
        if (const char* s = DataRegistry()->GetString(dataRef)) {
            const float x = ui::PadText(p.x, width, ui::TextWidth(*f.font, s), justify, CUIIcon::_bHDTVCorrectAR, fontScaleX);
            ui::DrawText(f, xs, ys, ol, x, p.y, s, std::strlen(s), textColor);
        }
        return;
    }
    const char16_t* translated = !text.empty() && textCRC == 0 ? fsw::menutext::Translate(text) : nullptr;
    if (!text.empty() && textCRC == 0 && !translated) {
        const float x = ui::PadText(p.x, width, ui::TextWidth(*f.font, text.c_str()), justify, CUIIcon::_bHDTVCorrectAR, fontScaleX);
        ui::DrawText(f, xs, ys, ol, x, p.y, text.c_str(), text.size(), textColor);
        return;
    }
    std::u16string w;
    if (translated) w = translated;  // (QoL: a native caption in the current language, main/menu_text.h)
    else if (!wtext.empty()) w = fsw::menutext::Tr(wtext);
    else if (textCRC) {
        const char16_t* s = ui::ShellString(textCRC);
        if (s) w = s;
    }
    if (w.size() > 400) w.resize(400);
    // word wrap (+0x760): text wider than 510 pixels by the 'A' advance is cut into lines by HUDWordWrap,
    // each one font line height (Font[5]) below the previous
    // (the Japanese disc, 0x1bc728: the text's own width, as its characters are not all as wide as an 'A')
    constexpr int kWrapWidth = 510;  // gp-0x78d4
    const bool wide = std::ranges::any_of(w, [](char16_t c) { return c >= 0x1100; });
    const int whole = wide ? int(ui::TextWidth(*f.font, w.c_str())) : int(w.size()) * f.font->Width('A');
    if (!wordWrap || whole <= kWrapWidth) {
        const float x = ui::PadWideText(p.x, width, ui::TextWidth(*f.font, w.c_str()), justify, CUIIcon::_bHDTVCorrectAR, fontScaleX);
        ui::DrawText(f, xs, ys, ol, x, p.y, w.c_str(), w.size(), textColor);
        return;
    }
    float y = p.y;
    for (const std::u16string& line : HUDWordWrap(*f.font, w, kWrapWidth)) {
        if (!line.empty()) {
            const float x = ui::PadWideText(p.x, width, ui::TextWidth(*f.font, line.c_str()), justify, CUIIcon::_bHDTVCorrectAR, fontScaleX);
            ui::DrawText(f, xs, ys, ol, x, y, line.c_str(), line.size(), textColor);
        }
        y += float(f.font->headerByte(5)) * ys;
    }
}

// HUDWordWrap 0x1fd118: lines of at most `width` pixels, cut after the last word that fits (inside a word when none
// fits); the spaces at a line's start are skipped
std::vector<std::u16string> HUDWordWrap(const Font& font, const std::u16string& text, int width) {
    std::vector<std::u16string> lines;
    size_t at = 0;
    while (lines.size() < 0x191) {
        while (at < text.size() && (text[at] == u' ' || text[at] == u'\t')) ++at;
        size_t cut = std::u16string::npos, i = at;
        int sum = 0;
        char16_t prev = u' ';
        for (; i < text.size(); ++i) {
            const char16_t c = text[i];
            if ((c == u' ' || c == u'\t') && prev != u' ' && prev != u'\t') cut = i;
            if (i > at && LocationBreaksBefore(c)) cut = i;
            prev = c;
            sum += font.Width(int(c));
            if (sum > width) break;
        }
        if (cut == std::u16string::npos || i >= text.size()) cut = i;
        if (cut == at && i < text.size()) cut = at + 1;  // (a glyph wider than the line: the original never ends)
        lines.push_back(text.substr(at, cut - at));
        if (i >= text.size()) break;
        at = cut;
    }
    return lines;
}

// ---- CUIImageControl ----

int CUIImageControl::SetProperty(uint32_t name, int v) {
    if (name == P_Image) {
        if (v) icon.Load(InvertCRC(uint32_t(v)));
        return 0;
    }
    if (name == P_Alpha) {
        icon.colour = uint32_t(v & 0xff) << 24 | 0x00ffffffu;
        return 0;
    }
    if (name == P_OverrideHDTV) overrideHDTV = v == 1;
    return CUIControl::SetProperty(name, v);
}

void CUIImageControl::Render() {
    if (HiddenOrBlinkOff()) return;
    const bool saved = CUIIcon::_bHDTVCorrectAR;
    if (overrideHDTV) CUIIcon::_bHDTVCorrectAR = false;
    // Resolve the parent here instead of caching its matrix on Update (0x1b4fd8).
    icon.SetPos(GetPos());
    icon.width = width, icon.height = height;
    // Port (owner 2026-12-17): the message boxes' darkening overlay covers a wide output's whole width
    icon.fillOutput = IsPopupOverlayImage(*this) || IsWideBackdrop(*this);
    icon.Submit(false, false, false);
    if (overrideHDTV) CUIIcon::_bHDTVCorrectAR = saved;
}

// CUITimedImageControl 0x1bd050..0x1bd188. Unlike timed video,
// any non-release input can advance the image when interruptible.
int CUITimedImageControl::SetProperty(uint32_t name, int v) {
    if (name == P_Timer) return timer = v, 0;
    if (name == P_Interrupt) return interrupt = v != 0, 0;
    if (name == P_NextMenu) return nextMenu = uint32_t(v), 0;
    return CUIImageControl::SetProperty(name, v);
}

void CUITimedImageControl::Update(uint32_t ms) {
    CUIImageControl::Update(ms);
    elapsed += ms;
    if (int32_t(elapsed) >= timer) LoadMenu();
}

bool CUITimedImageControl::ProcessMessage(const CUIMessage& m) {
    switch (m.msg) {
    case 6: case 8: case 10: case 12: case 14: case 16: case 18: case 20: case 22: case 24: case 26:
    case kMsgInit: case kMsgFocus: case kMsgReset:
        return CUIControl::ProcessMessage(m);
    default:
        if (interrupt) LoadMenu();
        return true;
    }
}

void CUITimedImageControl::LoadMenu() {
    if (!nextMenu) return;
    if (nextMenu == CalcStrCRC("NewProfileMenu")) {
        extern void LaunchGameMenus();
        LaunchGameMenus();
    } else MenuManager()->LaunchMenu(nextMenu, 0, 0, 1);
}

// ---- CUIButton ----

CUIButton::CUIButton(uint32_t c) : CUIControl(c) {
    focusSound = CalcStrCRC("menu::hud_click_lite");
    activatedSound = CalcStrCRC("menu::poc_confirmbeep");
    legendBits = LegendListToBits(CalcStrCRC("AB"));
}

void CUIButton::PlaySound(uint32_t cue) {
    if (cue) CSoundEngine::Get()->Play(cue, -1.0f, true);
}

// 0x1b0f70 copies the button style and releases the pressed state.
CUIButton::CUIButton(const CUIButton& o)
    : CUIControl(o), focusSound(o.focusSound), activatedSound(o.activatedSound), caption(o.caption),
      textCRC(o.textCRC), textColor(o.textColor), textHighlightColor(o.textHighlightColor),
      disabledColor(o.disabledColor), textVertOffset(o.textVertOffset), centerVert(o.centerVert),
      image(o.image), highlightImage(o.highlightImage) {}

std::unique_ptr<CUIControl> CUIMultipleFunctionalButton::Clone() const {
    auto copy = std::make_unique<CUIMultipleFunctionalButton>(*this);
    copy->label.clear();  // 0x1b78a0
    copy->refresh = {};
    return copy;
}

int CUIButton::SetProperty(uint32_t name, int v) {
    if (name == P_Text) return textCRC = uint32_t(v), 0;
    if (name == P_TextColor) return textColor = uint32_t(v), 0;
    if (name == P_TextHighLightColor) return textHighlightColor = uint32_t(v), 0;
    if (name == 0xd4f69e14u) return disabledColor = uint32_t(v), 0;
    if (name == kTextVertOffset) return textVertOffset = v, 0;
    if (name == kCenterVert) return centerVert = v, 0;
    if (name == P_FocusSound) return focusSound = uint32_t(v), 0;
    if (name == P_ActivatedSound) return activatedSound = uint32_t(v), 0;
    if (name == P_Image) {
        if (v) image.Load(InvertCRC(uint32_t(v)));
        return 0;
    }
    if (name == P_HighlightImage) {
        if (v) highlightImage.Load(InvertCRC(uint32_t(v)));
        return 0;
    }
    return CUIControl::SetProperty(name, v);
}

bool CUIButton::ProcessMessage(const CUIMessage& m) {
    switch (m.msg) {
    case kMsgAUp: pressed = false; return true;
    case kMsgA: PlaySound(activatedSound); pressed = true; return true;
    case kMsgFocus: PlaySound(focusSound); focused = true; return true;
    case kMsgUnfocus: focused = false; return true;
    default: return CUIControl::ProcessMessage(m);
    }
}

void CUIButton::Render() {
    RenderLabel(!caption.empty() ? fsw::menutext::Tr(caption) : textCRC ? ui::ShellString(textCRC) : nullptr);
}

void CUIButton::RenderLabel(const char16_t* s) {
    if (HiddenOrBlinkOff()) return;
    const ui::Vec2 p = GetPos();
    CUIIcon3D& ic = focused && highlightImage.HasImage() ? highlightImage : image;
    ic.colour = ScaleAlpha(0xffffffffu, alpha);
    ic.SetPos(p);
    ic.width = width, ic.height = height;
    ic.Submit(false, false, false);
    const FontRef f = FontSysGetFont(font);
    if (!f.font || !s) return;
    const float xs = ui::ConvertPixelWidth(1), ys = ui::ConvertPixelHeight(1);
    float y = p.y;
    if (centerVert) y += (height - ys * float(f.font->headerByte(5))) * 0.5f;
    y -= ys * float(textVertOffset);
    const float x = ui::PadWideText(p.x, width, ui::TextWidth(*f.font, s), justify, CUIIcon::_bHDTVCorrectAR);
    const uint32_t c = !enabled ? disabledColor : focused ? textHighlightColor : textColor;
    std::u16string w(s);
    ui::DrawText(f, xs, ys, 0, x, y, w.c_str(), w.size(), ScaleAlpha(c, alpha));
}

// ---- CUIFunctionalButton ----

int CUIFunctionalButton::SetProperty(uint32_t name, int v) {
    if (name == P_Function) return function = uint32_t(v), 0;
    return CUIButton::SetProperty(name, v);
}

bool CUIFunctionalButton::ProcessMessage(const CUIMessage& m) {
    if (m.msg == kMsgX && cbX.active && cbX.fn) {
        PlaySound(activatedSound);
        cbX.fn();
        return true;
    }
    if (m.msg == kMsgA && function) {
        if (CallFunctionalButton(function, this)) return true;
    }
    return CUIButton::ProcessMessage(m);
}

void CUIMultipleFunctionalButton::Render() { RenderLabel(fsw::menutext::Tr(label)); }

// CUIMultipleFunctionalButton::ProcessMessage 0x1b7b70
bool CUIMultipleFunctionalButton::ProcessMessage(const CUIMessage& m) {
    if (m.msg == kMsgRefresh) {
        if (refresh) refresh();
        return true;
    }
    const bool left = m.msg == kMsgLeft || m.msg == kMsgL1;
    if (!left && m.msg != kMsgRight && m.msg != kMsgR1) return CUIFunctionalButton::ProcessMessage(m);
    const auto& cb = left ? cbLeft : cbRight;
    if (cb.active && cb.fn) {
        cb.fn();
        PlaySound(focusSound);
    }
    return true;
}

// ---- CUILaunchMenuButton ----

int CUILaunchMenuButton::SetProperty(uint32_t name, int v) {
    if (name == P_Menu) return menuCRC = uint32_t(v), 0;
    return CUIButton::SetProperty(name, v);
}

bool CUILaunchMenuButton::ProcessMessage(const CUIMessage& m) {
    if (m.msg == kMsgA) {
        PlaySound(activatedSound);
        if (menuCRC == 0x8a9921a9u /*GO_BACK*/ || menuCRC == 0x50f93858u) {
            MenuManager()->GoBackAMenu(true);
            return true;
        }
        if (menuCRC == 0xaf2463f3u) {
            MenuManager()->RestoreDefaults();
            return true;
        }
        if (menuCRC == 0xc21f7bc2u) return true;
        if (fsw::stereo::enabled && menuCRC==CalcStrCRC("ControllerHelp"))
            ui::OpenVrReference(!fsw::xr::handMenu);
        else if (menuCRC) MenuManager()->LaunchMenu(menuCRC, 0, 0, 1);
        if (cbA.active && cbA.fn) cbA.fn();
        return true;
    }
    return CUIButton::ProcessMessage(m);
}

// ---- CUISelectorControl ----

CUISelectorControl::CUISelectorControl(uint32_t c) : CUIFunctionalButton(c) {
    focusSound = CalcStrCRC("menu::hud_click_lite");
    activatedSound = CalcStrCRC("menu::poc_confirmbeep");
    focused = false;
    legendBits = LegendListToBits(CalcStrCRC("BLR"));
}

// 0x1b8bc8 preserves the menu and string tables but starts a new selection.
std::unique_ptr<CUIControl> CUISelectorControl::Clone() const {
    auto copy = std::make_unique<CUISelectorControl>(*this);
    copy->stringRef = 0;
    copy->selected = copy->committed = copy->itemCount = 0;
    copy->imageIndex = copy->imageCount = 0;
    copy->current = 0x5dea1bfdu;
    copy->hasDefault = false;
    for (int i = 0; i < kMax; ++i) {
        copy->items[i] = 0;
        copy->witems[i].clear();
        copy->images[i] = {};
    }
    return copy;
}

int CUISelectorControl::SetProperty(uint32_t name, int v) {
    static const uint32_t kUpdateTrainingData = Crc("UpdateTrainingData"), kAddMenu = Crc("AddMenu"),
                          kAddString = Crc("AddString"), kAddImage = Crc("AddImage"),
                          kMenuActive = Crc("MenuActive"), kImageActive = Crc("ImageActive"),
                          kDefault = Crc("default");
    if (name == 0x631f4856u) return stringRef = uint32_t(v), 0;
    if (name == P_AppendItem) {
        if (itemCount >= kMax) return -5;
        items[itemCount++] = uint32_t(v);
        return 0;
    }
    if (name == P_LeftControl || name == P_RightControl) return 0;
    if (name == P_CurrentSelectedItem) {
        if (v != 0 && v >= itemCount) return CUIFunctionalButton::SetProperty(name, v);
        selected = v, committed = v;
        current = items[v];
        imageIndex = v;
        return 0;
    }
    if (name == P_FocusSound) return focusSound = uint32_t(v), 0;
    if (name == P_ActivatedSound) return activatedSound = uint32_t(v), 0;
    if (name == kAddMenu) {
        if (menuCount < kMax) menus[menuCount++] = uint32_t(v);
        return 0;
    }
    if (name == kAddString) {
        if (stringCount < kMax) strings[stringCount++] = uint32_t(v);
        return 0;
    }
    if (name == kUpdateTrainingData) {
        extern void AddTrainingData(CUIControl * c);
        AddTrainingData(this);
        return 0;
    }
    if (name == kAddImage) {
        if (imageCount >= kMax || !v) return 0;
        images[imageCount++].Load(InvertCRC(uint32_t(v)));
        return 0;
    }
    if (name == P_DeleteItems) {
        initialised = false;
        itemCount = 0, stringCount = 0, current = 0, menuCount = 0, text = 0, selected = 0;
        return 0;
    }
    if (name == P_Image || name == P_HighlightImage) {
        if (!v) return 0;
        (name == P_Image ? selImage : selHighlight).Load(InvertCRC(uint32_t(v)));
        hasImage = true;
        return 0;
    }
    if (name == 0x6b33e199u /*DataJustify*/) {  // +0x6ec (Render pads both texts with the control's Justify +0x144)
        dataJustify = uint32_t(v) == ui::kJustifyCenter || uint32_t(v) == ui::kJustifyRight ? uint32_t(v) : ui::kJustifyLeft;
        return 0;
    }
    if (name == 0x72c42216u) return initialised = false, 0;
    if (name == kDefault) {
        if (!dataRef) return 0;
        DataRegistry()->UIRegisterDefault(dataRef, v);
        hasDefault = true;
        return 0;
    }
    if (name == P_TextHighLightColor) return selTextHighlight = uint32_t(v), 0;
    if (name == P_Text) return text = uint32_t(v), 0;
    if (name == kMenuActive) return menuActive = v == 1, 0;
    if (name == kImageActive) return imageActive = v == 1, 0;
    if (name == P_TextColor) return selTextColor = uint32_t(v), 0;
    return CUIFunctionalButton::SetProperty(name, v);
}

int CUISelectorControl::SetProperty(uint32_t name, float v) {
    static const uint32_t kDataX = Crc("DataXPos"), kDataY = Crc("DataYPos"), kDataW = Crc("DataWidth"),
                          kDataH = Crc("DataHeight"), kImageX = Crc("ImageXPos"), kImageY = Crc("ImageYPos"),
                          kImageW = Crc("ImageWidth"), kImageH = Crc("ImageHeight");
    if (name == kDataX || name == kDataY) {
        (name == kDataX ? dataX : dataY) = v;
        dataPos = ui::Convert(dataX, dataY);
        return 0;
    }
    if (name == kDataW) return dataW = ui::ConvertWidth(v), 0;
    if (name == kDataH) return dataH = ui::ConvertHeight(v), 0;
    if (name == kImageX || name == kImageY) {
        (name == kImageX ? imageX : imageY) = v;
        imagePos = ui::Convert(imageX, imageY);
        return 0;
    }
    if (name == kImageW) return imageW = ui::ConvertWidth(v), 0;
    if (name == kImageH) return imageH = ui::ConvertHeight(v), 0;
    return CUIFunctionalButton::SetProperty(name, v);
}

int CUISelectorControl::SetPropertyW(uint32_t name, const char16_t* v) {
    if (name == P_AppendItem) {
        if (itemCount >= kMax) return -5;
        items[itemCount] = 0;
        witems[itemCount++] = v ? v : u"";
        return 0;
    }
    return CUIFunctionalButton::SetPropertyW(name, v);
}

void CUISelectorControl::Initialise() {
    if (dataRef) {
        if (!hasDefault) {
            if (int* p = DataRegistry()->GetInt(dataRef)) selected = *p;
        } else {
            selected = DataRegistry()->GetDefault(dataRef);
            if (int* p = DataRegistry()->GetInt(dataRef)) *p = selected;
        }
    }
    selected = std::clamp(selected, 0, kMax - 1);
    if (stringRef)
        if (int* p = DataRegistry()->GetInt(stringRef)) *p = int(strings[selected]);
    committed = selected;
    current = items[selected];
    if (strings[selected]) text = strings[selected];
    initialised = true;
    imageIndex = selected;
}

// cases 3 / 4 of ProcessMessage
void CUISelectorControl::Step(int dir) {
    PlaySound(focusSound);
    if (itemCount <= 0) return;
    selected += dir;
    if (selected < 0) selected = itemCount - 1;
    if (selected >= itemCount) selected = 0;
    current = items[selected];
    if (strings[selected]) text = strings[selected];
    imageIndex += dir;
    if (imageIndex < 0) imageIndex = imageCount - 1;
    if (imageIndex >= imageCount) imageIndex = 0;
    if (dataRef)
        if (int* p = DataRegistry()->GetInt(dataRef)) {
            *p = selected;
            WriteFlag = 1;
        }
    if (stringRef)
        if (int* p = DataRegistry()->GetInt(stringRef)) *p = int(strings[selected]);
    current = items[selected];
    if (strings[selected]) text = strings[selected];
    imageIndex = selected;
    Callback& cb = dir < 0 ? cbLeft : cbRight;
    if (cb.active && cb.fn) cb.fn();
    if (activatedFunction) CallHelperFunction(activatedFunction);
}

bool CUISelectorControl::ProcessMessage(const CUIMessage& m) {
    switch (m.msg) {
    case kMsgLeft: Step(-1); return true;
    case kMsgRight: Step(1); return true;
    case kMsgA:
        if (cbA.active && cbA.fn) cbA.fn();
        return CUIFunctionalButton::ProcessMessage(m);
    case kMsgInit:
        if (itemCount > 0) Initialise();
        return true;
    case kMsgFocus: PlaySound(focusSound); focused = true; return true;
    case kMsgUnfocus: focused = false; return true;
    case kMsgReset: Initialise(); return true;
    default: return CUIFunctionalButton::ProcessMessage(m);
    }
}

void CUISelectorControl::Render() {
    if (!initialised) {
        Initialise();
        if (!initialised) return;
    }
    if (HiddenOrBlinkOff()) return;
    const float xs = ui::ConvertPixelWidth(1), ys = ui::ConvertPixelHeight(1);
    if (hasImage) {
        CUIIcon3D& ic = focused ? selHighlight : selImage;
        ic.SetPos(dataPos);
        ic.width = dataW, ic.height = dataH;
        ic.Submit(false, false, false);
    }
    ui::Vec2 p = GetPos();
    const FontRef f = FontSysGetFont(font);
    if (!f.font) return;
    const uint32_t colour = focused ? selTextHighlight : selTextColor;
    const float lineH = ys * float(f.font->headerByte(5));
    if (centerVert) p.y += (height - lineH) * 0.35f;
    p.y -= ys * float(textVertOffset);
    std::u16string w;
    if (text) {
        if (const char16_t* s = ui::ShellString(text)) w = s;
        if (w.size() > 0xff) w.resize(0xff);
        const float x = ui::PadWideText(p.x, width, ui::TextWidth(*f.font, w.c_str()), justify, CUIIcon::_bHDTVCorrectAR);
        ui::DrawText(f, xs, ys, 0, x, p.y, w.c_str(), w.size(), colour);
    }
    ui::Vec2 d = dataPos;
    // the item: the current item's text key (+0x800), else its wide string (+0x770 + selected * 4); with neither,
    // the original's buffer still holds the label text drawn above (wcsncpy is skipped), so that is drawn again
    if (current) {
        w.clear();
        if (const char16_t* s = ui::ShellString(current)) w = s;
    } else if (!witems[std::clamp(selected, 0, kMax - 1)].empty()) {
        w = fsw::menutext::Tr(witems[std::clamp(selected, 0, kMax - 1)]);
    }
    if (centerVert) d.y += (dataH - lineH) * 0.5f;
    const float x = ui::PadWideText(d.x, dataW, ui::TextWidth(*f.font, w.c_str()), justify, CUIIcon::_bHDTVCorrectAR);
    if (dataX == xPos && dataY == yPos && text) d.y += lineH * 0.5f;
    ui::DrawText(f, xs, ys, 0, x, d.y, w.c_str(), w.size(), colour);
    if (imageActive && !ui::AdditivePass() && imageIndex >= 0 && imageIndex < kMax) {
        CUIIcon3D& ic = images[imageIndex];
        ic.SetPos(imagePos);
        ic.width = imageW, ic.height = imageH;
        ic.Submit(false, false, false);
    }
}

// ---- CUIListBoxControl ----

CUIListBoxControl::CUIListBoxControl(uint32_t c) : CUIControl(c) {
    focusSound = CalcStrCRC("menu::hud_click_lite");
    activatedSound = CalcStrCRC("menu::poc_confirmbeep");
}

// 0x1b5740. Style and menu survive, the visible list and its five icons start empty.
std::unique_ptr<CUIControl> CUIListBoxControl::Clone() const {
    auto copy = std::make_unique<CUIListBoxControl>(*this);
    copy->count = copy->selected = copy->first = 0;
    copy->items.clear();
    copy->icons.clear();
    copy->matches.clear();
    copy->highlight = copy->cursor = copy->highlightCursor = copy->upArrow = copy->downArrow = {};
    return copy;
}

int CUIListBoxControl::SetProperty(uint32_t name, int v) {
    static const uint32_t kUpArrow = 0x801e7567u, kDownArrow = 0xf36ef9edu, kCursor = 0x854e3f56u,
                          kHighlightCursor = 0xa3efa688u, kDeleteItem = 0xb85113c7u;
    switch (name) {
    // 0x1b59c8 leaves first for Render to scroll back one row per pass.
    case P_DeleteItems: selected = count = 0; items.clear(); matches.clear(); icons.clear(); return 0;
    case P_ActivatedSound: activatedSound = uint32_t(v); return 0;
    case P_CurrentSelectedItem:
        if (v == 0 || v < count) selected = v;
        return 0;
    case P_RightControl: rightControl = uint32_t(v); return 0;
    case P_LeftControl: leftControl = uint32_t(v); return 0;
    case P_FocusSound: focusSound = uint32_t(v); return 0;
    case P_UpControl: case P_DownControl: return 0;
    case P_Menu: menuCRC = uint32_t(v); return 0;
    case P_TextColor: textColor = uint32_t(v); return 0;
    case P_TextHighLightColor: textHighlight = uint32_t(v); return 0;
    default: break;
    }
    if (name == kUpArrow) return upArrow.Load(InvertCRC(uint32_t(v))), 0;
    if (name == kDownArrow) return downArrow.Load(InvertCRC(uint32_t(v))), 0;
    if (name == kCursor) return cursor.Load(InvertCRC(uint32_t(v))), 0;
    if (name == P_HighlightImage) return highlight.Load(InvertCRC(uint32_t(v))), 0;
    if (name == kHighlightCursor) return highlightCursor.Load(InvertCRC(uint32_t(v))), 0;
    // SetIcon / SetIcon2: the last appended item's two icons (item +0x670 /
    // +0x674), indices into the table at 0x4fdf90 (7 VoiceOn_listbox, 8
    // VoiceOff_listbox; the friend / invite entries are Xbox Live only).
    static const uint32_t kSetIcon = CalcStrCRC("SetIcon"), kSetIcon2 = CalcStrCRC("SetIcon2");
    if ((name == kSetIcon || name == kSetIcon2) && count > 0) {
        icons.resize(size_t(count));
        icons.back()[name == kSetIcon2] = v;
        return 0;
    }
    if (name == kDeleteItem) {
        const int i = v == -1 ? selected : v;
        if (i >= 0 && i < count) {
            items.erase(items.begin() + i);
            if (size_t(i) < matches.size()) matches.erase(matches.begin() + i);
            if (size_t(i) < icons.size()) icons.erase(icons.begin() + i);
            --count;
        }
        if (i > 0 && selected >= i) --selected;
        return 0;
    }
    return CUIControl::SetProperty(name, v);
}

int CUIListBoxControl::SetProperty(uint32_t name, const char* v) {
    if (name == P_AppendItem) {
        if (count < 0x80) {
            items.emplace_back(v ? v : "");
            ++count;
        }
        return 0;
    }
    return CUIControl::SetProperty(name, v);
}

// 0x1b5d88. Navigation properties fall through to the common control.
bool CUIListBoxControl::GetPropertyInt(uint32_t name, uint32_t* out) const {
    switch (name) {
    case P_CurrentSelectedItem: *out = uint32_t(selected); return true;
    case P_FocusSound: *out = focusSound; return true;
    case P_ActivatedSound: *out = activatedSound; return true;
    case P_Menu: *out = menuCRC; return true;
    case P_TextColor: *out = textColor; return true;
    case P_TextHighLightColor: *out = textHighlight; return true;
    default: return CUIControl::GetPropertyInt(name, out);
    }
}

bool CUIListBoxControl::ProcessMessage(const CUIMessage& m) {
    switch (m.msg) {
    case kMsgUp:
    case kMsgDown:
        if (m.msg == kMsgUp && selected > 0) --selected;
        if (m.msg == kMsgDown && selected < count - 1) ++selected;
        if (dataRef)
            if (int* p = DataRegistry()->GetInt(dataRef)) *p = selected;
        CUIButton::PlaySound(focusSound);
        return true;
    case kMsgA:
        CUIButton::PlaySound(activatedSound);
        if (menuCRC) MenuManager()->LaunchMenu(menuCRC, 0, 0, 1);
        if (cbA.active && cbA.fn) cbA.fn();
        return true;
    case kMsgX:
        CUIButton::PlaySound(activatedSound);
        if (cbX.active && cbX.fn) cbX.fn();
        return true;
    case kMsgY:
        CUIButton::PlaySound(activatedSound);
        if (cbY.active && cbY.fn) cbY.fn();
        return true;
    case kMsgL1:
    case kMsgR1: {
        const Callback& cb = m.msg == kMsgL1 ? cbL1 : cbR1;
        if (!cb.active || !cb.fn) return CUIControl::ProcessMessage(m);
        CUIButton::PlaySound(activatedSound);
        cb.fn();
        return true;
    }
    case kMsgInit:
    case kMsgReset:
        selected = 0;
        if (dataRef)
            if (int* p = DataRegistry()->GetInt(dataRef)) *p = selected;
        return true;
    case kMsgFocus: CUIButton::PlaySound(focusSound); focused = true; return true;
    case kMsgUnfocus: focused = false; return true;
    default: return CUIControl::ProcessMessage(m);
    }
}

void CUIListBoxControl::RowLayout(const Font& f, float* rowH, int* rows, float* margin) const {
    *rowH = float(f.headerByte(5)) * ui::ConvertPixelHeight(1) * 1.5f;
    *rows = int(height / *rowH) - 2;
    *margin = (height - float(*rows) * *rowH) * 0.5f;
}

int CUIListBoxControl::ItemAt(float y) const {
    const FontRef f = FontSysGetFont(font);
    if (!f.font) return -1;
    float rowH, margin;
    int rows;
    RowLayout(*f.font, &rowH, &rows, &margin);
    const float r = (y - GetPos().y - margin) / rowH;
    if (r < 0 || int(r) >= rows || first + int(r) >= count) return -1;
    return first + int(r);
}

// 0x1b6418..0x1b64cc replaces only the additive pass alpha for the scroll arrows.
uint32_t CUIListBoxControl::ArrowTint(uint32_t tint, uint32_t ms) {
    float sine;
    MMI::Vu0SinCos(float(ms) * .019f, &sine, nullptr);
    return (tint & 0xffffffu) | (uint32_t((sine * .1f + .1f) * 255.f) << 24);
}

void CUIListBoxControl::Render() {
    if (HiddenOrBlinkOff()) return;
    if (upArrow.GetImagePixWidth() == 0) upArrow.Load("SHELL_LIST_UPARROW.tga");
    if (downArrow.GetImagePixWidth() == 0) downArrow.Load("SHELL_LIST_DOWNARROW.tga");
    const float xs = ui::ConvertPixelWidth(1), ys = ui::ConvertPixelHeight(1);
    const FontRef f = FontSysGetFont(font);
    if (!f.font) return;
    const ui::Vec2 p = GetPos();
    const bool blink = ui::AdditivePass();
    if (!blink) {
        highlight.SetPos(p);
        highlight.width = width, highlight.height = height;
        highlight.Submit(false, false, false);
    }
    float rowH, margin;
    int rows;
    RowLayout(*f.font, &rowH, &rows, &margin);
    // A signed negative selection can be stored but is never a vector index.
    if (selected < first && first > 0) --first;
    if (selected >= first + rows) ++first;
    const uint32_t tint = ui::Tint();
    if (blink) ui::SetTint(ArrowTint(tint, ui::SysClock()));
    const float arrow = width * 0.05f;  // fGpffff86f4
    for (int i = 0; i < 2; ++i) {
        const float x = p.x + (i == 0 ? width * 0.0175f : width * 0.9825f - arrow);
        if (first != 0) {
            upArrow.SetPos({x, p.y + margin * 0.49f});
            upArrow.width = arrow, upArrow.height = arrow;
            upArrow.Submit(false, false, false);
        }
        if (first + rows < count) {
            downArrow.SetPos({x, p.y + height - margin * 0.8f});
            downArrow.width = arrow, downArrow.height = arrow;
            downArrow.Submit(false, false, false);
        }
    }
    if (blink) ui::SetTint(tint);
    // CUIListBoxControl::Render 0x1b6138 positions the three OptiMatch
    // columns in camera-plane units and compresses glyph widths to 90%.
    constexpr float unit = ui::kScreenW / (2 * 11.187994956970215f);
    const float host = p.x + (3 + std::clamp((width / unit - 10) / 15, 0.f, 10.f)) * unit;
    const float chapter = host + 5.3f * unit;
    const float connection = chapter + 4.2f * unit;
    if (!blink && !matches.empty()) {
        auto heading = [&](float x, const char* key) {
            const std::u16string_view label = LocationGetString(CalcStrCRC(key));
            ui::DrawText(f, xs * .9f, ys, 2 * xs, x, p.y + margin * .35f, label.data(), label.size(), 0xfffae6a0);
        };
        heading(host, "menu.xboxlive.CreateMatch.OptiMatchResultMenu.Host");
        heading(chapter, "menu.xboxlive.CreateMatch.OptiMatchResultMenu.Chapter");
        heading(connection, "menu.xboxlive.CreateMatch.OptiMatchResultMenu.Connection");
    }
    for (int r = 0; r < rows && first + r < count; ++r) {
        const int i = first + r;
        const std::string& s = items[size_t(i)];
        const float rowY = p.y + margin + rowH * float(r);
        const float ty = rowY + (rowH - ys * float(f.font->headerByte(5))) * 0.5f;
        const float tx = ui::PadText(p.x, width, ui::TextWidth(*f.font, s.c_str()), justify, CUIIcon::_bHDTVCorrectAR);
        if (i == selected) {
            highlightCursor.SetPos({p.x, rowY});
            highlightCursor.width = width, highlightCursor.height = rowH;
            highlightCursor.Submit(false, false, false);
        } else if (!blink) {
            cursor.SetPos({p.x, rowY});
            cursor.width = width, cursor.height = rowH;
            cursor.Submit(false, false, false);
        }
        const auto color = i == selected ? textHighlight : textColor;
        if (size_t(i) < matches.size()) {
            const auto& match = matches[i];
            // PAL item +0x670/+0x674 selects two row-height icons.
            if (!blink) {
                auto drawIcon = [&](CUIIcon3D& icon, const char* name, float x) {
                    if (!icon.HasImage() && !icon.Load(name)) return;
                    icon.SetPos({x, rowY});
                    icon.width = icon.height = rowH;
                    icon.Submit(false, false, false);
                };
                if (match.headset) drawIcon(headsetIcon, "VoiceOn_listbox", host - 2 * unit);
                if (match.privateRoom) drawIcon(lockIcon, "GameInviteSent", host - unit);
            }
            ui::DrawText(f, xs * .9f, ys, 0, host, ty, s.data(), s.size(), color);
            ui::DrawText(f, xs * .9f, ys, 0, chapter, ty, match.chapter.data(), match.chapter.size(), color);
            ui::DrawText(f, xs * .9f, ys, blink ? 0 : 2 * xs, connection, ty, match.connection.data(), match.connection.size(),
                         match.color);
        } else {
            if (size_t(i) < icons.size() && !blink)
                for (int k = 0; k < 2; ++k) {
                    // The icon table at 0x4fdf90: 2 FriendOnline, 3 FriendInviteReceived_listbox,
                    // 4 FriendInviteSent_listbox, 5 GameInviteReceived, 6 GameInviteSent, 7 / 8 voice on / off.
                    static const char* const names[] = {"FriendOnline", "FriendInviteReceived_listbox",
                                                        "FriendInviteSent_listbox", "GameInviteReceived",
                                                        "GameInviteSent", "VoiceOn_listbox", "VoiceOff_listbox"};
                    const int icon = icons[size_t(i)][k];
                    if (icon < 2 || icon > 8) continue;
                    auto& image = icon == 7 ? headsetIcon : icon == 8 ? voiceOffIcon : friendIcons[size_t(icon - 2)];
                    if (!image.HasImage() && !image.Load(names[icon - 2])) continue;
                    image.SetPos({host - float(2 - k) * unit, rowY});
                    image.width = image.height = rowH;
                    image.Submit(false, false, false);
                }
            ui::DrawText(f, xs, ys, 0, tx, ty, s.c_str(), s.size(), color);
        }
    }
}

// ---- CUITextEditControl ----

int MAX_TEXT_SIZE = 0x10;
bool gbHidePassword = false;

namespace CTextEditGrid {
static const char* s_Charlist = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!,\xbd";  // StdGrid
static const int s_Width = 6, s_LastRowMissing = 3;
static int NumChars() { return int(std::strlen(s_Charlist)); }
static int Height() { return (NumChars() - 1) / s_Width + 1; }
bool IsValidPos(int x, int y) { return x >= 0 && x < s_Width && y >= 0 && y < Height() && y * s_Width + x < NumChars(); }
char GetChar(int x, int y) { return IsValidPos(x, y) ? s_Charlist[y * s_Width + x] : 0; }
}  // namespace CTextEditGrid

CUITextEditControl::CUITextEditControl(uint32_t c) : CUIControl(c) {
    col = CTextEditGrid::s_Width - CTextEditGrid::s_LastRowMissing - 1;
    row = CTextEditGrid::Height() - 1;
    focused = true;
    focusSound = CalcStrCRC("menu::hud_click_lite");
    activatedSound = CalcStrCRC("menu::poc_confirmbeep");
}

// 0x1bc0b8 starts at the last grid key with the original focus and text buffer.
std::unique_ptr<CUIControl> CUITextEditControl::Clone() const {
    auto copy = std::make_unique<CUITextEditControl>(*this);
    copy->focused = focused;
    copy->col = CTextEditGrid::s_Width - CTextEditGrid::s_LastRowMissing - 1;
    copy->row = CTextEditGrid::Height() - 1;
    copy->selectedImage = {};
    return copy;
}

int CUITextEditControl::SetProperty(uint32_t name, int v) {
    if (name == P_TextHighLightColor) return textHighlight = uint32_t(v), 0;
    if (name == 0xa8177fbeu /*SelectedImage*/) selectedImage.Load(InvertCRC(uint32_t(v)));
    else if (name == P_TextColor) return textColor = uint32_t(v), 0;
    return CUIControl::SetProperty(name, v);
}

int CUITextEditControl::SetProperty(uint32_t name, float v) {
    if (name == 0x458dee34u) return boxX = v, 0;       // TextBoxXPos
    // TextWidth / TextHeight are 3D lengths on the UI plane (the projector's half extents 11.188 x 8.391 -> UI units)
    if (name == 0x1586c160u) return textWidth = ui::ConvertWidth(v / (2 * 11.187994956970215f)), 0;  // TextWidth
    // TextHeight ("TextHeigtht" in the CSV: never set)
    if (name == 0x96078f30u) return textHeight = ui::ConvertHeight(v / (2 * 8.390995979309082f)), 0;
    if (name == 0x99e07483u) return boxY = v, 0;       // TextBoxYPos
    return CUIControl::SetProperty(name, v);
}

int CUITextEditControl::SetProperty(uint32_t name, const char* v) {
    if (name == P_Text) {
        text = const_cast<char*>(v);
        return 0;
    }
    return CUIControl::SetProperty(name, v);
}

void CUITextEditControl::Clear() {
    if (text) *text = 0;
}

void CUITextEditControl::Capitalize() {
    if (!capitals || !text) return;
    for (char* c = text; *c; ++c)
        if (*c >= 'a' && *c <= 'z') *c = char(*c - 'a' + 'A');
}

void CUITextEditControl::ToggleCase() {
    if (caseKey) small = !small;
}

char CUITextEditControl::KeyAt(int c, int r) const {
    using namespace CTextEditGrid;
    if (caseKey && r == Height() - 1 && c == s_Width - s_LastRowMissing) return kCaseKey;
    const char ch = GetChar(c, r);
    return Small() && ch >= 'A' && ch <= 'Z' ? char(ch - 'A' + 'a') : ch;
}

void CUITextEditControl::Type(char32_t c) {
    using namespace CTextEditGrid;
    if (!text) return;
    const auto choose = [&](char key) {
        const char* at = std::strchr(s_Charlist, key);
        if (key && at) col = int(at - s_Charlist) % s_Width, row = int(at - s_Charlist) / s_Width;
    };
    const size_t n = std::strlen(text);
    if (c == U'\b') {
        edited = true;
        choose('!');
        if (!n) return;
        text[n - 1] = 0;
        CUIButton::PlaySound(activatedSound);
        return;
    }
    if (c < U' ' || c > U'~') return;
    char ch = char(c);
    const bool lower = ch >= 'a' && ch <= 'z', upper = ch >= 'A' && ch <= 'Z';
    if (anyText ? refused.find(ch) != refused.npos : !lower && !upper && !(ch >= '0' && ch <= '9')) return;
    if (lower && !anyText && !caseKey) ch = char(ch - 'a' + 'A');
    // the first character replaces the default text, as the first move in the grid does
    const size_t length = edited ? n : 0;
    if ((ch == ' ' && !length) || int(length) >= (capacity ? capacity : MAX_TEXT_SIZE) - 1) return;
    edited = true;
    text[length] = ch;
    text[length + 1] = 0;
    if (caseKey && (lower || upper)) small = lower != shift;  // the grid shows the case being typed
    if (lower || upper || (ch >= '0' && ch <= '9')) choose(lower ? char(c - U'a' + U'A') : ch);
    CUIButton::PlaySound(activatedSound);
}

void CUITextEditControl::Accept() {
    if (!text || !*text) return;
    Capitalize();
    if (cbA.active && cbA.fn) cbA.fn();
}

void CUITextEditControl::ProcessAButtonMsg() {
    const size_t n = std::strlen(text);
    const char ch = KeyAt(col, row);
    if (ch == '!') {
        if (n) text[n - 1] = 0;
    } else if (ch == ',') {
        Clear();
    } else if (uint8_t(ch) == 0xbd) {
        Accept();
    } else if (ch == kCaseKey) {
        ToggleCase();
    } else if (ch == ' ' && n == 0) {
    } else if (int(n) < (capacity ? capacity : MAX_TEXT_SIZE) - 1) {
        text[n] = ch;
        text[n + 1] = 0;
    }
}

bool CUITextEditControl::ProcessMessage(const CUIMessage& m) {
    using namespace CTextEditGrid;
    bool r = true;
    auto firstEdit = [&] {
        if (!edited) {
            Clear();
            edited = true;
        }
    };
    switch (m.msg) {
    case kMsgUp:
        CUIButton::PlaySound(focusSound);
        firstEdit();
        if (!KeyAt(col, row - 1)) {
            row = Height() - 1;
            if (!KeyAt(col, row)) row = Height() - 2;
        } else {
            --row;
        }
        break;
    case kMsgDown:
        CUIButton::PlaySound(focusSound);
        firstEdit();
        row = KeyAt(col, row + 1) ? row + 1 : 0;
        break;
    case kMsgLeft:
        CUIButton::PlaySound(focusSound);
        firstEdit();
        if (KeyAt(col - 1, row)) --col;
        else for (col = s_Width - 1; !KeyAt(col, row);) --col;
        break;
    case kMsgRight:
        CUIButton::PlaySound(focusSound);
        firstEdit();
        col = KeyAt(col + 1, row) ? col + 1 : 0;
        break;
    case kMsgA:
        CUIButton::PlaySound(activatedSound);
        if (text) ProcessAButtonMsg();
        break;
    case kMsgX:
        CUIButton::PlaySound(activatedSound);
        Clear();
        break;
    case kMsgY:
        // QoL: the port's own Y action (the password editors' show / hide); the original's grid has none
        if (cbY.active && cbY.fn) {
            CUIButton::PlaySound(focusSound);
            cbY.fn();
        } else {
            r = CUIControl::ProcessMessage(m);
        }
        break;
    case kMsgL1:
        if (caseKey) {
            CUIButton::PlaySound(focusSound);
            ToggleCase();
        } else {
            r = CUIControl::ProcessMessage(m);
        }
        break;
    default: r = CUIControl::ProcessMessage(m); break;
    }
    focused = true;
    return r;
}

ui::Vec2 CUITextEditControl::CellPoint(int c, int r, float* cellW, float* cellH) const {
    // the grid cursor: cells 1.57 x 1.04 3D units from (pos + 0.14 width, pos - 0.13 height)
    *cellW = ui::ConvertWidth(1.57f / (2 * 11.187994956970215f));
    *cellH = ui::ConvertHeight(1.04f / (2 * 8.390995979309082f));
    const ui::Vec2 p = GetPos();
    return {p.x + 0.14f * width + *cellW * float(c), p.y + 0.13f * height + *cellH * float(r)};
}

void CUITextEditControl::RenderPrompt(const FontRef& f, ui::Vec2 at) const {
    const auto* title = dynamic_cast<CUIStaticControl*>(MenuManager()->FindControl(CalcStrCRC("Header")));
    if (!title) return;
    std::u16string s = !title->wtext.empty() ? fsw::menutext::Tr(title->wtext) : std::u16string();
    if (s.empty() && title->textCRC)
        if (const char16_t* t = ui::ShellString(title->textCRC)) s = t;
    if (s.empty()) return;
    // (the line ends as far from the right edge as it begins from the left one)
    const float room = ui::ConvertWidth(2 * (0.5f - boxX)) / ui::ConvertPixelWidth(1);
    const float fit = std::min(0.8f, room / float(std::max(1, ui::TextWidth(*f.font, s.c_str()))));
    ui::DrawText(f, ui::ConvertPixelWidth(1) * fit, ui::ConvertPixelHeight(1) * fit, 0, at.x, at.y, s.c_str(), s.size(),
                 (textHighlight & 0xffffffu) | 0x80000000u);
}

void CUITextEditControl::Render() {
    Capitalize();
    if (HiddenOrBlinkOff() || !text) return;
    const float xs = ui::ConvertPixelWidth(1), ys = ui::ConvertPixelHeight(1);
    const FontRef f = FontSysGetFont(font);
    if (!f.font) return;
    // GetTextPos: Convert(TextBoxXPos, TextBoxYPos); y -= (TextHeight + pxH * Font[5]) / 2 in 3D (down = +)
    ui::Vec2 tp = ui::Convert(boxX, boxY);
    tp.y += (textHeight + ys * float(f.font->headerByte(5))) * 0.5f;
    const std::string s = ((masked && !reveal) || gbHidePassword) ? std::string(std::strlen(text), '*') : std::string(text);
    tp.x = ui::PadText(tp.x, textWidth, ui::TextWidth(*f.font, s.c_str()), justify, false);
    ui::DrawText(f, xs, ys, 0, tp.x, tp.y, s.c_str(), s.size(), textHighlight);
    if (s.empty() && ui::kbm::ScreenKeyboard()) RenderPrompt(f, tp);
    for (int r = 0; r < CTextEditGrid::Height(); ++r)
        for (int c = 0; c < CTextEditGrid::s_Width; ++c) {
            const char ch = KeyAt(c, r);
            if (!ch) return;
            if (!focused || c != col || r != row) continue;
            float cw, chh;
            ui::Vec2 cp = CellPoint(c, r, &cw, &chh);
            cp.x -= cw * 0.25f;
            cp.y -= chh * 0.25f;
            if (ch == ' ' || ch == '!' || ch == ',' || ch == kCaseKey || uint8_t(ch) == 0xbd) cw += cw, chh *= 1.5f;
            selectedImage.SetPos(cp);
            selectedImage.colour = uint32_t(int(alpha * 255.0f) & 0xff) << 24 | 0xffffffu;
            selectedImage.width = cw * 0.5f, selectedImage.height = chh * 0.5f;
            selectedImage.Submit(false, false, false);
            return;
        }
}

// ---- CUIVideoControl / CUITimedVideoControl ----

CUIVideoControl::CUIVideoControl(uint32_t c) : CUIControl(c) {}
CUIVideoControl::~CUIVideoControl() = default;
void CUIVideoControl::FreeControl() { player.reset(); }
// 0x1be2d0: construct a new player and reset both end flags. The
// original leaves the stream ID unwritten until the Video property.
// Initialize it to zero so an early refresh cannot load a stale stream.
CUIVideoControl::CUIVideoControl(const CUIVideoControl& o) : CUIControl(o) {}

void CUIVideoControl::Load(uint32_t v) {
    if (!player) player = std::make_unique<CVideoPlayer>();
    player->Load(v, stopAtEnd);
}

int CUIVideoControl::SetProperty(uint32_t name, int v) {
    if (name == P_StopAtEnd) return stopAtEnd = v != 0, 0;
    if (name != P_Video) return CUIControl::SetProperty(name, v);
    uint32_t id = uint32_t(v);
    if (id == 0x0e626a8eu) {  // the outro / training movie: Training<n>.stream after a training lesson
        id = fsw::script::CScript::MovieStream();
        if (CSettings::Get()->levelCRC == CSettings::s_TrainingCRC) {
            char n[32];
            std::snprintf(n, sizeof n, "Training%d.stream", CSettings::Get()->missionIndex + 1);
            id = CalcStrCRC(n);
        }
    } else if (id == 0x56341880u) {
        id = SelectedBonusVideo();
    } else if (id == 0x88dd1603u) {
        id = CalcStrCRC("Credits.stream");
    } else if (id == 0xe5fe7664u /*ATTRACT_STREAM*/) {
        static int n = 0;
        if (++n > 4) n = 0;
        char s[32];
        std::snprintf(s, sizeof s, "Attract%d.stream", n);
        id = CalcStrCRC(s);
    }
    video = id;
    Load(id);
    return 0;
}

bool CUIVideoControl::ProcessMessage(const CUIMessage& m) {
    if (m.msg == kMsgRefresh) {
        // 0x1be600 reloads the embedded video object on stack return. FreeControl
        // released our player when the submenu opened, including the six panels.
        if (!player) player = std::make_unique<CVideoPlayer>();
        player->Load(video, false);
        return true;
    }
    return CUIControl::ProcessMessage(m);
}

void CUIVideoControl::Render() {
    if (HiddenOrBlinkOff() || !player) return;
    player->Submit(GetPos(), width, height);
}

void CUIVideoControl::Update(uint32_t ms) {
    CUIControl::Update(ms);
    if (player) player->Update(ms);
    if (!player || player->Done()) ended = true;
}

int CUITimedVideoControl::SetProperty(uint32_t name, int v) {
    if (name == P_Timer) return timer = v, 0;
    if (name == P_Interrupt) return interrupt = v != 0, 0;
    if (name == P_NextMenu) return nextMenu = uint32_t(v), 0;
    return CUIVideoControl::SetProperty(name, v);
}

void CUITimedVideoControl::Update(uint32_t ms) {
    CUIVideoControl::Update(ms);
    elapsed += int(ms);
    // 0x1bd3b8. Consume even on the last frame, and close the menu once.
    const bool skip = !CSettings::Get()->inShell && fsw::coop::TakeCinematicSkip();
    if (skip || (stopAtEnd ? ended : timer <= elapsed)) LoadMenu();
}

bool CUITimedVideoControl::ProcessMessage(const CUIMessage& m) {
    switch (m.msg) {
    case kMsgA:
    case kMsgStart:
        if (interrupt) {
            // 0x1bd470. In online play only the host requests a skip.
            if (CSettings::Get()->inShell || !fsw::coop::Active()) LoadMenu();
            else fsw::coop::SendSkipCinematic();
        }
        return true;
    case 6: case 8: case 10: case 12: case 14: case 16: case 18: case 20: case 22: case 24: case 26:
    case kMsgInit: case kMsgFocus: case kMsgReset:
        return CUIVideoControl::ProcessMessage(m);
    default: return false;
    }
}

void CUITimedVideoControl::LoadMenu() {
    if (!nextMenu) return;
    const uint32_t next = nextMenu;
    if (next == CalcStrCRC("OUTRO_MOVIE_DONE")) {  // 0x1bd578, on completion or skip
        fsw::script::CScript::MovieDone();
        return;
    }
    if (next == CalcStrCRC("ShowBonuses")) ControllerReconnectManager::Get()->SetSupressed(false);  // 0x1bd5e4
    if (next == 0xc42d6833u /*LaunchLoadingOrStartScreen*/) {
        // CCacheManager::IsDone: the port loads everything up front (no background cache), so always done
        MenuManager()->LaunchMenu(CalcStrCRC("StartMenu"), 0, 0, 1);
        return;
    }
    if (next == CalcStrCRC("NewProfileMenu")) {
        extern void LaunchGameMenus();
        LaunchGameMenus();
        return;
    }
    MenuManager()->LaunchMenu(next, 0, 0, 1);
}

// ---- CUISliderControl ----

CUISliderControl::CUISliderControl(uint32_t c) : CUIControl(c) {
    focusSound = CalcStrCRC("menu::poc_selectbeep");
    activatedSound = CalcStrCRC("menu::poc_confirmbeep");
    focused = false;
    legendBits = LegendListToBits(CalcStrCRC("BLR"));
}

int CUISliderControl::SetProperty(uint32_t name, int v) {
    CUIIcon* icon = nullptr;
    switch (name) {
    case P_Image: icon = &image; break;
    case P_HighlightImage: icon = &highlightImage; break;
    case 0x854e3f56u: icon = &cursor; break;           // CursorImage
    case 0x2ec6d30bu: icon = &cursorHighlight; break;  // CursorHighlightImage
    case P_FocusSound: focusSound = uint32_t(v); return 0;
    case P_ActivatedSound: activatedSound = uint32_t(v); return 0;
    case P_RightControl:
    case P_LeftControl: return 0;  // left / right move the slider
    case P_Function: function = uint32_t(v); return 0;
    case 0xc7afee9au: defaultInterval = v; return 0;  // DefaultInterval
    case 0x7871dcbfu: interval = v; return 0;
    case 0xeb1e3c92u: intervals = maxInterval = v; return 0;  // Intervals
    case P_TextHighLightColor: textHighlight = uint32_t(v); return 0;
    case P_TextColor: textColor = uint32_t(v); return 0;
    default: return CUIControl::SetProperty(name, v);
    }
    icon->Load(InvertCRC(uint32_t(v)));
    return 0;
}

int CUISliderControl::SetProperty(uint32_t name, float v) {
    if (name == 0x03c1fca7u) return minValue = v, 0;  // MinValue
    if (name == 0x9c496266u) return maxValue = v, 0;  // MaxValue
    return CUIControl::SetProperty(name, v);
}

void CUISliderControl::WriteData(int value) {
    interval = value;
    if (!dataRef) return;
    if (int* p = DataRegistry()->GetInt(dataRef)) *p = int(minValue + (maxValue - minValue) * (float(value) / float(intervals)));
}

bool CUISliderControl::ProcessMessage(const CUIMessage& m) {
    switch (m.msg) {
    case kMsgLeft:
    case kMsgRight:
        if (m.msg == kMsgLeft ? interval > 0 : interval < maxInterval) {
            interval += m.msg == kMsgLeft ? -1 : 1;
            CallHelperFunction(activatedFunction);
            CUIButton::PlaySound(activatedSound);
        }
        WriteData(interval);
        return true;
    case kMsgA:
        // 0x1baf40 dispatches only these two actions from a slider, without a button cue.
        if (function == Crc("CHANGE_MISSION_DONE") || function == Crc("CONFIRM_REDEPLOY"))
            return CallFunctionalButton(function, nullptr);
        return CUIControl::ProcessMessage(m);
    case kMsgInit:
        if (dataRef) {
            const int* p = DataRegistry()->GetInt(dataRef);
            interval = int((float(p ? *p : 0) - minValue) / (maxValue - minValue) * float(intervals));
            return false;
        }
        WriteData(defaultInterval);
        return true;
    case kMsgFocus:
        CUIButton::PlaySound(focusSound);
        focused = true;
        return true;
    case kMsgUnfocus: focused = false; return true;
    case kMsgReset: WriteData(defaultInterval); return true;
    default: return CUIControl::ProcessMessage(m);
    }
}

void CUISliderControl::Render() {
    if (HiddenOrBlinkOff()) return;
    if (!FontSysGetFont(font).font) return;
    CUIIcon3D& bar = focused ? highlightImage : image;
    bar.SetPos(GetPos());
    bar.width = width, bar.height = height;
    bar.Submit(false, false, false);
    // the cursor: 1/25 of the width, half the height, over the middle 3/4 of the bar
    ui::Vec2 cp = GetPos();
    cp.y += height * 0.25f;
    cp.x += width * 0.125f + width * 0.75f * (float(interval) / float(intervals));
    CUIIcon3D& cur = focused ? cursorHighlight : cursor;
    cur.SetPos(cp);
    cur.width = width / 25.0f, cur.height = height * 0.5f;
    cur.Submit(false, false, false);
}
