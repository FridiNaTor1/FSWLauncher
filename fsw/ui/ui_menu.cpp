#include "platform/xr_menu.h"
// CUIMenu, CUIMenuManagerImplement, CUIInputManagerImp, CUIDataRegister and the control prototypes (see ui_menu.h).
#include "ui/our_art.h"
#include "ui/ui_menu.h"
#include "ui/live_menu.h"
#include "ui/multiplayer.h"
#include "ui/shell.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <string>

#include "game/hud_cmd.h"
#include "game/input_map.h"
#include "game/players.h"
#include "interface/crc.h"
#include "main/level.h"
#include "main/location.h"
#include "main/settings.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "network/session.h"
#include "script/script.h"
#include "sound/sound_engine.h"
#include "ui/ui_kbm.h"
#include "ui/ui_video.h"
#include "utility/zero_file.h"
#include "zero/input.h"

// ---- CUIDataRegister ----

int WriteFlag = 0;

// Use native maps for the live entries. The extra table written by 0x1d1d50
// for static text defaults is unused. GetString (0x1d1d80) reads only live text.
void CUIDataRegister::UIRegisterInt(const char* name, int* value) { m_ints[CalcStrCRC(name)] = value; }
void CUIDataRegister::UIRegisterString(const char* name, char* value) { m_strings[CalcStrCRC(name)] = value; }
int* CUIDataRegister::GetInt(uint32_t crc) const {
    auto it = m_ints.find(crc);
    return it == m_ints.end() ? nullptr : it->second;
}
const char* CUIDataRegister::GetString(uint32_t crc) const {
    auto it = m_strings.find(crc);
    return it == m_strings.end() ? nullptr : it->second;
}
int CUIDataRegister::GetDefault(uint32_t crc) const {
    auto it = m_default.find(crc);
    return it == m_default.end() ? 0 : it->second;  // (the original dereferences null for an unknown name)
}
CUIDataRegister* DataRegistry() {
    static CUIDataRegister r;
    return &r;
}

// ---- CUIControlManager: the prototypes ----

namespace {
std::map<uint32_t, std::unique_ptr<CUIControl>> gPrototypes;

// the classes with a global prototype (CUIControlBase::RegisterGlobalPrototype in each class's static constructor)
// PC template controls store separate image names for each check state.
class CUICheckBox final : public CUIButton {
public:
    explicit CUICheckBox(uint32_t c) : CUIButton(c) {}
    std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<CUICheckBox>(*this); }
    int GetValueInt() const override { return checked; }
    void SetValueInt(int value) override { checked = value != 0; }
    void SetValueBool(bool value) override { checked = value; }
    int SetProperty(uint32_t name, int value) override {
        if (name == CalcLowerCRC("Default") || name == CalcLowerCRC("CheckValue")) {
            SetValueInt(value);
            return 0;
        }
        static const char* keys[] = {"ImageUnchecked", "ImageChecked", "HighlightImageUnchecked",
                                     "HighlightImageChecked", "DisabledImage", "DisableCheckedImage"};
        for (int i = 0; i < 6; ++i) {
            if (name != CalcLowerCRC(keys[i])) continue;
            if (const auto* file = InvertCRC(uint32_t(value))) icons[i].Load(file);
            return 0;
        }
        return CUIButton::SetProperty(name,value);
    }
    bool ProcessMessage(const CUIMessage& message) override {
        if (message.msg == kMsgInit && dataRef) {
            if (auto* value = DataRegistry()->GetInt(dataRef)) SetValueInt(*value);
        }
        if (message.msg == kMsgA && enabled && !pressed) {
            checked = !checked;
            if (dataRef) {
                if (auto* value = DataRegistry()->GetInt(dataRef)) *value = checked;
            }
        }
        return CUIButton::ProcessMessage(message);
    }
    void Render() override {
        if (HiddenOrBlinkOff()) return;
        auto& icon = icons[(!enabled ? 4 : focused ? 2 : 0) + int(checked)];
        icon.SetPos(GetPos());
        icon.width = width;
        icon.height = height;
        icon.Submit(false,false,false);
    }
private:
    bool checked = false;
    CUIIcon3D icons[6];
};

std::unique_ptr<CUIControl> MakeClass(uint32_t cls) {
    const char* n = InvertCRC(cls);
    if (!n) return nullptr;
    const std::string s = n;
    if (cls == CalcLowerCRC("CUICheckBox")) return std::make_unique<CUICheckBox>(cls);
    if (s == "CUIStaticControl") return std::make_unique<CUIStaticControl>(cls);
    if (s == "CUITimedImageControl") return std::make_unique<CUITimedImageControl>(cls);
    if (s == "CUIImageControl") return std::make_unique<CUIImageControl>(cls);
    if (s == "CUIFunctionalButton") return std::make_unique<CUIFunctionalButton>(cls);
    if (s == "CUIMultipleFunctionalButton") return std::make_unique<CUIMultipleFunctionalButton>(cls);
    if (s == "CUILaunchMenuButton") return std::make_unique<CUILaunchMenuButton>(cls);
    if (s == "CUISelectorControl") return std::make_unique<CUISelectorControl>(cls);
    if (s == "CUISliderControl") return std::make_unique<CUISliderControl>(cls);
    // CUIIconListBoxControl (0x1b4b60) inherits the list box handlers.
    if (s == "CUIListBox" || s == "CUIListBoxControl" || s == "CUIIconListBoxControl") return std::make_unique<CUIListBoxControl>(cls);
    if (s == "CUITextEditControl") return std::make_unique<CUITextEditControl>(cls);
    if (s == "CUIVideoControl") return std::make_unique<CUIVideoControl>(cls);
    if (s == "CUITimedVideoControl") return std::make_unique<CUITimedVideoControl>(cls);
    return nullptr;
}
}  // namespace

CUIControl* ObtainPrototype(uint32_t cls) {
    if (!cls) return nullptr;
    auto it = gPrototypes.find(cls);
    if (it != gPrototypes.end()) return it->second.get();
    if (auto p = MakeClass(cls)) {
        CUIControl* r = p.get();
        gPrototypes[cls] = std::move(p);
        return r;
    }
    // a derived prototype: "<name>.csv" names its base class on the line after $Begin
    const char* n = InvertCRC(cls);
    if (!n) return nullptr;
    char path[0x110];
    std::snprintf(path, sizeof path, "%s.csv", n);
    ZeroFile f(path, "rt");
    if (!f.IsOpen()) return nullptr;
    char line[0x400];
    while (f.Gets(line, sizeof line))
        if (!std::strncmp(line, "$Begin", 6)) {
            if (!f.Gets(line, sizeof line)) return nullptr;
            if (char* c = std::strchr(line, ',')) *c = 0;
            CUIControl* base = ObtainPrototype(CalcStrCRC(line));
            if (!base) return nullptr;
            auto clone = base->Clone();
            clone->crc = cls;
            CUIControl* r = clone.get();
            gPrototypes[cls] = std::move(clone);
            return r;
        }
    return nullptr;
}

void ResetPrototypes() { gPrototypes.clear(); }

// ---- CUIMenu ----

namespace {
// ControlTemplate.csv's header, replayed into every menu (DAT_007241e0 / 0x724230, at most 10)
struct TemplateProperty { uint32_t name; CVariant value; };
std::vector<TemplateProperty> gTemplateHeader;
bool gRecordingTemplate = false;  // gp-0x7690
bool gNeedTemplate = true;        // gp-0x767c
bool gSuppressMenuUpdate = false; // gp-0x77d7 (CUIMenu::Update skips the UpdateFunction while set)

bool GetFloat(const CVariant& v, float* out) {
    if (v.type != CVariant::kFloat) return false;
    *out = v.f;
    return true;
}
bool GetCRC(const CVariant& v, uint32_t* out) {
    if (v.type != CVariant::kCRC && v.type != CVariant::kInt && v.type != CVariant::kColor) return false;
    *out = uint32_t(v.i);
    return true;
}
bool GetInt(const CVariant& v, int* out) {
    if (v.type != CVariant::kInt && v.type != CVariant::kCRC) return false;
    *out = v.i;
    return true;
}

uint8_t LegendBits(uint32_t crc) {
    const char* s = InvertCRC(crc);
    uint8_t r = 0;
    for (; s && *s; ++s) switch (*s | 0x20) {
        case 'a': r |= 1; break;
        case 'b': r |= 2; break;
        case 'x': r |= 4; break;
        case 'y': r |= 8; break;
        case 'l': r |= 0x10; break;
        case 'r': r |= 0x20; break;
        }
    return r;
}

}  // namespace

CUIMenu::CUIMenu(uint32_t crc) : m_crc(crc) {
    legendText[0] = CalcStrID("menu.globals.Select");
    legendText[1] = CalcStrID("menu.globals.Back");
    legendText[2] = CalcStrID("menu.globals.Delete");
    legendText[3] = CalcStrID("menu.globals.Friends");
    legendText[4] = CalcStrID("menu.globals.Blank");
    legendText[5] = CalcStrID("menu.globals.Change");
    const float w = ui::ConvertWidth(0.05f), h = ui::ConvertHeight(0.0667f);
    for (int i = 0; i < 6; ++i) {
        legendIcon[i].SetPos(ui::Convert(legend[i].x, legend[i].y));
        legendIcon[i].width = w, legendIcon[i].height = h;
    }
    for (const TemplateProperty& t : gTemplateHeader) SetProperty(t.name, t.value);
}

int CUIMenu::SetProperty(uint32_t name, const CVariant& v) {
    if (gRecordingTemplate && gTemplateHeader.size() < 10) gTemplateHeader.push_back({name, v});
    float f = 0;
    uint32_t c = 0;
    auto bitmapSize = [&] {
        bitmap.width = ui::ConvertWidth(bitmapW);
        bitmap.height = ui::ConvertHeight(bitmapH);
    };
    switch (name) {
    case 0x59d598fcu:  // alpha
        if (!GetFloat(v, &f)) return -5;
        alpha = f;
        return 0;
    case 0x239b3316u:  // top
        if (!GetFloat(v, &f)) return -5;
        bitmapTop = f;
        bitmap.SetPos(ui::Convert(bitmapLeft, bitmapTop));
        return 0;
    case 0xba190163u:  // Left
        if (!GetFloat(v, &f)) return -5;
        bitmapLeft = f;
        bitmap.SetPos(ui::Convert(bitmapLeft, bitmapTop));
        return 0;
    case 0x2f6d7f50u:  // width
        if (!GetFloat(v, &f)) return -5;
        bitmapW = f;
        bitmapSize();
        return 0;
    case 0x86010476u:  // Height: stored over the width as the original does (+0x8f8)
        if (!GetFloat(v, &f)) return -5;
        bitmapW = f;
        bitmapSize();
        return 0;
    case 0x0178cfc7u:  // ClearGlobalButtonLegend
        if (GetCRC(v, &c)) legendOn &= uint8_t(~LegendBits(c));
        return 0;
    case 0xda2d25c4u:  // GlobalButtonLegend
        if (GetCRC(v, &c)) legendOn |= LegendBits(c);
        return 0;
    case 0xc0c8a117u:  // GlobalButtonLegendOff
        if (GetCRC(v, &c)) legendOff |= LegendBits(c);
        return 0;
    case 0x0146fa58u: GetFloat(v, &legend[0].y); return 0;  // LegendYPosA
    case 0x484b9dd5u: GetFloat(v, &legend[0].x); return 0;  // LegendXPosA
    case 0x4508bb0cu: GetFloat(v, &legend[1].x); return 0;  // LegendXPosB
    case 0x0c05dc81u: GetFloat(v, &legend[1].y); return 0;  // LegendYPosB
    case 0x2693b6aau: GetFloat(v, &legend[2].x); return 0;  // LegendXPosX
    case 0x6f9ed127u: GetFloat(v, &legend[2].y); return 0;  // LegendYPosX
    case 0x2252ab1du: GetFloat(v, &legend[3].x); return 0;  // LegendXPosY
    case 0x6b5fcc90u: GetFloat(v, &legend[3].y); return 0;  // LegendYPosY
    case 0x79861b06u: GetFloat(v, &legend[4].x); return 0;
    case 0x308b7c8bu: GetFloat(v, &legend[4].y); return 0;
    case 0x0919607cu: GetFloat(v, &legend[5].x); return 0;
    case 0x401407f1u: GetFloat(v, &legend[5].y); return 0;
    case 0x519413deu: GetCRC(v, &legendText[0]); return 0;  // LegendTextA
    case 0x5cd73507u: GetCRC(v, &legendText[1]); return 0;  // LegendTextB
    case 0x3f4c38a1u: GetCRC(v, &legendText[2]); return 0;  // LegendTextX
    case 0x3b8d2516u: GetCRC(v, &legendText[3]); return 0;  // LegendTextY
    case 0x6059950du: GetCRC(v, &legendText[4]); return 0;
    case 0x10c6ee77u: GetCRC(v, &legendText[5]); return 0;
    case 0x019042dau: GetCRC(v, &timeOutFunction); return 0;  // TimeOutFunction
    case 0xdce22952u: GetFloat(v, &timeOutTime); return 0;    // TimeOutTime
    case 0x093bafb0u: GetCRC(v, &backMenu); return 0;         // BackMenu
    case 0xc20b0d25u: GetCRC(v, &defaultControl); return 0;   // DefaultControl
    case 0xc488758bu: GetCRC(v, &backFunction); return 0;     // BackFunction
    case 0xc2d8352du: GetCRC(v, &startFunction); return 0;    // StartFunction
    case 0x9b41761fu: GetCRC(v, &updateFunction); return 0;   // UpdateFunction
    case 0xfbabb7e0u: GetCRC(v, &renderFunction); return 0;
    case 0xe7070c09u: return 0;  // scale (CUIObjectMatrix: the menu's 3D scale, 1 in every menu the port shows)
    case 0x8d045934u: {          // BackBufferState
        int i = 0;
        if (!GetInt(v, &i) || unsigned(i - 1) > 2) return -5;
        blockingType = i;
        return 0;
    }
    case 0xe04b5bbcu: {  // Bitmap
        if (v.type != CVariant::kString && v.type != CVariant::kCRC) return -5;
        bitmap.Load(v.s.c_str());
        bitmap.SetPos(ui::Convert(bitmapLeft, bitmapTop));
        bitmapSize();
        return 0;
    }
    default: return 2;
    }
}

int CUIMenu::SetPropertyFromCSVString(const char* line) {
    char buf[0x400];
    std::snprintf(buf, sizeof buf, "%s", line);
    char* p = buf;
    while (*p == ',') ++p;
    if (!*p) return 3;
    char* e = std::strchr(p, ',');
    if (!e || !e[1]) return 3;
    *e = 0;
    CVariant v;
    if (v.ReadFromCSVString(e + 1) != 0) return -3;
    return SetProperty(CalcStrCRC(p), v);
}

bool CUIMenu::ReadCSVFile(const char* name) {
    if (gNeedTemplate) {
        gRecordingTemplate = true;
        gNeedTemplate = false;
        ReadCSVFile("ControlTemplate.csv");
        controls.clear();  // (the prototypes keep the template's controls)
        m_focus = nullptr;
        gRecordingTemplate = false;
    }
    ZeroFile f(name, "rt");
    if (!f.IsOpen()) {
        MMI::BootLog("CUIMenu::ReadCSVFile: no %s", name);
        return false;
    }
    char line[0x400];
    auto gets = [&] { return f.Gets(line, sizeof line) != nullptr; };
    for (;;) {
        if (!gets()) return false;
        if (!std::strncmp(line, "$Begin", 6)) break;
    }
    // ReadFileHeader
    for (;;) {
        if (!gets()) return false;
        if (!std::strncmp(line, "BEGIN_HEADER", 12)) break;
    }
    for (;;) {
        if (!gets()) return false;
        if (!std::strncmp(line, "END_HEADER", 10)) break;
        if (SetPropertyFromCSVString(line) < 0) return false;
    }
    static const uint32_t kNoData = CalcStrCRC("NoData");
    while (gets()) {
        if (!std::strncmp(line, "BEGIN_CONTROL", 13)) {
            // ReadControlData: ",Name,DataRef"
            if (!gets()) break;
            char* name = std::strtok(line, ",");
            if (!name || !*name) break;
            const uint32_t ctrlName = CalcStrCRC(name);
            if (!ctrlName) break;
            char* ref = std::strtok(nullptr, ",");
            if (!ref || !*ref) break;
            uint32_t dataRef = CalcStrCRC(ref);
            if (dataRef == kNoData) dataRef = 0;
            // ReadButtonControl: ",BEGIN_BUTTON,Class"
            const long start = f.Tell();
            if (!gets()) break;
            char* tok = std::strtok(line, ",");
            if (!tok || !*tok) break;
            if (std::strncmp(tok, "BEGIN_BUTTON", 12) != 0) {
                f.SeekCur(start - f.Tell());
                break;
            }
            char* cls = std::strtok(nullptr, ",");
            if (!cls || !*cls) break;
            const uint32_t classCRC = CalcStrCRC(cls);
            CUIControl* c = nullptr;
            std::unique_ptr<CUIControl> owned;
            if (gRecordingTemplate) {
                c = ObtainPrototype(classCRC);  // the template sets the prototype's own properties
            } else if (CUIControl* proto = ObtainPrototype(classCRC)) {
                owned = proto->Clone();         // CUIControlBase::Create
                c = owned.get();
            }
            if (!c) {
                MMI::BootLog("CUIMenu::ReadCSVFile(%s): no control class %s", name, cls);
                break;
            }
            c->menu = this;
            c->crc = ctrlName;
            c->dataRef = dataRef;
            controls.emplace_back(ctrlName, std::move(owned));
            if (gRecordingTemplate) controls.back().second.reset();
            // ReadProperties up to END_BUTTON
            bool ok = false;
            while (gets()) {
                char* s = line;
                while (*s == ',') ++s;
                if (!std::strncmp(s, "END_BUTTON", 10)) {
                    ok = true;
                    break;
                }
                if (c->SetPropertyCSV(s) < 0) break;
            }
            if (!ok) break;
            if (!gRecordingTemplate && ctrlName == CalcStrCRC("GAMESPYLOGO") && dynamic_cast<CUIImageControl*>(c)) {
                auto logo = ui::ServiceLogo();
                static_cast<CUIControl&>(*logo) = *c;
                // The old bitmap includes transparent padding beneath the
                // button legend. Keep the replacement inside the visible slot.
                const float legendLeft = ui::ConvertWidth(legend[0].x);
                if (logo->pos.x < legendLeft && logo->pos.y + logo->height > ui::ConvertHeight(legend[0].y))
                    logo->width = std::min(logo->width, legendLeft - logo->pos.x);
                controls.back().second = std::move(logo);
            }
            continue;
        }
        if (!std::strncmp(line, "$End", 4)) {
            if (!gRecordingTemplate) ApplyShellLayout();
            const CUIMessage init{2, kMsgInit, 0};
            CUIControl* last = nullptr;
            for (auto& [n, c] : controls)
                if (c) {
                    c->ProcessMessage(init);
                    last = c.get();
                }
            CUIControl* focus = last;  // (the loop's last control when there is no DefaultControl)
            if (defaultControl) focus = FindControl(defaultControl);
            if (!focus && !controls.empty()) focus = controls.front().second.get();
            if (focus) SetFocusControl(focus);
            return true;
        }
    }
    return false;
}

CUIControl* CUIMenu::FindControl(uint32_t crc) const {
    for (const auto& [n, c] : controls)
        if (n == crc) return c.get();
    return nullptr;
}

// PC MainMenu links ExtraContent -> Exit -> Play. Keep the PAL column
// and derive the extra row from its spacing, leaving room for ProfileText.
void CUIMenu::AddQuitButton() {
    auto* last = dynamic_cast<CUIFunctionalButton*>(FindControl(CalcStrCRC("ExtraContentButton")));
    auto* first = FindControl(CalcStrCRC("PlayButton"));
    auto* previous = last ? FindControl(last->upControl) : nullptr;
    if (!first || !previous) return;
    if (FindControl(CalcStrCRC("ExitButton"))) return;
    auto quit = std::make_unique<CUIFunctionalButton>(*last);
    quit->crc = CalcStrCRC("ExitButton");
    quit->caption = u"Quit";
    quit->function = CalcStrCRC("EXIT_GAME");
    quit->upControl = last->crc;
    quit->downControl = first->crc;
    first->upControl = last->downControl = quit->crc;
    quit->focused = quit->pressed = false;
    quit->yPos += last->yPos - previous->yPos;
    quit->SetPos(quit->xPos, quit->yPos);
    if (auto* profile = FindControl(CalcStrCRC("ProfileText"))) {
        profile->yPos = std::max(profile->yPos, quit->yPos + (last->yPos - previous->yPos));
        profile->SetPos(profile->xPos, profile->yPos);
    }
    controls.emplace_back(quit->crc, std::move(quit));
}

bool CUIMenu::ShowsBack() const {
    return (backMenu || backFunction) && m_crc != CalcStrCRC("MessageBoxMenu") &&
           m_crc != CalcStrCRC("MainMenu") && !FindControl(CalcStrCRC("BackButton")) && !FindControl(CalcStrCRC("Back"));
}

bool CUIMenu::HitBack(ui::Vec2 point) const {
    if (!ShowsBack()) return false;
    float x, y, w, h;
    return LegendRect(1, &x, &y, &w, &h) && point.x >= x && point.x < x + w && point.y >= y && point.y < y + h;
}

bool CUIMenu::LegendShown(int i) const {
    if (i == 1 && ShowsBack()) return true;
    if (legendOff & (1 << i)) return false;
    if (legendOn & (1 << i)) return true;
    const CUIControl* fc = m_focus;
    if (!fc || !fc->enabled || fc->HiddenOrBlinkOff()) return false;
    return (fc->ButtonLegendBits() & (1u << i)) != 0;
}

uint32_t CUIMenu::LegendLabel(int i) const { return i < 4 ? legendText[i] : shoulderText[i - 4]; }

namespace {
// QoL (touch, keyboard / mouse): the legend entries as buttons, in the original legend's two columns (A / X / L1 left,
// B / Y / R1 right), rows from the bottom (A / B, then X / Y, then L1 / R1; empty rows close up), bigger than the
// glyph rows
constexpr float kTouchRowH = 0.056f, kTouchRowGap = 0.008f;
}  // namespace

bool CUIMenu::LegendRect(int i, float* x, float* y, float* w, float* h) const {
    if (hidden || i < 0 || i >= 6) return false;
    const bool shown = i < 4 ? LegendShown(i) : shoulderText[i - 4] != 0;
    if (!shown) return false;
    if (ui::kbm::ButtonLegend()) {
        // which rows have an entry: the row of i counts the shown rows below it
        auto rowShown = [&](int r) {
            if (r == 2) return shoulderText[0] != 0 || shoulderText[1] != 0;
            return LegendShown(2 * r) || LegendShown(2 * r + 1);
        };
        const int row = i < 4 ? i / 2 : 2;
        int below = 0;
        for (int r = 0; r < row; ++r) below += rowShown(r) ? 1 : 0;
        const float bottom = std::min(0.95f, std::max(legend[0].y, legend[1].y) + 0.08f);
        // two columns side by side about the menu's centre, starting no further left than the glyph column (the
        // online menus' WarriorSpy logo ends there); some menus put the B glyph near the frame's edge (the pause menu)
        const float colW = std::clamp(0.5f - legend[0].x - 0.0075f, 0.22f, 0.34f);
        const float left = 0.5f - 0.0075f - colW, right = 0.5f + 0.0075f;
        const bool rightColumn = i < 4 ? (i & 1) != 0 : i == 5;
        *x = ui::ConvertWidth(rightColumn ? right : left);
        *y = ui::ConvertHeight(bottom - float(below + 1) * kTouchRowH - float(below) * kTouchRowGap);
        *w = ui::ConvertWidth(colW);
        *h = ui::ConvertHeight(kTouchRowH);
        // a long label in the left column with nothing beside it takes room from the empty right one
        const int partner = i < 4 ? (i ^ 1) : (i == 4 ? 5 : 4);
        const bool partnerShown = partner < 4 ? LegendShown(partner) : shoulderText[partner - 4] != 0;
        if (!rightColumn && !partnerShown) {
            const auto font = FontSysGetFont(CalcStrCRC("OCRAEXT14"));
            const auto* label = ui::ShellString(LegendLabel(i));
            if (font.font && label) {
                const float want = ui::ConvertPixelWidth(float(ui::TextWidth(*font.font, label))) / 0.72f;
                *w = std::clamp(want, *w, ui::ConvertWidth(right - left + colW));
            }
        }
        return true;
    }
    const Legend at = i < 4 ? legend[i] : Legend{legend[i - 2].x, legend[i - 2].y - (legend[0].y - legend[2].y)};
    const auto p = ui::Convert(at.x, at.y);
    const auto font = FontSysGetFont(CalcStrCRC("OCRAEXT14"));
    const auto* label = ui::ShellString(LegendLabel(i));
    *x = p.x, *y = p.y;
    *w = ui::ConvertWidth(0.06f) + (font.font && label ? ui::ConvertPixelWidth(ui::TextWidth(*font.font, label)) : 0);
    *h = legendIcon[i < 4 ? i : 0].height;
    return true;
}

int CUIMenu::LegendAt(ui::Vec2 point) const {
    for (int i = 0; i < 6; ++i) {
        float x, y, w, h;
        if (LegendRect(i, &x, &y, &w, &h) && point.x >= x && point.x < x + w && point.y >= y && point.y < y + h) return i;
    }
    return -1;
}

void CUIMenu::RenderButtonLegend() {
    static CUIIcon3D art, focusArt;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        art.Load("SHELL_Launch_Button.tga");
        focusArt.Load("SHELL_Launch_Button_Selected.tga");
    }
    const FontRef font = FontSysGetFont(CalcStrCRC("OCRAEXT14"));
    const bool keyboard = !ui::kbm::TouchMenus() && !fsw::stereo::enabled;
    const float px = ui::ConvertPixelWidth(1), py = ui::ConvertPixelHeight(1);
    for (int i = 0; i < 6; ++i) {
        float x, y, w, h;
        if (!LegendRect(i, &x, &y, &w, &h)) continue;
        // touch: pressed = the shell's focused button art. The mouse: over it = that art (as the menu's focused
        // buttons), pressed = that art darker with the label a pixel lower.
        const ui::kbm::LegendLook look = ui::kbm::LegendButtonLook(this, i);
        const bool lit = look != ui::kbm::LegendLook::Plain;
        const bool sunk = keyboard && look == ui::kbm::LegendLook::Pressed;
        CUIIcon3D& ic = lit && focusArt.HasImage() ? focusArt : art;
        if (ic.HasImage()) {
            ic.colour = sunk ? 0xff8c8c8cu : 0xffffffffu;
            ic.SetPos({x, y});
            ic.width = w, ic.height = h;
            ic.Submit(false, false, false);
        }
        // the keyboard: the key's small keycap at the button's left end; the label centred in the rest
        float left = x, room = w;
        fsw::render::Material2D mat;
        float uv[4];
        if (keyboard) for (int cell : {ui::kbm::LegendKeycap(i), ui::kbm::LegendMouseKeycap(i)}) {
            if (cell < 0 || !ui::kbm::KeycapMaterial(cell, &mat, uv)) continue;
            // square on the screen, inside the button's rim, in the label's colour
            const float capH = h * 0.62f, capW = capH / py * px;
            const float cx = left + (left == x ? h * 0.4f : px), cy = y + (h - capH) * 0.5f + (sunk ? py : 0.f);
            const ui::QuadCorner q[4] = {{cx, cy, uv[0], uv[1]}, {cx, cy + capH, uv[0], uv[3]},
                                         {cx + capW, cy + capH, uv[2], uv[3]}, {cx + capW, cy, uv[2], uv[1]}};
            ui::DrawQuad(&mat, q, lit ? 0xffffffffu : 0xffe0e0c0u);
            left = cx + capW;
            room = x + w - left - h * 0.4f;
        }
        const char16_t* s = ui::ShellString(LegendLabel(i));
        if (!font.font || !s) continue;
        std::u16string controller;
        if (fsw::stereo::enabled && !fsw::xr::handMenu) {
            controller=std::u16string(ui::kbm::VrLegend(i))+u"   "+s;
            s=controller.c_str();
        }
        size_t n = 0;
        while (s[n]) ++n;
        // centred; a label wider than the button is drawn narrower
        const float textW = px * float(ui::TextWidth(*font.font, s));
        // (the keyboard's room already leaves the rim and the keycap out)
        const float fit = room * (keyboard ? 0.9f : 0.72f);
        const float scale = textW > fit ? fit / textW : 1.0f;
        const float tx = left + (room - textW * scale) * 0.5f;
        const float ty = y + (h - py * float(font.font->headerByte(5))) * 0.5f + (sunk ? py : 0.f);
        ui::DrawText(font, px * scale, py, px + px, tx, ty, s, n, lit ? 0xffffffffu : 0xffe0e0c0u);
    }
}

void CUIMenu::SetFocusControl(CUIControl* c) {
    if (m_focus) m_focus->ProcessMessage({2, kMsgUnfocus, 0});
    m_focus = c;
    if (m_focus) m_focus->ProcessMessage({2, kMsgFocus, 0});
}

bool CUIMenu::IsBlocking() const {
    switch (blockingType) {
    case 2: return false;
    case 3: {
        if (bitmapLeft >= 0.001f || bitmapTop >= 0.001f) return false;
        if (std::clamp(bitmapLeft + bitmapW, 0.0f, 1.0f) < 1.0f) return false;
        if (std::clamp(bitmapTop + bitmapH, 0.0f, 1.0f) < 1.0f) return false;
        return std::clamp(alpha, 0.0f, 1.0f) >= 1.0f;
    }
    default: return true;
    }
}

void CUIMenu::CallHelperFunction(uint32_t crc) {
    if (!CallMenuHelper(crc)) MMI::BootLog("CUIMenu::CallHelperFunction: 0x%08x (%s) not handled", crc, InvertCRC(crc) ? InvertCRC(crc) : "?");
}

bool CUIMenu::ProcessMessage(const CUIMessage& m) {
    static const uint32_t kPauseMenu = CalcStrCRC("PauseMenu");
    if (MenuManager()->GetCurrentMenuCRC() == kPauseMenu && m.msg == kMsgStart) {
        if (!startFunction) return false;
        CallHelperFunction(startFunction);
        return true;
    }
    if (m.cls == 1) {
        // (CVideoManager's state 1, a full-screen movie playing, never holds here: PlayMovie blocks)
        if (m.msg == kMsgBack || m.msg == kMsgBack2) {
            if (backFunction) {
                CSoundEngine::Get()->Play(0xce585e44u /*Menu::hud_select*/, -1.0f, true);
                CallHelperFunction(backFunction);
                return true;
            }
            for (auto& [n, c] : controls)
                if (c) c->CancelSelection();
            if (!backMenu) return false;
            MenuManager()->GoBackAMenu(true);
            return true;
        }
        if (startFunction && m.msg == kMsgStart) {
            CallHelperFunction(startFunction);
            return true;
        }
        if (m.msg == kMsgX && updateFunction == CalcStrCRC("UPDATE_OPTIONS_MENU")) {
            CallHelperFunction(CalcStrCRC("APPLY_OPTIONS_MENU"));
            return true;
        }
        if (!m_focus) return false;
        m_focus->ProcessMessage({m.cls, m.msg, 0});
        return true;
    }
    if (m.cls == 8) {
        const CUIMessage b{8, m.msg, 0};
        for (size_t i = 0; i < controls.size(); ++i)
            if (CUIControl* c = controls[i].second.get()) c->ProcessMessage(b);
        return false;
    }
    if (m.msg != kMsgSetFocus) return false;
    if (CUIControl* c = FindControl(m.param)) SetFocusControl(c);
    return true;
}

void CUIMenu::Update(uint32_t ms) {
    timeOutTimer += float(ms) * 0.001f;
    if (timeOutTime != 0.0f && timeOutTimer > timeOutTime) {
        CallHelperFunction(timeOutFunction);
        timeOutTimer = 0;
    }
    for (size_t i = 0; i < controls.size(); ++i)
        if (CUIControl* c = controls[i].second.get()) {
            c->Resume();
            c->Update(ms);
        }
    if (updateFunction && !gSuppressMenuUpdate) {
        gSuppressMenuUpdate = true;
        CallHelperFunction(updateFunction);
        gSuppressMenuUpdate = false;
    }
    ui::live::UpdateIndicator(float(ms) * .001f);  // 0x1e2590
}

namespace {
bool IsSurface(const std::string& name, const char* want) {
    std::string n;
    for (char ch : name) n.push_back(char(std::toupper(uint8_t(ch))));
    const std::string w = want;
    return n == w || n == w + ".TGA";
}
bool IsShellBackground(const std::string& name) { return IsSurface(name, "SHELL_BACKGROUND"); }
}  // namespace

static bool FillsFrame(const CUIImageControl& image) {
    float l, t, r, b;
    image.icon.Rect(&l, &t, &r, &b);
    return l <= 0.5f && t <= 0.5f && r >= ui::kScreenW - 0.5f && b >= ui::kScreenH - 0.5f;
}
bool IsPopupOverlayImage(const CUIImageControl& image) {
    return IsSurface(image.icon.name, "SHELL_POPUP_BG") && image.icon.HasImage() && FillsFrame(image);
}
bool IsWideBackdrop(const CUIImageControl& image) {
    return ui::HasWidePicture(image.icon.Surface(), image.icon.name.c_str()) && FillsFrame(image);
}

namespace {

// Port (owner 2026-12-17, in missions too): the message window (SHELL_popup_msg_bg between two
// SHELL_popup_msg_border strips across the whole 4:3 frame) has borders only above and below; on a wide output its open ends show. Its
// sides get the same strip turned a quarter: the top strip's texture, colour and thickness (the same output pixels
// across), outer edge outwards, between the top strip's lower edge and the bottom strip's upper edge.
void DrawWindowSides(const std::vector<std::pair<uint32_t, std::unique_ptr<CUIControl>>>& controls) {
    const CUIImageControl* top = nullptr;
    const CUIImageControl* bottom = nullptr;
    float topRect[4] = {}, bottomRect[4] = {};
    for (const auto& [crc, c] : controls) {
        const auto* image = dynamic_cast<const CUIImageControl*>(c.get());
        if (!image || image->HiddenOrBlinkOff() || !image->icon.HasImage() ||
            !IsSurface(image->icon.name, "SHELL_POPUP_MSG_BORDER"))
            continue;
        float r[4];
        image->icon.Rect(&r[0], &r[1], &r[2], &r[3]);
        if (r[0] > 0.5f || r[2] < ui::kScreenW - 0.5f) continue;  // only a strip across the whole frame
        if (!top || r[1] < topRect[1]) top = image, std::copy(r, r + 4, topRect);
        if (!bottom || r[1] > bottomRect[1]) bottom = image, std::copy(r, r + 4, bottomRect);
    }
    if (!top || top == bottom || bottomRect[1] <= topRect[3]) return;
    const XBSurfaceRef* surface = top->icon.Surface();
    // the strip's height in frame rows -> the same output pixels in frame columns (frame pixels are 640 / 448 for
    // 4:3, not square: scaleX / scaleY = (448 * 4 / 3) / 640 on any output)
    const float rows = ui::ProjectUi(0, topRect[3]).y - ui::ProjectUi(0, topRect[1]).y;
    const float columns = rows * fsw::render::kFrameWidth / (fsw::render::kFrameHeight * 4.0f / 3.0f);
    // the strip reaches past the frame's sides (the UI camera's plane is wider than the frame); its visible ends are
    // the frame's edges, so the sides go just inside them
    const float fl = std::max(ui::ProjectUi(topRect[0], 0).x, 0.0f);
    const float fr = std::min(ui::ProjectUi(topRect[2], 0).x, fsw::render::kFrameWidth);
    // One frame column past the edge (clipped there, v clamped to the outer row): the frame's pixel centres sit at
    // integer coordinates, so a quad starting exactly at the edge leaves the outermost output column uncovered.
    const float l0 = ui::UnprojectUi(fl - 1.0f, 0).x, l1 = ui::UnprojectUi(fl + columns, 0).x;
    const float r0 = ui::UnprojectUi(fr - columns, 0).x, r1 = ui::UnprojectUi(fr + 1.0f, 0).x;
    const float y0 = topRect[3], y1 = bottomRect[1], over = -1.0f / columns;
    // v across the strip (0 at the outer edge, as the top strip), u along it
    const ui::QuadCorner left[4] = {{l0, y0, 0, over}, {l0, y1, 1, over}, {l1, y1, 1, 1}, {l1, y0, 0, 1}};
    const ui::QuadCorner right[4] = {{r0, y0, 0, 1}, {r0, y1, 1, 1}, {r1, y1, 1, over}, {r1, y0, 0, over}};
    ui::DrawQuad(&surface->material, left, top->icon.colour);
    ui::DrawQuad(&surface->material, right, top->icon.colour);
}
}  // namespace

void CUIMenu::Render() {
    if (hidden) return;
    CUIIcon::_bHDTVCorrectAR = false;
    const bool current = MenuManager()->GetCurrMenu() == this;
    const uint32_t bgColour = uint32_t(int(alpha * 255.0f) & 0xff) << 24 | 0x00ffffffu;
    // 0x1e25c0: the bitmap (or the paused snapshot) is drawn only when no script movie plays, not in a network game
    // outside the shell, and when CVideoManager does not hold exactly one decoder: a menu that only shows its
    // full-screen movie (the THQ / Pandemic / MMI logos) draws no bitmap, so no menu zoom runs between the movies.
    const bool background = !fsw::script::CScript::IsMoviePlaying() &&
                            (!fsw::coop::Active() || CSettings::Get()->inShell) && VideoDecoderCount() != 1;
    // Port (owner 2026-12-16): the shell's background art (SHELL_BACKGROUND, PS2 / Xbox / PC alike) stretches to
    // the output's width when the menu shows it over the whole frame; every other bitmap and control stays 4:3.
    bitmap.fillOutput = bitmapLeft < 0.001f && bitmapTop < 0.001f && bitmapLeft + bitmapW >= 1.0f &&
                        bitmapTop + bitmapH >= 1.0f && IsShellBackground(bitmap.name);
    if (!background) {
    } else if (g_PauseBackground == 0) {
        // (CScript::RenderFade(0x5f) / RenderBorders: the lesson scripts' fades, the script task)
        bitmap.colour = bgColour;
        bitmap.Submit(true, true, current);
    } else if (fsw::render::DisplayList* list = ui::DrawList()) {
        // XBVideo::DrawSnapshot(0x5f, 0x5f, 0x5f, 0x80): the frame under the menu, modulated by 0x5f / 0x80. The port
        // redraws the paused scene under the menus (mission_handler.cpp Render), so the same picture is that scene times
        // 95 / 128: black blended over it (Cs*As + Cd*(1-As)) with As = 33 / 128. The snapshot covers the whole output,
        // so the quad is drawn wide (full-width scissor). (The snapshot's lower resolution softens it on the PS2: not
        // reproduced.)
        fsw::render::DrawState st = fsw::render::Display::defaults();
        st.blend = {true, fsw::render::BlendFactor::SrcAlpha, fsw::render::BlendFactor::OneMinusSrcAlpha,
                    fsw::render::BlendOp::Add, 0.0f, true};
        st.wide = true;
        const float x0 = -4.0f * fsw::render::kFrameWidth, x1 = 5.0f * fsw::render::kFrameWidth;
        const float y0 = 0.0f, y1 = fsw::render::kFrameHeight;
        fsw::render::Vertex v[6];
        const float xy[6][2] = {{x0, y0}, {x0, y1}, {x1, y1}, {x0, y0}, {x1, y1}, {x1, y0}};
        for (int i = 0; i < 6; ++i) {
            v[i].x = xy[i][0], v[i].y = xy[i][1];
            v[i].r = v[i].g = v[i].b = 0;
            v[i].a = 33;
        }
        list->add(st, fsw::render::PrimType::Triangles, v, 6);
    }
    for (size_t i = 0; i < controls.size(); ++i) {
        CUIControl* c = controls[i].second.get();
        if (!c) continue;
        c->Render();
        if (!current || !c->ShouldBlink()) continue;
        // the focus blink: the control again, additive, its colours scaled by sin(clock / 100) * 0.2 + 0.2
        const float f = std::sin(float(ui::SysClock()) * 0.01f) * 0.2f + 0.2f;
        const uint32_t t = ui::Tint();
        auto ch = [&](int sh, float k) { return uint32_t(int(float((t >> sh) & 0xff) * f * k) & 0xff) << sh; };
        ui::SetTint(ch(24, 1.0f) | ch(16, 1.5f) | ch(8, 1.5f) | ch(0, 1.5f));
        ui::SetAdditivePass(true);
        c->Render();
        ui::SetAdditivePass(false);
        ui::SetTint(t);
    }
    DrawWindowSides(controls);
    if (current) {
        const FontRef font = FontSysGetFont(CalcStrCRC("OCRAEXT14"));
        // QoL (touch, keyboard / mouse): buttons instead of the pad's prompts
        if (ui::kbm::ButtonLegend()) RenderButtonLegend();
        else if (!font.font) return;
        const float px = ui::ConvertPixelWidth(1), py = ui::ConvertPixelHeight(1);
        for (int i = 0; i < 4 && !ui::kbm::ButtonLegend(); ++i) {
            if (!LegendShown(i)) continue;
            legendIcon[i].SetPos(ui::Convert(legend[i].x, legend[i].y));
            ui::kbm::DrawLegendKey(i, legendIcon[i].Pos(), legendIcon[i].width, legendIcon[i].height,
                                   legendIcon[i].colour);
            const ui::Vec2 tp = ui::Convert(legend[i].x + 0.06f, legend[i].y + 0.015f);
            const char16_t* s = ui::ShellString(legendText[i]);
            if (!s) continue;
            size_t n = 0;
            while (s[n]) ++n;
            ui::DrawText(font, px, py, px + px, tp.x, tp.y, s, n, 0xffffffffu);
        }
        for (int i = 0; i < 2 && !ui::kbm::ButtonLegend(); ++i) {
            if (!shoulderText[i]) continue;
            // one row above X / Y, in their columns (the menu's CSV may move them)
            const Legend at{legend[2 + i].x, legend[2 + i].y - (legend[0].y - legend[2].y)};
            const ui::Vec2 ip = ui::Convert(at.x, at.y);
            ui::kbm::DrawShoulderKey(i == 1, ip, legendIcon[0].width, legendIcon[0].height, legendIcon[0].colour);
            const ui::Vec2 tp = ui::Convert(at.x + 0.06f, at.y + 0.015f);
            const char16_t* s = ui::ShellString(shoulderText[i]);
            if (!s) continue;
            size_t n = 0;
            while (s[n]) ++n;
            ui::DrawText(font, px, py, px + px, tp.x, tp.y, s, n, 0xffffffffu);
        }
    }
    if (renderFunction) {
        CallHelperFunction(renderFunction);
        CUIIcon::_bHDTVCorrectAR = false;
    }
    if (!background) return;
    bitmap.colour = bgColour;
    bitmap.Submit(true, false, current);
}

void CUIMenu::FreeAllVideoControls() {
    FreeVideoStreams();  // CVideoManager::RemoveAll
    for (auto& [n, c] : controls)
        if (c) c->FreeControl();
}

// ---- CUIMenuManagerImplement ----

CUIMenuManager* MenuManager() {
    // Native menu textures must outlive controls awaiting release at shutdown.
    [[maybe_unused]] static auto& textures = fsw::render::Textures();
    static CUIMenuManager m;
    return &m;
}

void CUIMenuManager::Release(int i) {
    if (m_menus[i]) m_dead.push_back(std::move(m_menus[i]));
    m_menus[i].reset();
}

CUIMenu* CUIMenuManager::CreateMenu(uint32_t crc) {
    if (!crc) return nullptr;
    const char* n = InvertCRC(crc);
    if (!n || !*n) return nullptr;
    auto menu = std::make_shared<CUIMenu>(crc);
    m_currentRef = menu;
    m_current = menu.get();
    char path[0x110];
    std::snprintf(path, sizeof path, "%s.csv", n);
    if (!menu->ReadCSVFile(path)) {
        MMI::BootLog("CreateMenu(%s): the menu does not load", n);
        m_dead.push_back(std::move(m_currentRef));
        m_current = nullptr;
        return nullptr;
    }
    if (crc == CalcStrCRC("MainMenu")) menu->AddQuitButton();
    return m_current;
}

bool CUIMenuManager::IsMenuOnStack(uint32_t crc) const {
    for (int i = 0; i < m_count; ++i)
        if (m_stack[i] == crc) return true;
    return false;
}

extern void UIMessageBoxClose();
extern void UIMessageBoxReduceCountBy(int n);
extern void UIMessageBoxSysReset();

CUIMenu* CUIMenuManager::LaunchMenu(uint32_t crc, int p2, int p3, int p4, std::shared_ptr<CUIMenu> native) {
    static const uint32_t kMainMenu = CalcStrCRC("MainMenu"), kMessageBox = CalcStrCRC("MessageBoxMenu"),
                          kOutro = CalcStrCRC("OutroMovieMenu");
    MMI::BootLog("LaunchMenu(%s) at VBlank %u", crc && InvertCRC(crc) ? InvertCRC(crc) : "0", unsigned(MMI::BOLTVBlankCount));
    if (crc == kMainMenu) {
        extern bool LaunchMainMenuChecks();  // false: no profile, the checks launched something else
        if (!LaunchMainMenuChecks()) return nullptr;
    }
    // a message box on top that is not relaunched: close it or count the boxes the jump removes
    if (m_count > 0 && crc && m_stack[m_index] == kMessageBox && crc != m_stack[m_index] && crc != kOutro) {
        int found = -1;
        for (int i = 0; i <= m_index; ++i)
            if (m_stack[i] == crc) {
                found = i;
                break;
            }
        if (found < 0) {
            UIMessageBoxClose();
        } else {
            int boxes = 0;
            for (int i = found; i <= m_index; ++i)
                if (m_stack[i] == kMessageBox) ++boxes;
            UIMessageBoxReduceCountBy(boxes);
        }
    }
    // (CHOOSE_ACCOUNTS / ObtainPasswordMenu / LogonLiveMenu replacement: online menus, never on the stack here)
    bool reuse = false;
    for (int i = 0; i <= m_index; ++i) {
        if (!p3 && m_stack[i] == crc) {
            m_index = i;
            reuse = true;
        }
        if (m_menus[i]) m_menus[i]->timeOutTimer = 0;
    }
    if (m_current) {
        m_current->FreeAllVideoControls();
        if (m_currentRef) m_dead.push_back(std::move(m_currentRef));
        m_currentRef.reset();
        m_current = nullptr;
    }
    if (p4) CUIIcon3D::NewMenuLaunched(!reuse);
    if (!reuse) {
        if (native) {
            m_currentRef = std::move(native);
            m_current = m_currentRef.get();
        } else {
            CreateMenu(crc);
        }
        if (m_current) {
            if (m_count >= kStack) {
                MMI::BootLog("LaunchMenu: the menu stack is full");
                return nullptr;
            }
            m_index = m_count;
            ++m_count;
            m_stack[m_index] = crc;
            m_menus[m_index] = m_currentRef;
        }
    } else {
        for (int i = m_count - 1; i > m_index; --i) Release(i);
        m_currentRef = m_menus[m_index];
        m_current = m_currentRef.get();
        m_count = m_index + 1;
        RefreshCurrMenu();
    }
    if (crc == 0) {
        if (m_current) goto launched;
        m_index = -1;
        for (int i = m_count - 1; i >= 0; --i) Release(i);
        m_count = 0;
        // back to the game: CInput's enable as it was, CHUDCmd::EarlySetup when it has no state, the primary captor
        // (device 5) = CHUDCmd (the secondary, CInstructorController: the lesson script task)
        fsw::game::CInput::SetEnable(m_savedInputEnable);
        if (!CSettings::Get()->inShell) {
            // The presses the menus took (the original's menus read the pads through the same Input::Query latch,
            // which empties it; the port's read MMI's pads directly) must not reach the game's first tick: the press
            // that closes a box shown while the mission loads (Chapter 1's first-visit prompt during
            // CScriptManager::Activate) would otherwise go to the HUD outside the recorded replay stream, or freeze
            // the replay viewer during playback.
            Input::Reset();
            fsw::game::CHUDCmd* hud = fsw::game::CHUDCmd::Get();
            if (!hud->State()) hud->EarlySetup();
            fsw::game::CInput::SetCapture(5, hud);
        }
        m_flags = 0;
        return nullptr;
    }
    if (!m_current) {
        m_flags = 0;
        return nullptr;
    }
    // CInput::SetEnable(true) (the old value kept at +0x1c); the primary captor becomes the menu manager (p2 0, no
    // replay): the menus read the pads through CUIInputManager, so nothing of device 5 reaches the HUD
    m_savedInputEnable = fsw::game::CInput::GetEnable();
    fsw::game::CInput::SetEnable(true);
    if (!p2) fsw::game::CInput::SetCapture(5, nullptr);
launched:
    if (m_count == 1 && !CSettings::Get()->inShell) m_flags |= 2;
    return m_current;
}

void CUIMenuManager::GoBackAMenu(bool zoom) {
    ClearFlags(4);
    if (m_index < 1) {
        if (m_count == 1 && (m_flags & 2)) LaunchMenu(0, 0, 0, zoom);
    } else {
        LaunchMenu(m_stack[m_index - 1], 0, 0, zoom);
    }
}

void CUIMenuManager::GoBackToOneOf(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    ClearFlags(4);
    for (int i = m_index - 1; i >= 0; --i) {
        const uint32_t m = m_stack[i];
        if (m && (m == a || m == b || m == c || m == d)) {
            LaunchMenu(m, 0, 0, 1);
            return;
        }
    }
    LaunchMenu(0, 0, 0, 1);
}

void CUIMenuManager::ClearMenuStack() {
    if (m_current) {
        m_current->FreeAllVideoControls();
        if (m_currentRef) m_dead.push_back(std::move(m_currentRef));
        m_currentRef.reset();
        m_current = nullptr;
    }
    for (int i = m_count - 1; i >= 0; --i) {
        if (m_menus[i]) m_menus[i]->FreeAllVideoControls();
        Release(i);
    }
    m_count = 0;
    m_index = -1;
    UIMessageBoxSysReset();
}

void CUIMenuManager::RefreshCurrMenu() {
    static const uint32_t kPlayMenu = CalcStrCRC("PlayMenu"), kMainMenu = CalcStrCRC("MainMenu");
    extern void RefreshPlayMenu();
    extern void RefreshMainMenu();
    if (m_index >= 0 && m_stack[m_index] == kPlayMenu) RefreshPlayMenu();
    if (m_index >= 0 && m_stack[m_index] == kMainMenu) RefreshMainMenu();
    if (m_current) m_current->ProcessMessage({8, kMsgRefresh, 0});
}

CUIControl* CUIMenuManager::FindControl(uint32_t crc) const {
    return m_current ? m_current->FindControl(crc) : nullptr;
}

void CUIMenuManager::SetFocus(uint32_t controlCrc) {
    if (controlCrc && m_current) m_current->ProcessMessage({4, kMsgSetFocus, controlCrc});
}

void CUIMenuManager::SetEnable(uint32_t controlCrc, bool on) {
    if (CUIControl* c = FindControl(controlCrc)) c->SetProperty(0xa949c077u /*Enabled*/, int(on));
}

void CUIMenuManager::Hide(uint32_t controlCrc, bool on) {
    if (CUIControl* c = FindControl(controlCrc)) c->hidden = on;
}

void CUIMenuManager::RestoreDefaults() {
    if (m_current) m_current->ProcessMessage({8, kMsgReset, 0});
}

bool CUIMenuManager::ProcessMessage(const CUIMessage& m) {
    if ((m.cls == 1 || m.cls == 8) && m_current) m_current->ProcessMessage({m.cls, m.msg, 0});
    if (m.msg == kMsgSetFocus && m_current) m_current->ProcessMessage({m.cls, kMsgSetFocus, m.param});
    return false;
}

void CUIMenuManager::Submit() {
    if (m_index < 0) return;
    m_active[m_index] = true;
    for (int i = m_index; i >= 0; --i) {
        CUIMenu* m = m_menus[i].get();
        if (!m) continue;
        if (!m->hidden) {
            if ((m->IsBlocking() || !m_active[i]) && i > 0) m_active[i - 1] = false;
        } else if (i > 0) {
            m_active[i - 1] = true;
        }
    }
    for (int i = 0; i <= m_index; ++i) {
        // a menu released while a lower one draws (a helper launching a menu) stays alive in m_dead
        std::shared_ptr<CUIMenu> m = m_menus[i];
        if (m && m_active[i]) m->Render();
    }
    ui::kbm::DrawMenuRay();
    // (StatusRender: the online status line; FmvSubtitleRender: subtitles of the in-game movies)
}

bool CUIMenuManager::PopupOverlayShown() const {
    for (int i = 0; i <= m_index && i < kStack; ++i) {
        const CUIMenu* m = m_menus[i].get();
        if (!m || m->hidden) continue;
        for (const auto& [crc, c] : m->controls) {
            const auto* image = dynamic_cast<const CUIImageControl*>(c.get());
            if (image && !image->HiddenOrBlinkOff() && IsPopupOverlayImage(*image)) return true;
        }
    }
    return false;
}

bool CUIMenuManager::WideBackdropShown() const {
    for (int i = 0; i <= m_index && i < kStack; ++i) {
        const CUIMenu* m = m_menus[i].get();
        if (!m || m->hidden) continue;
        if (ui::HasWidePicture(m->bitmap.Surface(), m->bitmap.name.c_str())) return true;
        for (const auto& [crc, c] : m->controls) {
            const auto* image = dynamic_cast<const CUIImageControl*>(c.get());
            if (image && !image->HiddenOrBlinkOff() && IsWideBackdrop(*image)) return true;
        }
    }
    return false;
}

void CUIMenuManager::ShellUpdate(uint32_t ms) {
    extern void UIMB_SysUpdate(float seconds);
    UIMB_SysUpdate(float(ms) * 0.001f);
    if (m_index >= 0) {
        std::shared_ptr<CUIMenu> m = m_menus[m_index];
        if (m && m_active[m_index]) m->Update(ms);  // (CMemcardManager::Update: no memory cards)
    }
}

void CUIMenuManager::ShellProcess() {
    Submit();  // DrawMenuInterfaces -> Render
    // DrawMenuInterfaces 0x30b190 ends with CHUDLiveMessageIndicator::Render.
    ui::live::RenderIndicator();
    // (CUIErrorHandler::Poll: online only)
    ui::live::Update();
    UIOptionsUpdate();
    if (m_nestedFrames == 0) CollectGarbage();
}

CUIMenuManager::NestedFrames::NestedFrames() { ++MenuManager()->m_nestedFrames; }
CUIMenuManager::NestedFrames::~NestedFrames() { --MenuManager()->m_nestedFrames; }

// ---- CUIInputManagerImp ----

CUIInputManager* UIInputManager() {
    static CUIInputManager m;
    return &m;
}

namespace {
// 0x4fe340: {CInput digital id (0x138 + the controller byte), press message, release message}
struct DigitalEntry { int button; int press, release; };
const DigitalEntry kDigital[] = {
    {Input::kCross, 5, 6},   {Input::kFace9, 7, 8},   {Input::kSquare, 9, 10}, {Input::kFace11, 11, 12},
    {Input::kStart, 15, 16}, {5, 17, 18},             {Input::kUp, 1, 0},      {Input::kDown, 2, 0},
    {Input::kLeft, 3, 0},    {Input::kRight, 4, 0},   {Input::kL3, 19, 20},    {7, 21, 22},
    {Input::kL2, 13, 14},
};
constexpr int kNumDigital = int(sizeof kDigital / sizeof kDigital[0]);

// CInput device 5, the UI's primary device: the pads together (CInputMapManager maps every connected pad into it)
// Only the host selects redeployment and answers checkpoint prompts.
// Either pad can still open Pause, resume, or dismiss it with Back.
bool HostMenuInput(int button) {
    if (!fsw::coop::Split()) return false;
    auto* menu = MenuManager()->GetCurrMenu();
    if (!menu) return false;
    const auto id = menu->Crc();
    if (id == CalcStrCRC("PauseMenu"))
        return button == Input::kCross && menu->Focus() && menu->Focus()->crc == CalcStrCRC("RedeployButton");
    return id == CalcStrCRC("MessageBoxMenu") || id == CalcStrCRC("RedeployMenu") ||
           id == CalcStrCRC("SoloDeployMenu") || id == CalcStrCRC("DeployMenu");
}
uint8_t Digital(int button) {
    const int ports = HostMenuInput(button) ? 1 : 4;
    for (int c = 0; c < ports; ++c) {
        const uint8_t* b = Input::ControllerButtons(c);
        if (b && b[button]) return 1;
    }
    return 0;
}
float Analog(int k) {
    float best = 0;
    const int ports = HostMenuInput(-1) ? 1 : 4;
    for (int c = 0; c < ports; ++c) {
        const float v = float(Input::axisValue[1 + 6 * c + k]) * (1.0f / 32768.0f);
        if (std::fabs(v) > std::fabs(best)) best = v;
    }
    return best;
}
}  // namespace

int g_IsInGame = 0;
int g_PauseBackground = 0;

void CUIMenuManager::ResetForLevel() {
    ClearMenuStack();
    if (m_nestedFrames == 0) CollectGarbage();  // (a mission draws no menu afterwards that would do it)
    m_flags = 0;
    processGameOnce = false;
    m_savedInputEnable = true;
    for (bool& a : m_active) a = false;
}

void ResetUIForLevel() {
    MenuManager()->ResetForLevel();
    ui::live::ResetIndicator();
    // The persistent native input map survives the original's level data reload.
    fsw::coop::ForEachView([] {
        auto* map = fsw::game::CInputMapManager::Get();
        map->KillRumble();
        map->ResetRumble();
    });
    // ControlTemplate prototypes contain level-owned surface pointers. Rebuild
    // them from the next level's CSV before cloning any more controls.
    ResetPrototypes();
    gTemplateHeader.clear();
    gNeedTemplate = true;
    CUIIcon3D::ResetZoom();
    *UIInputManager() = CUIInputManager{};
    UIInputManager()->FocusChange();
    g_IsInGame = 0;
    g_PauseBackground = 0;
}

// 0x1f0c78: Start (15) can pause after MapZoom exits. Consume earlier edges even if held.
void CUIInputManager::SendMessage(int msg, bool mapZoomActive) {
    if (!enabled) return;
    if (msg == kMsgStart && !MenuManager()->IsActive() && !mapZoomActive && g_IsInGame != 0) {
        SetupPauseMenu(true);
        return;
    }
    if (MenuManager()->IsActive()) MenuManager()->ProcessMessage({1, msg, 0});
}

void CUIInputManager::UpdateAnalog() {
    const float y = Analog(1);
    const int sy = y > 0.5f ? 1 : y < -0.5f ? -1 : 0;
    if (sy != 0 && sy != m_stickY) SendMessage(sy == 1 ? kMsgUp : kMsgDown);
    m_stickY = sy;
    const float x = Analog(0);
    const int sx = x > 0.5f ? 1 : x < -0.5f ? -1 : 0;
    if (sx != 0 && sx != m_stickX) SendMessage(sx == 1 ? kMsgRight : kMsgLeft);
    m_stickX = sx;
    const int l1 = Analog(4) > 0.5f;
    if (l1 != m_l1) SendMessage(l1 ? 0x17 : 0x18);
    m_l1 = l1;
    const int r1 = Analog(5) > 0.5f;
    if (r1 != m_r1) SendMessage(r1 ? 0x19 : 0x1a);
    m_r1 = r1;
}

// FocusChange 0x1f08f8 / UpdateDigital 0x1f0b70. While the shared menu waits for
// release, both local input maps track button state without sending it to the HUD.
static void SetButtonMessages(bool send) {
    fsw::coop::ForEachView([send] { fsw::game::CInputMapManager::Get()->SetButtonMessages(send); });
}

void CUIInputManager::FocusChange() {
    m_focusChange = true;
    SetButtonMessages(false);
}

void CUIInputManager::UpdateDigital(bool mapZoomActive) {
    if (m_focusChange) {
        // after a focus change nothing is sent until every button is up
        m_focusChange = false;
        for (int i = 0; i < kNumDigital; ++i) {
            const uint8_t d = Digital(kDigital[i].button);
            if (d || m_state[i]) {
                m_focusChange = true;
                m_state[i] = d;
            }
        }
        if (!m_focusChange) SetButtonMessages(true);
        return;
    }
    for (int i = 0; i < kNumDigital; ++i) {
        const uint8_t d = Digital(kDigital[i].button);
        if (d == m_state[i]) continue;
        m_state[i] = d;
        SendMessage(d ? kDigital[i].press : kDigital[i].release, mapZoomActive);
    }
}

bool CUIInputManager::Held(int msg) const {
    for (int i = 0; i < kNumDigital; ++i)
        if (kDigital[i].press == msg && m_state[i]) return true;
    return (msg == kMsgUp || msg == kMsgDown) ? m_stickY == (msg == kMsgUp ? 1 : -1)
                                              : m_stickX == (msg == kMsgRight ? 1 : -1);
}

void CUIInputManager::Update(float, bool mapZoomActive) {
    const CUIMenu* before = MenuManager()->GetCurrMenu();
    UpdateAnalog();
    UpdateDigital(mapZoomActive);
    ui::kbm::Update(before, enabled);  // QoL: keyboard / mouse (ui_kbm.h)
}

