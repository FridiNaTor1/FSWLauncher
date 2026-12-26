#include "platform/xr_menu.h"
#include "zero/input.h"
#include "ui/ui_kbm.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "game/kbm_bindings.h"
#include "game/players.h"
#include "interface/crc.h"
#include "interface/location_table.h"
#include "main/level.h"
#include "main/menu_text.h"
#include "main/level.h"
#include "platform/prompt_cells.h"
#include "platform/vita_controls.h"
#include "render/display_list.h"
#include "render/frame_layout.h"
#include "ui/our_art.h"
#include "ui/ui_menu.h"
#include "game/kbm_bindings.h"

namespace ui::kbm {
namespace {

// SDL scancodes (SDL_scancode.h; the game library does not include SDL) and SDL mouse buttons (bit = 1 << button)
constexpr int kScanReturn = 40, kScanEscape = 41, kScanKpEnter = 88;
constexpr int kScanCapsLock = 57, kScanLeftShift = 225, kScanRightShift = 229;
constexpr int kScanTab = 43, kScanDelete = 76, kScanLeftAlt = 226, kScanRightAlt = 230;
constexpr uint32_t kMouseLeft = 1u << 1, kMouseRight = 1u << 3;

fsw::input::InputFrame gFrame, gPrev;
bool gHaveFrame = false, gHavePrev = false;
int gWinW = 0, gWinH = 0, gOutW = 0, gOutH = 0;
DeviceTracker gTracker;
std::optional<Family> gLiveFamily, gPromptStyle;
Family gLastPad = Family::PlayStation;
bool gMenuInputBlocked = false;

// the control the left button went down on (its kMsgAUp goes there)
uint32_t gPressedControl = 0;
bool gPressedA = false;
// the control the left button is held on, and where it went down (CUIControl::PointerDrag)
uint32_t gGrabbed = 0;
Vec2 gGrabbedAt{};
bool gRebindLegend = false;
// Return / keypad Enter held as kMsgA (their release sends kMsgAUp)
bool gEnterA = false;

// Typing into a text field: what was typed since the last Update, and whether an arrow key moved in its grid since
std::u32string gTyped;
bool gChoosing = false;
uint32_t gField = 0;  // TypingField's number of the open field
bool gScreenKeyboard = false;
uint32_t gFieldTaps = 0;  // on the open field's text line (ScreenField)

CUITextEditControl* GridField(const CUIMenu* m) {
    auto* t = m ? dynamic_cast<CUITextEditControl*>(m->Focus()) : nullptr;
    return t && t->text && !t->hidden ? t : nullptr;
}
bool HasField(const CUIMenu* m) { return m && (m->typeKey || GridField(m)); }

void DropTyped() {
    std::fill(gTyped.begin(), gTyped.end(), U'\0');  // (it may be a password)
    gTyped.clear();
}

using fsw::prompts::kGlyph;
struct Atlas {
    fsw::render::TextureId texture = 0;
    int width = 0, height = 0;
};
AtlasLoader gLoader = nullptr;
Atlas gAtlases[int(Family::Vita) + 1];
bool AnyKey(const fsw::input::KbmState& k) {
    for (uint8_t b : k.keys)
        if (b) return true;
    return false;
}

void Send(int msg) { MenuManager()->ProcessMessage({1, msg, 0}); }

bool Focusable(const CUIControl* c) {
    if (!c || c->hidden || !c->enabled || c->HiddenOrBlinkOff()) return false;
    return dynamic_cast<const CUIButton*>(c) || dynamic_cast<const CUISliderControl*>(c) ||
           dynamic_cast<const CUIListBoxControl*>(c) || dynamic_cast<const CUITextEditControl*>(c);
}

bool Inside(Vec2 p, float x, float y, float w, float h) { return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h; }

// The text line of m's field (UI units): the box drawn round it, or the line the page shows.
struct Box { float x, y, w, h; };
Box TextLine(const CUIMenu* m) {
    const auto* grid = GridField(m);
    const uint32_t name = grid ? CalcStrCRC("EDITBOXBACKGROUND") : m->typeLine;
    for (const auto& [n, c] : m->controls)
        if (n == name && !c->hidden) return {c->GetPos().x, c->GetPos().y, c->width, c->height};
    if (!grid) return {};
    const Vec2 at = Convert(grid->boxX, grid->boxY);
    const float h = ConvertHeight(0.07f);
    return {grid->GetPos().x, at.y + (grid->textHeight - h) * 0.5f, grid->width, h};
}

// A tap or click on the text line: the system's keyboard.
bool TapField(const CUIMenu* m, Vec2 p) {
    if (!HasField(m)) return false;
    const Box b = TextLine(m);
    if (!Inside(p, b.x, b.y, b.w, b.h)) return false;
    ++gFieldTaps;
    return true;
}

bool Hit(const CUIControl* c, Vec2 p) {
    const Vec2 o = c->GetPos();
    if (Inside(p, o.x, o.y, c->width, c->height)) return true;
    if (auto* s = dynamic_cast<const CUISelectorControl*>(c)) return Inside(p, s->dataPos.x, s->dataPos.y, s->dataW, s->dataH);
    return false;
}

// the topmost control under p (the last drawn wins: Render goes through the controls in order)
CUIControl* ControlAt(CUIMenu* m, Vec2 p) {
    CUIControl* best = nullptr;
    for (auto& [n, c] : m->controls)
        if (Focusable(c.get()) && Hit(c.get(), p)) best = c.get();
    return best;
}

// The name grid's cell under p (CUITextEditControl::Render's cursor cells).
bool GridCellAt(const CUITextEditControl* t, Vec2 p, int* col, int* row) {
    float cw, ch;
    const Vec2 o = t->CellPoint(0, 0, &cw, &ch);
    const int c = int(std::floor((p.x - o.x) / cw + 0.5f)), r = int(std::floor((p.y - o.y) / ch + 0.5f));
    if (!t->KeyAt(c, r)) return false;
    *col = c, *row = r;
    return true;
}

// Moving the mouse over a control: the focus (and a list box's row, the grid's cell) follows. `passing`: a headset's pointer without a
// press, which crosses the page on its way.
void Hover(CUIMenu* m, CUIControl* c, Vec2 p, bool passing = false) {
    if (c != m->Focus()) MenuManager()->SetFocus(c->crc);
    if (c->PointerOver(p)) return;
    if (auto* l = dynamic_cast<CUIListBoxControl*>(c)) {
        const int i = l->ItemAt(p.y);
        if (i >= 0 && i != l->selected) {
            l->selected = i;
            if (l->dataRef)
                if (int* v = DataRegistry()->GetInt(l->dataRef)) *v = i;
            CUIButton::PlaySound(l->focusSound);
        }
    } else if (auto* t = dynamic_cast<CUITextEditControl*>(c)) {
        int col, row;
        if (!GridCellAt(t, p, &col, &row)) return;
        const bool moved = col != t->col || row != t->row;
        // a move: the first one clears the default text, as the D-pad's (CUITextEditControl::ProcessMessage); in a headset the
        // first key that is pressed, but OK takes that text
        if (!t->edited && !passing && (moved || (fsw::stereo::enabled && uint8_t(t->KeyAt(col, row)) != 0xbd))) t->Clear(), t->edited = true;
        t->col = col, t->row = row;
        if (moved) CUIButton::PlaySound(t->focusSound);
    }
}

bool Stepper(const CUIControl* c) {
    return dynamic_cast<const CUISelectorControl*>(c) || dynamic_cast<const CUISliderControl*>(c) ||
           dynamic_cast<const CUIMultipleFunctionalButton*>(c);
}

// The chosen control lies off the page and no legend entry stands for it: the lost mission's text names the pad's button instead, so
// the mouse and a finger may press anywhere.
bool OnlyButtonOffPage(const CUIMenu* m) {
    const CUIControl* c = m->Focus();
    if (!Focusable(c) || c->GetPos().y < ui::kScreenH) return false;
    float x, y, w, h;
    for (int i = 0; i < 6; ++i)
        if (m->LegendRect(i, &x, &y, &w, &h)) return false;
    return true;
}

void Click(CUIMenu* m, CUIControl* c, Vec2 p) {
    if (!c && OnlyButtonOffPage(m)) {
        Send(kMsgA);
        gPressedControl = m->Focus() ? m->Focus()->crc : 0;
        gPressedA = true;
        return;
    }
    if (!c) {
        // no control: Start where the menu has a StartFunction, kMsgA on a movie (the timed video menus)
        if (m->startFunction) Send(kMsgStart), Send(kMsgStartUp);
        else if (dynamic_cast<CUIVideoControl*>(m->Focus())) Send(kMsgA), Send(kMsgAUp);
        return;
    }
    Hover(m, c, p);
    if (m->Focus() != c || c->PointerDown(p)) return;
    // the name grid: only a key types (a click on the text line or the frame must not type the key chosen last
    // again: on a masked password an invisible extra character)
    if (auto* t = dynamic_cast<const CUITextEditControl*>(c)) {
        int col, row;
        if (!GridCellAt(t, p, &col, &row)) return;
    }
    // a selector's value rectangle, a slider: the half clicked steps left / right
    if (auto* sel = dynamic_cast<const CUISelectorControl*>(c)) {
        if (sel->dataW > 0 && Inside(p, sel->dataPos.x, sel->dataPos.y, sel->dataW, sel->dataH)) {
            Send(p.x < sel->dataPos.x + sel->dataW * 0.5f ? kMsgLeft : kMsgRight);
            return;
        }
    } else if (dynamic_cast<const CUISliderControl*>(c) || dynamic_cast<const CUIMultipleFunctionalButton*>(c)) {
        Send(p.x < c->GetPos().x + c->width * 0.5f ? kMsgLeft : kMsgRight);
        return;
    }
    Send(kMsgA);
    gPressedControl = c->crc;
    gPressedA = true;
}

// QoL (Android touch, ui/touch_ui.h): the finger is the pointer, but the way a touch screen is used: the item under a
// new finger takes the focus, the item is chosen when the finger lifts there without having moved (so a swipe does not
// choose), a drag along a slider or selector steps it, a vertical swipe over a list steps its selection a row at a
// time, a tap on the legend's back goes back.
bool gTouchMenus = false;
struct TouchDrag {
    bool down = false, dragged = false;
    Vec2 start{};
    uint32_t control = 0;
    int steps = 0;
} gDrag;

float RowHeight(const CUIListBoxControl* l) {
    const FontRef f = FontSysGetFont(l->font);
    if (!f.font) return 0;
    float rowH = 0, margin = 0;
    int rows = 0;
    l->RowLayout(*f.font, &rowH, &rows, &margin);
    return rowH;
}

// A legend button chosen (a tap, or the left button released on it): the entry's message, as its pad button.
void ActivateLegend(CUIMenu* m, int legend) {
    static constexpr int kLegendMsg[6] = {kMsgA, kMsgBack, kMsgX, kMsgY, kMsgL1, kMsgR1};
    if (legend < 0 || legend >= 6) return;
    // Select on a text entry page finishes the entry (the grid's OK); as the pad's A it would type the key chosen
    // last once more (the finger / the mouse already typed it)
    if (legend == 0) {
        if (auto* t = dynamic_cast<CUITextEditControl*>(m->Focus())) {
            CUIButton::PlaySound(t->activatedSound);
            t->Accept();
            return;
        }
        if (m->touchAccept) {
            const auto accept = m->touchAccept;
            accept();
            return;
        }
    }
    Send(kLegendMsg[legend]), Send(kLegendMsg[legend] + 1);
}

// The mouse on the legend buttons (ButtonLegend): the entry the left button went down on, in which menu
int gLegendDown = -1;
const CUIMenu* gLegendMenu = nullptr;

// Legend entry i's key on the keyboard (pad 0's keys, platform/pad.cpp): its keycap cell in the keyboard atlas and
// the SDL scancodes that do it (Return / keypad Enter / Space select; Escape / E (Triangle) go back; Q (Square);
// Backspace (Circle, the shell's Y); '1' / '3' the shoulders)
struct LegendKey {
    int cell;
    int scancodes[3];
};
constexpr LegendKey kFieldKeys[6] = {{0, {kScanReturn, kScanKpEnter, 0}}, {1, {kScanEscape, 0, 0}},
                                     {81, {kScanDelete, 0, 0}}, {2, {kScanTab, 0, 0}}, {86, {kScanCapsLock, 0, 0}},
                                     {-1, {0, 0, 0}}};
constexpr LegendKey kLegendKeys[6] = {{0, {kScanReturn, kScanKpEnter, 44}}, {1, {kScanEscape, 8, 0}},
                                      {29, {20, 0, 0}}, {4, {42, 0, 0}}, {40, {30, 0, 0}}, {42, {32, 0, 0}}};

// While a text field is open the entries are on keys that type nothing.
const LegendKey& KeyOf(int i) { return (HasField(MenuManager()->GetCurrMenu()) ? kFieldKeys : kLegendKeys)[i]; }

// The number of the field m shows; another field starts without what was typed for the last one.
uint32_t OpenField(const CUIMenu* m) {
    static const CUIMenu* menu = nullptr;
    static const char* text = nullptr;
    static uint32_t page = 0, last = 0;
    if (!HasField(m)) return gField = 0;
    const auto* grid = GridField(m);
    const char* buffer = grid ? grid->text : nullptr;
    if (gField && m == menu && m->Crc() == page && buffer == text) return gField;
    menu = m, page = m->Crc(), text = buffer;
    gChoosing = false;
    DropTyped();
    return gField = ++last;
}

// The keyboard in a text field.
void TypeInField(CUIMenu* m, const fsw::input::KbmState& k, const fsw::input::KbmState& was) {
    auto pressed = [&](int s) { return k.key(s) && !was.key(s); };
    auto* grid = GridField(m);
    OpenField(m);
    if (grid) {
        if (pressed(kScanCapsLock)) grid->ToggleCase();
        grid->HoldShift(k.key(kScanLeftShift) || k.key(kScanRightShift));
    }
    for (int s = 79; s <= 82; ++s) gChoosing |= pressed(s);  // the arrows: pad 0's D-pad moved in the grid
    auto choose = [] { Send(kMsgA), Send(kMsgAUp); };
    const std::u32string typed = gTyped;
    DropTyped();
    for (const char32_t c : typed) {
        if (c == U' ' && gChoosing && grid && !grid->anyText) {
            choose();
            if (MenuManager()->GetCurrMenu() != m || GridField(m) != grid) return;
            continue;
        }
        gChoosing = false;
        if (grid) grid->Type(c);
        else m->typeKey(c);
    }
    if (pressed(kScanDelete)) {
        gChoosing = false;
        if (grid) grid->edited = true, Send(kMsgX), Send(kMsgXUp);
        else m->typeKey(0);
    }
    if (pressed(kScanTab)) Send(kMsgY), Send(kMsgYUp);
    // (Alt+Return changes to full screen)
    if ((pressed(kScanReturn) || pressed(kScanKpEnter)) && !k.key(kScanLeftAlt) && !k.key(kScanRightAlt)) {
        if (gChoosing) choose();
        else ActivateLegend(m, 0);
        return;
    }
    if (pressed(kScanEscape)) Send(kMsgBack), Send(kMsgBackUp);
}

void TouchMenu(CUIMenu* m, const fsw::input::KbmState& k, const fsw::input::KbmState& pk, Vec2 p, bool sameMenu) {
    const bool isDown = k.mouseButtons & kMouseLeft, wasDown = pk.mouseButtons & kMouseLeft;
    if (isDown && !wasDown) {
        gDrag = {};
        if (!sameMenu) return;
        gDrag.down = true;
        gDrag.start = p;
        if (m->LegendAt(p) >= 0) return;  // a legend button (drawn over the menu's controls)
        if (CUIControl* c = ControlAt(m, p)) {
            gDrag.control = c->crc;
            Hover(m, c, p);
        }
        return;
    }
    if (!gDrag.down) return;
    if (isDown) {
        const float dx = p.x - gDrag.start.x, dy = p.y - gDrag.start.y;
        // a move of more than 2 % of the menu plane's height is a drag, not a tap (the plane is 480 high)
        if (!gDrag.dragged && std::hypot(dx, dy) > 0.02f * 480.0f) gDrag.dragged = true;
        CUIControl* c = m->Focus();
        if (!gDrag.dragged || !gDrag.control || !c || c->crc != gDrag.control) return;
        if (c->PointerDrag(gDrag.start, p)) return;
        float step = 0;
        int want = 0;
        int forward = kMsgRight, back = kMsgLeft;
        if (auto* slider = dynamic_cast<const CUISliderControl*>(c)) {
            step = c->width / float(std::max(1, slider->intervals));
            want = int(dx / step);
        } else if (dynamic_cast<const CUISelectorControl*>(c) || dynamic_cast<const CUIMultipleFunctionalButton*>(c)) {
            step = 48.0f;  // one value per 48 units (7.5 % of the menu plane's width) of drag
            want = int(dx / step);
            // a selector wraps round: one drag goes through its values once at most (an On / Off one: one step)
            if (auto* sel = dynamic_cast<const CUISelectorControl*>(c); sel && sel->itemCount > 1)
                want = std::clamp(want, 1 - sel->itemCount, sel->itemCount - 1);
        } else if (auto* list = dynamic_cast<const CUIListBoxControl*>(c)) {
            step = RowHeight(list);
            want = step > 0 ? int(-dy / step) : 0;  // the finger up: the list moves up, the next rows come
            forward = kMsgDown, back = kMsgUp;
        }
        if (step <= 0) return;
        for (; gDrag.steps < want && MenuManager()->GetCurrMenu() == m; ++gDrag.steps) Send(forward);
        for (; gDrag.steps > want && MenuManager()->GetCurrMenu() == m; --gDrag.steps) Send(back);
        return;
    }
    gDrag.down = false;
    if (!sameMenu) return;
    if (gDrag.dragged) {
        // (a title page, a film, a lost mission: nothing there that a swipe could mean)
        if (!Focusable(m->Focus()) || OnlyButtonOffPage(m)) Click(m, nullptr, p);
        return;
    }
    // a legend entry: its button (a touch screen has no other way to them: the profiles' upload / delete / create)
    if (const int legend = m->LegendAt(p); legend >= 0) {
        ActivateLegend(m, legend);
        return;
    }
    if (TapField(m, p)) return;
    Click(m, ControlAt(m, p), p);
    if (gPressedA) {
        gPressedA = false;
        if (MenuManager()->GetCurrMenu() == m && m->Focus() && m->Focus()->crc == gPressedControl) Send(kMsgAUp);
    }
}

void Keyboard(CUIMenu* m, const fsw::input::KbmState& k, const fsw::input::KbmState& was, bool sameMenu) {
    auto pressed = [&](int s) { return k.key(s) && !was.key(s); };
    if (sameMenu && HasField(m)) {
        if (gEnterA) Send(kMsgAUp), gEnterA = false;
        TypeInField(m, k, was);
        return;
    }
    DropTyped();
    gChoosing = false;
    // One press, one action: in the mission Escape is Start (game/kbm_input.cpp MapToPad), and the pause menu that
    // Start opens in this update (CUIInputManager::SendMessage -> SetupPauseMenu) must not take the same press as
    // its Back (EXIT_PAUSEMENU), which closed it again before it was drawn. A menu that came up this update sees
    // Escape from its next press on, as Return already does.
    if (pressed(kScanEscape) && sameMenu) Send(kMsgBack), Send(kMsgBackUp);
    const bool movie = dynamic_cast<CUIVideoControl*>(m->Focus()) != nullptr;
    // Return is Start already (pad 0): it selects only where Start does nothing
    if (pressed(kScanReturn) && sameMenu && !m->startFunction && !movie && !gEnterA) Send(kMsgA), gEnterA = true;
    if (pressed(kScanKpEnter) && !gEnterA) {
        if (m->startFunction || movie) Send(kMsgStart), Send(kMsgStartUp);
        else Send(kMsgA), gEnterA = true;
    }
    if (gEnterA && !k.key(kScanReturn) && !k.key(kScanKpEnter)) Send(kMsgAUp), gEnterA = false;
}

}  // namespace

Device DeviceTracker::Update(const fsw::input::InputFrame& f) {
    if (!m_have) {
        m_have = true;
        m_prev = f;
        return m_last;
    }
    const fsw::input::KbmState &k = f.kbm, &pk = m_prev.kbm;
    const bool kbm = std::memcmp(k.keys, pk.keys, sizeof k.keys) != 0 || k.mouseX != pk.mouseX ||
                     k.mouseY != pk.mouseY || k.mouseButtons != pk.mouseButtons || k.wheel != pk.wheel;
    bool pad = false;
    if (!AnyKey(k) && !AnyKey(pk))
        for (int i = 0; i < fsw::input::kPorts; ++i) {
            const fsw::input::PadState &p = f.pad[i], &q = m_prev.pad[i];
            if (p.buttons != q.buttons) pad = true;
            for (uint8_t a : {p.lx, p.ly, p.rx, p.ry})
                if (std::abs(int(a) - 0x80) > 0x40) pad = true;
        }
    // (touch: the menus' mouse is a finger, which keeps the pad's prompts)
    if (kbm && !(gTouchMenus && std::memcmp(k.keys, pk.keys, sizeof k.keys) == 0 && k.wheel == pk.wheel)) m_last = Device::Keyboard;
    else if (pad) m_last = Device::Pad;
    m_prev = f;
    return m_last;
}

Vec2 WindowToUi(float mx, float my, int winW, int winH, int outW, int outH) {
    const float ox = winW > 0 ? mx * float(outW) / float(winW) : mx;
    const float oy = winH > 0 ? my * float(outH) / float(winH) : my;
    const fsw::render::FrameLayout l = fsw::render::ComputeFrameLayout(outW, outH);
    const float fx = (ox - l.centreX) / l.scaleX + fsw::render::kFrameWidth * 0.5f;
    const float fy = (oy - l.centreY) / l.scaleY + fsw::render::kFrameHeight * 0.5f;
    return UnprojectUi(fx, fy);
}

// QoL: the port's menu text names buttons by token (main/menu_text.h); these are the names for the device used last.
static std::u16string PortText(const char* key, const char16_t* english) {
    const char16_t* s = fsw::menutext::Find(CalcStrCRC(key));
    return s ? s : english;
}

// The name of a physical pad button (input_frame.h bit) on a controller family: the text the controls page and the
// button tokens use. The face buttons and the PlayStation / Vita words are translated (port.button.* / port.pad.*).
std::u16string PadButtonLabel(Family family, uint16_t bit) {
    using namespace fsw::input;
    if (fsw::stereo::enabled) {
        switch (bit) {
        case kCross: return u"Right trigger";
        case kCircle: return u"Right B";
        case kSquare: return u"Right A";
        case kTriangle: return fsw::xr::indexButtons ? u"Left B" : u"Y";
        case kL1: return u"Left trigger";
        case kR1: return fsw::xr::indexButtons ? u"Left A" : u"X";
        case kL3: return u"Left stick";
        case kR3: return u"Right stick";
        case kStart: return u"Menu";
        default: return {};
        }
    }
    if (family == Family::Vita) {
        // the touch stand-ins (platform/vita_controls.h): the rear touchpad, the GPS and REPORT icons
        static const char* const keys[] = {nullptr, "port.vita.rear", "port.vita.gps", "port.vita.report"};
        if (const auto place = fsw::vita::touchPlace(bit); place != fsw::vita::TouchPlace::None)
            return PortText(keys[int(place)], LocationFromUtf8(fsw::vita::buttonName(bit)).c_str());
    }
    const bool ps = family == Family::PlayStation || family == Family::Vita, nin = family == Family::Nintendo;
    const bool numbered = ps || family == Family::SteamDeck || family == Family::SteamController2026;
    switch (bit) {
    case kCross: return ps ? PortText("port.button.cross", u"Cross") : nin ? u"B" : u"A";
    case kCircle: return ps ? PortText("port.button.circle", u"Circle") : nin ? u"A" : u"B";
    case kSquare: return ps ? PortText("port.button.square", u"Square") : nin ? u"Y" : u"X";
    case kTriangle: return ps ? PortText("port.button.triangle", u"Triangle") : nin ? u"X" : u"Y";
    case kL1: return family == Family::Vita ? u"L" : numbered ? u"L1" : nin ? u"L" : u"LB";
    case kR1: return family == Family::Vita ? u"R" : numbered ? u"R1" : nin ? u"R" : u"RB";
    case kL2: return numbered ? u"L2" : nin ? u"ZL" : u"LT";
    case kR2: return numbered ? u"R2" : nin ? u"ZR" : u"RT";
    case kL3: return numbered ? u"L3" : nin ? PortText("port.pad.lsbutton", u"Left stick button") : u"LS";
    case kR3: return numbered ? u"R3" : nin ? PortText("port.pad.rsbutton", u"Right stick button") : u"RS";
    case kStart: return family == Family::Vita ? u"Start" : ps ? u"Options" : nin ? u"+" : u"Menu";
    case kSelect: return family == Family::Vita ? u"Select" : ps ? u"Share" : nin ? u"-" : u"View";
    default: return {};
    }
}

namespace {

// The keyboard's name of a key in text: mouse buttons and the wheel as words ("the left mouse button").
std::u16string KeyText(int key) {
    namespace keys = fsw::game::kbm;
    switch (key) {
    case keys::kMouseBase + 1: return PortText("port.key.lmouse", u"the left mouse button");
    case keys::kMouseBase + 2: return PortText("port.key.mmouse", u"the middle mouse button");
    case keys::kMouseBase + 3: return PortText("port.key.rmouse", u"the right mouse button");
    case keys::kWheelUp: return PortText("port.key.wheelup", u"the mouse wheel (up)");
    case keys::kWheelDown: return PortText("port.key.wheeldown", u"the mouse wheel (down)");
    case 44: return PortText("port.key.space", u"Space");
    case 40: return PortText("port.key.enter", u"Enter");
    case 41: return PortText("port.key.escape", u"Esc");
    default: return key == keys::kNoKey ? std::u16string() : LocationFromUtf8(keys::KeyLabel(key));
    }
}

// A button token: the pad button by position (ButtonMap index: Cross Circle Square Triangle L1 R1 L2 R2 L3 R3 Start
// Select; -1 none), the stick / D-pad word (-2 LS, -3 RS, -4 DPAD, -5..-8 DUP DDOWN DLEFT DRIGHT) and the PC command
// that does the same on the keyboard (-1 none).
struct Token {
    const char16_t* name;
    int pad;
    int command;
};
namespace keys = fsw::game::kbm;
// The active pad supplies the input on this machine, including online guests who
// continue solo. Only split play reads a second local set of bindings.
const fsw::input::ButtonMap& ViewButtonMap() {
    return keys::PlayerButtonMap(fsw::coop::Split() ? fsw::coop::Index() : 0);
}

constexpr Token kTokens[] = {
    {u"A", 0, keys::kActionButton}, {u"OK", 0, -1}, {u"B", 1, keys::kCancel}, {u"X", 2, keys::kTakeCover},
    {u"FACE", 0, keys::kFacing},  // turns the team in team view: the pad's {A}, a key of its own on the keyboard
    {u"Y", 3, keys::kSwitchTeams}, {u"BACK", 3, -1}, {u"LB", 4, keys::kZoom}, {u"RB", 5, keys::kSoldierView},
    {u"LT", 6, keys::kReporting}, {u"RT", 7, keys::kGps}, {u"LSB", 8, keys::kFacing}, {u"RSB", 9, keys::kFacing},
    {u"START", 10, -1}, {u"SELECT", 11, -1}, {u"LS", -2, keys::kMovementCursor}, {u"RS", -3, keys::kMoveUp},
    {u"DPAD", -4, keys::kSelectTL}, {u"DUP", -5, keys::kSelectTL}, {u"DDOWN", -6, keys::kSelectG},
    {u"DLEFT", -7, keys::kSelectAR}, {u"DRIGHT", -8, keys::kSelectR},
};
// The pad button a PC command is on the PS2 pad (kbm_input.cpp MapToPad; the D-pad and stick words as above).
int CommandPad(int command) {
    switch (command) {
    case keys::kActionButton: return 0;
    case keys::kCancel: case keys::kTakeCover: return 1;
    case keys::kSwitchTeams: return 3;
    case keys::kZoom: case keys::kZoomIn: case keys::kZoomOut: return 4;
    case keys::kSoldierView: return 5;
    case keys::kReporting: return 6;
    case keys::kGps: return 7;
    case keys::kFacing: return 9;
    case keys::kSelectTL: return -5;
    case keys::kSelectG: return -6;
    case keys::kSelectAR: return -7;
    case keys::kSelectR: return -8;
    case keys::kMoveUp: case keys::kMoveDown: case keys::kMoveLeft: case keys::kMoveRight: return -3;
    case keys::kMovementCursor: return -2;
    default: return -1;
    }
}

std::u16string PadText(Family family, int pad) {
    using namespace fsw::input;
    const bool ps = family == Family::PlayStation || family == Family::Vita;
    switch (pad) {
    case -2: return PortText("port.pad.lstick", u"the left stick");
    case -3: return PortText("port.pad.rstick", u"the right stick");
    case -4: return ps ? PortText("port.pad.dpad.ps", u"the directional buttons") : PortText("port.pad.dpad", u"the D-pad");
    case -5: return ps ? PortText("port.pad.dup.ps", u"the up button") : PortText("port.pad.dup", u"D-pad up");
    case -6: return ps ? PortText("port.pad.ddown.ps", u"the down button") : PortText("port.pad.ddown", u"D-pad down");
    case -7: return ps ? PortText("port.pad.dleft.ps", u"the left button") : PortText("port.pad.dleft", u"D-pad left");
    case -8: return ps ? PortText("port.pad.dright.ps", u"the right button") : PortText("port.pad.dright", u"D-pad right");
    default: break;
    }
    if (pad < 0 || pad >= ButtonMap::kCount) return {};
    // a rebound controller (Options > Controls > Controller): the button the player presses
    return PadButtonLabel(family, ViewButtonMap().source[pad]);
}

std::u16string TokenLabel(std::u16string_view token) {
    const Family family = PromptFamily();
    const Token* t = nullptr;
    for (const Token& k : kTokens)
        if (token == k.name) t = &k;
    int command = t ? t->command : -1, pad = t ? t->pad : -1;
    if (!t) {  // a PC command by its KeyMap name
        command = keys::CommandFromName(LocationToUtf8(std::u16string(token).c_str()));
        if (command < 0) return {};
        pad = CommandPad(command);
    }
    if (fsw::stereo::enabled && pad>=0 && pad<6) {
        if (fsw::xr::handMenu) return token==u"BACK" ? u"Back" : u"Pinch";
        if (token==u"BACK") return VrLegend(1);
        return PadButtonLabel(family,fsw::input::ButtonMap::kBits[pad]);
    }
    if (family == Family::Keyboard) {
        if (token == u"OK" || token == u"START") return KeyText(40);
        if (token == u"BACK") return KeyText(41);
        if (command == keys::kMoveUp && t) return PortText("port.key.mouse", u"the mouse");  // {RS}: the camera
        if (command == keys::kMovementCursor && t) return PortText("port.key.mouse", u"the mouse");  // {LS}
        if (token == u"DPAD") {
            std::u16string all;
            for (int c : {keys::kSelectTL, keys::kSelectAR, keys::kSelectG, keys::kSelectR}) {
                const int key = keys::PromptKey(c);
                if (key == keys::kNoKey) continue;
                if (!all.empty()) all += u"/";
                all += KeyText(key);
            }
            return all;
        }
        if (command >= 0)
            if (const int key = keys::PromptKey(command); key != keys::kNoKey) return KeyText(key);
        if (command == keys::kSoldierView) return u"-"; // explicitly cleared on the keyboard page
        // no key for it: the controller's name (the last pad used)
    }
    if (pad == -1) {
        if (command < 0) return {};
        const int key = keys::PromptKey(command);
        return key == keys::kNoKey ? std::u16string() : KeyText(key);
    }
    return PadText(family == Family::Keyboard ? gPromptStyle.value_or(gLastPad) : family, pad);
}

uint32_t LabelState() {
    uint32_t state = uint32_t(PromptFamily()) + 1;
    if (fsw::stereo::enabled)
        state=100+int(fsw::xr::handMenu)*4+int(fsw::xr::indexButtons)*2+int(g_IsInShell!=0);
    for (int c = 0; c < keys::kCommandCount; ++c) state = state * 1031u + uint32_t(keys::PromptKey(c) + 1);
    for (uint16_t bit : ViewButtonMap().source) state = state * 31u + bit;
    // the Vita's touch stand-ins (switched off: the PlayStation names)
    state = state * 4u + (fsw::vita::touchOptions.icons ? 1u : 0u) + (fsw::vita::touchOptions.rearFacing ? 2u : 0u);
    state = state * 7u + uint32_t(gLastPad);
    return state;
}

}  // namespace

void SetFrame(const fsw::input::InputFrame& f, int winW, int winH, int outW, int outH,
              std::optional<Family> family, bool menuInputBlocked) {
    static const bool labeler = (fsw::menutext::SetLabeler(TokenLabel), true);
    (void)labeler;
    gFrame = f;
    gHaveFrame = true;
    gWinW = winW, gWinH = winH, gOutW = outW, gOutH = outH;
    gTracker.Update(f);
    gLiveFamily = family;
    if (family && *family != Family::Keyboard) gLastPad = *family;
    gMenuInputBlocked = menuInputBlocked;
    fsw::menutext::SetLabelState(LabelState());
    fsw::menutext::SetKeyboard(PromptFamily() == Family::Keyboard);
}

bool AnythingHeld() { return gFrame.kbm.any(); }

void OutputSize(int* outW, int* outH) {
    if (outW) *outW = gOutW;
    if (outH) *outH = gOutH;
}

void SetAtlasLoader(AtlasLoader loader) { gLoader = loader; }

void SetPromptAtlas(Family family, const std::vector<uint8_t>& rgba, int width, int height) {
    Atlas& atlas = gAtlases[int(family)];
    if (atlas.texture || width <= 0 || height <= 0 || rgba.size() < size_t(width) * size_t(height) * 4) return;
    auto texel = [](const uint8_t* pixel) {
        // 0x80 represents fully opaque in the 2D renderer's texture format.
        const uint32_t alpha = (uint32_t(pixel[3]) + 1) >> 1;
        return uint32_t(pixel[0]) | uint32_t(pixel[1]) << 8 | uint32_t(pixel[2]) << 16 | alpha << 24;
    };
    std::vector<uint32_t> all(size_t(width) * size_t(height));
    for (size_t i = 0; i < all.size(); ++i) all[i] = texel(&rgba[i * 4]);
    atlas = {fsw::render::Textures().create(width, height, {std::move(all)}), width, height};

}

static bool gDualSense, gForcePS5;
void SetDualSense(bool active) { gDualSense = active; }
bool DualSensePicture() { return gForcePS5 || (!gPromptStyle && gDualSense); }

void SetPromptStyle(std::string_view style) {
    gForcePS5 = style == "ps5";
    gPromptStyle = fsw::prompts::styleFamily(style);
}

Family PromptFamily() {
    if (fsw::stereo::enabled) return Family::Xbox;
    const Family family = gLiveFamily.value_or(gTracker.Last() == Device::Keyboard ? Family::Keyboard : Family::PlayStation);
    return family == Family::Keyboard ? family : gPromptStyle.value_or(family);
}

static bool glyphMaterial(const fsw::prompts::Place& place, fsw::render::Material2D* m, float uv[4]) {
    const Atlas& atlas = gAtlases[int(place.atlas)];
    if (!atlas.texture && gLoader) {
        std::vector<uint8_t> pixels;
        int width = 0, height = 0;
        if (gLoader(place.atlas, &pixels, &width, &height)) SetPromptAtlas(place.atlas, pixels, width, height);
    }
    const int x = place.x, y = place.y;
    if (!atlas.texture || x + kGlyph > atlas.width || y + kGlyph > atlas.height) return false;
    *m = fsw::render::Material2D{};
    m->texture = atlas.texture;
    m->texWidth = atlas.width;
    m->texHeight = atlas.height;
    m->texFunc = fsw::render::TexFunc::Modulate;
    m->texAlpha = true;
    uv[0] = float(x) / float(atlas.width), uv[1] = float(y) / float(atlas.height);
    uv[2] = float(x + kGlyph) / float(atlas.width), uv[3] = float(y + kGlyph) / float(atlas.height);
    return true;
}

// The Vita's stand-ins: R2 / L2 are the GPS / REPORT touch icons themselves (the coloured prompt cells 4 / 5 of
// vita-touch-icons.png, ui/vita_touch.h), L3 the rear touchpad (the Facing tap); R3 and a stand-in that is switched
// off have no picture.
static bool vitaMaterial(PadPrompt button, fsw::render::Material2D* m, float uv[4]) {
    using namespace fsw::input;
    if (const auto place = fsw::prompts::padPlace(Family::Vita, button)) return glyphMaterial(*place, m, uv);
    const uint16_t bit = button == PadPrompt::LT ? kL2 : button == PadPrompt::RT ? kR2
                       : button == PadPrompt::LSPress ? kL3 : kR3;
    const auto place = fsw::vita::touchPlace(bit);
    if (place == fsw::vita::TouchPlace::Rear)
        return glyphMaterial(fsw::prompts::vitaPlace(fsw::prompts::kVitaRear), m, uv);
    if (place == fsw::vita::TouchPlace::None) return false;
    const XBSurfaceRef* icons = OurArtSurface(OurArt::VitaTouchIcons);
    if (!icons || icons->width <= 0 || icons->height <= 0) return false;
    constexpr int kCell = 64;  // tools/ui-art/vita_touch_icons.py
    const int x = (place == fsw::vita::TouchPlace::Gps ? 4 : 5) * kCell;
    *m = icons->material;
    m->texFunc = fsw::render::TexFunc::Modulate;
    m->texAlpha = true;
    uv[0] = float(x) / float(icons->width), uv[1] = 0;
    uv[2] = float(x + kCell) / float(icons->width), uv[3] = float(kCell) / float(icons->height);
    return true;
}

bool KeycapMaterial(int cell, fsw::render::Material2D* m, float uv[4]) {
    return cell >= 0 && glyphMaterial(fsw::prompts::cellPlace(Family::Keyboard, cell), m, uv);
}

PadPrompt BoundPrompt(PadPrompt button) {
    // a rebound controller (Options > Controls > Controller): the glyph of the button the player presses; the view's
    // own player in split screen (each pad has its own map)
    return fsw::prompts::boundPrompt(ViewButtonMap(), button);
}

Family PadFamily() {
    const Family family = PromptFamily();
    return family == Family::Keyboard ? gPromptStyle.value_or(gLastPad) : family;
}

static bool padMaterial(PadPrompt button, fsw::render::Material2D* m, float uv[4]) {
    const Family family = PadFamily();
    if (family == Family::Vita) return vitaMaterial(button, m, uv);
    return glyphMaterial(fsw::prompts::cellPlace(family, int(button)), m, uv);
}

bool PadPromptMaterial(PadPrompt button, fsw::render::Material2D* m, float uv[4]) {
    // (a lesson action without a PC binding still needs a controller glyph)
    return padMaterial(BoundPrompt(button), m, uv);
}

bool PadButtonMaterial(uint16_t bit, fsw::render::Material2D* m, float uv[4]) {
    const auto prompt = fsw::prompts::promptOf(bit);
    return prompt && padMaterial(*prompt, m, uv);
}

uint32_t TypingField() { return OpenField(gMenuInputBlocked ? nullptr : MenuManager()->GetCurrMenu()); }

fsw::keyboard::Field ScreenField() {
    using fsw::keyboard::Kind;
    fsw::keyboard::Field field;
    field.asked = gFieldTaps;
    const CUIMenu* m = MenuManager()->GetCurrMenu();
    if (!HasField(m) || gOutW <= 0 || gOutH <= 0) return field;
    const auto* grid = GridField(m);
    field.kind = !grid ? Kind::Text : grid->masked ? Kind::Password : Kind::Name;
    const Box b = TextLine(m);
    const auto l = fsw::render::ComputeFrameLayout(gOutW, gOutH);
    const auto window = [&](float x, float y) {  // (WindowToUi the other way)
        const FramePoint f = ProjectUi(x, y);
        return Vec2{((f.x - fsw::render::kFrameWidth * 0.5f) * l.scaleX + l.centreX) * float(gWinW) / float(gOutW),
                    ((f.y - fsw::render::kFrameHeight * 0.5f) * l.scaleY + l.centreY) * float(gWinH) / float(gOutH)};
    };
    const Vec2 from = window(b.x, b.y), to = window(b.x + b.w, b.y + b.h);
    field.x = int(from.x), field.y = int(from.y);
    field.w = int(to.x - from.x), field.h = int(to.y - from.y);
    return field;
}

void SetScreenKeyboard(bool open) { gScreenKeyboard = open; }
bool ScreenKeyboard() { return gScreenKeyboard; }

void SetTyped(std::u32string text) { gTyped += text; }

void Update(const CUIMenu* menuBefore, bool enabled) {
    if (!gHaveFrame) return;
    const fsw::input::InputFrame f = gFrame;
    const fsw::input::InputFrame was = gHavePrev ? gPrev : f;
    gPrev = f;
    gHavePrev = true;
    CUIMenu* m = MenuManager()->GetCurrMenu();
    if (!enabled || !m || gMenuInputBlocked) {
        gEnterA = gPressedA = false;
        gLegendDown = -1;
        return;
    }
    const bool sameMenu = m == menuBefore;
    Keyboard(m, f.kbm, was.kbm, sameMenu);
    if (MenuManager()->GetCurrMenu() != m) return;

    const fsw::input::KbmState &k = f.kbm, &pk = was.kbm;
    if (gWinW <= 0 || gWinH <= 0 || gOutW <= 0 || gOutH <= 0) return;
    const Vec2 p = WindowToUi(float(k.mouseX), float(k.mouseY), gWinW, gWinH, gOutW, gOutH);
    if (gTouchMenus) {
        if (fsw::stereo::enabled) {
            const auto& ray=fsw::xr::menuRay;
            if (ray.cancel || !sameMenu || !ray.visible) { gDrag={}; return; }
            if (!ray.down && !gDrag.down && m->LegendAt(p)<0)
                if (auto* control=ControlAt(m,p)) Hover(m,control,p,true);
        }
        TouchMenu(m, k, pk, p, sameMenu);
        return;
    }
    // the legend's buttons are drawn over the menu's controls: the mouse on one does not reach a control below
    const int legend = ButtonLegend() && sameMenu ? m->LegendAt(p) : -1;
    CUIControl* under = legend >= 0 ? nullptr : ControlAt(m, p);
    const bool moved = k.mouseX != pk.mouseX || k.mouseY != pk.mouseY;
    const uint32_t down = k.mouseButtons & ~pk.mouseButtons, up = pk.mouseButtons & ~k.mouseButtons;
    if (down & kMouseLeft) gGrabbed = under ? under->crc : 0, gGrabbedAt = p;
    else if (!(k.mouseButtons & kMouseLeft) || !sameMenu) gGrabbed = 0;
    else if (moved && gGrabbed && m->Focus() && m->Focus()->crc == gGrabbed && m->Focus()->PointerDrag(gGrabbedAt, p)) return;
    if (moved && under && sameMenu) Hover(m, under, p);
    if ((up & kMouseLeft) && gPressedA) {
        gPressedA = false;
        if (m->Focus() && m->Focus()->crc == gPressedControl) Send(kMsgAUp);
    }
    if (!sameMenu || gLegendMenu != m) gLegendDown = -1;
    if (!sameMenu) return;
    if (up & kMouseLeft) {
        // a legend button acts when the left button is released on the one it went down on
        const int chosen = gLegendDown;
        gLegendDown = -1;
        if (chosen >= 0 && chosen == legend) {
            ActivateLegend(m, chosen);
            return;
        }
    }
    if ((down & kMouseLeft) && legend >= 0) gLegendDown = legend, gLegendMenu = m;
    else if ((down & kMouseLeft) && m->HitBack(p)) Send(kMsgBack), Send(kMsgBackUp);
    else if ((down & kMouseLeft) && TapField(m, p)) return;
    else if (down & kMouseLeft) Click(m, under, p);
    else if (down & kMouseRight) Send(kMsgBack), Send(kMsgBackUp);
    else if (const int wheel = k.wheel - pk.wheel; wheel != 0) {
        if (m->Focus() && m->Focus()->PointerScroll(wheel)) return;
        const bool step = Stepper(m->Focus());
        for (int i = 0; i < std::abs(wheel) && MenuManager()->GetCurrMenu() == m; ++i)
            Send(step ? (wheel > 0 ? kMsgRight : kMsgLeft) : (wheel > 0 ? kMsgUp : kMsgDown));
    }
}

namespace {
void drawKey(int key, PadPrompt button, Vec2 pos, float width, float height, uint32_t colour) {
    fsw::render::Material2D mat;
    float uv[4];
    if (PromptFamily() == Family::Keyboard) {
        if (!KeycapMaterial(key, &mat, uv)) return;
    } else if (!PadPromptMaterial(button, &mat, uv)) return;
    // PAL glyphs occupy 36 of 64 texels. Kenney glyphs occupy 96 of 112.
    constexpr float scale = (36.f / 64.f) * (kGlyph / 96.f);
    const float x = pos.x + width * (1 - scale) * .5f, y = pos.y + height * (1 - scale) * .5f;
    width *= scale;
    height *= scale;
    const QuadCorner q[4] = {{x, y, uv[0], uv[1]}, {x, y + height, uv[0], uv[3]},
                             {x + width, y + height, uv[2], uv[3]}, {x + width, y, uv[2], uv[1]}};
    DrawQuad(&mat, q, colour);
}
}  // namespace

void DrawLegendKey(int i, Vec2 pos, float width, float height, uint32_t colour) {
    if (i < 0 || i >= 4) return;
    constexpr PadPrompt buttons[] = {PadPrompt::South, PadPrompt::North, PadPrompt::West, PadPrompt::East};
    drawKey(KeyOf(i).cell, buttons[i], pos, width, height, colour);  // Return, Escape, Q, Backspace
}

void DrawShoulderKey(bool right, Vec2 pos, float width, float height, uint32_t colour) {
    // the keyboard's pad 0 has L1 on '1' and R1 on '3' (platform/pad.cpp)
    drawKey(KeyOf(right ? 5 : 4).cell, right ? PadPrompt::RB : PadPrompt::LB, pos, width, height, colour);
}

// The theatre is a single composition quad. Its cropped 4:3 rectangle
// uses the same coordinates as WindowToUi, including on tall eye images.
void DrawMenuRay() {
    using namespace fsw;
    auto* list=DrawList();
    const auto& ray=xr::menuRay;
    if (!list || !stereo::enabled || !gTouchMenus || !ray.visible) return;
    render::Material2D ink;
    ink.space=render::Space2D::Frame;
    std::vector<Font::Vertex> v;
    const auto draw=[&](scene::Vec3 hit,scene::Vec3 from,bool leads) {
        const float x=hit.x*640, y=hit.y*448, dx=from.x*640-x, dy=from.y*448-y, d=std::hypot(dx,dy);
        const uint32_t light=!leads ? 0x80a08a60 : ray.down ? 0xff69ffd4 : 0xffffcc61;
        if (d>6 && leads) {
            float reach=std::min(1.f,180.f/d);
            float u=-dy/d, w=dx/d;
            Font::Vertex a{x+u,y+w,light,0,0}, b{x-u,y-w,light,0,0};
            Font::Vertex c{x+dx*reach-u,y+dy*reach-w,0x12ffdc81,0,0};
            Font::Vertex e{x+dx*reach+u,y+dy*reach+w,0x12ffdc81,0,0};
            v.insert(v.end(),{a,b,c,c,e,a});
        }
        auto disc=[&](float radius,uint32_t colour) {
            for (int i=0;i<24;++i) {
                v.push_back({x,y,colour,0,0});
                for (int j:{i,i+1}) {
                    float theta=j*6.2831853f/24;
                    v.push_back({x+radius*std::cos(theta),y+radius*std::sin(theta),colour,0,0});
                }
            }
        };
        disc(6,leads ? 0xe010171b : 0x7010171b);
        disc(4.5f,light);
        if (!leads || !ray.down) disc(2.5f,leads ? 0xff222222 : 0x80222222);
    };
    // The other hand's: a pinch of it takes over.
    const int other=1-ray.side;
    if (const auto& b=ray.beam[other]; b.seen && !b.asleep && !b.past) draw(b.hit,b.origin,false);
    draw(ray.hit,ray.origin,true);
    render::DrawTriangles2D(*list,ink,v.data(),v.size());
}

const char16_t* VrLegend(int index) {
    // Input::Update swaps the shell's two face messages.
    if (index==1 || index==3)
        return (index==1)==bool(g_IsInShell) ? (fsw::xr::indexButtons ? u"L-B" : u"Y") :
               fsw::xr::indexButtons ? u"R-B" : u"B";
    if (index==0) return u"R Trig";
    if (index==2) return fsw::xr::indexButtons ? u"R-A" : u"A";
    if (index==4) return u"L Trig";
    return fsw::xr::indexButtons ? u"L-A" : u"X";
}

bool ButtonLegend() { return fsw::stereo::enabled || gTouchMenus || PromptFamily() == Family::Keyboard; }

// The menu bindings are fixed: left activates, right backs out.
int LegendMouseKeycap(int i) { return gRebindLegend ? -1 : i == 0 ? 5 : i == 1 ? 49 : -1; }
int LegendKeycap(int i) {
    if (gRebindLegend && i == 2) return 81;  // Delete
    return i >= 0 && i < 6 ? KeyOf(i).cell : -1;
}
void SetRebindLegend(bool on) { gRebindLegend = on; }

LegendLook LegendButtonLook(const CUIMenu* m, int i) {
    float x, y, w, h;
    if (!m || !m->LegendRect(i, &x, &y, &w, &h)) return LegendLook::Plain;
    if (gTouchMenus) {
        if (fsw::stereo::enabled && fsw::xr::menuRay.visible && m==MenuManager()->GetCurrMenu() &&
            Inside(WindowToUi(float(gFrame.kbm.mouseX),float(gFrame.kbm.mouseY),gWinW,gWinH,gOutW,gOutH),x,y,w,h))
            return fsw::xr::menuRay.down ? LegendLook::Pressed : LegendLook::Hovered;
        Vec2 f;
        return TouchPointerDown(&f) && Inside(f, x, y, w, h) ? LegendLook::Pressed : LegendLook::Plain;
    }
    if (!gHaveFrame || (gMenuInputBlocked && !gRebindLegend) || MenuManager()->GetCurrMenu() != m) return LegendLook::Plain;
    if (!gRebindLegend)
        for (int code : KeyOf(i).scancodes)
            if (code && gFrame.kbm.key(code)) return LegendLook::Pressed;
    if (gWinW <= 0 || gWinH <= 0 || gOutW <= 0 || gOutH <= 0) return LegendLook::Plain;
    const Vec2 p = WindowToUi(float(gFrame.kbm.mouseX), float(gFrame.kbm.mouseY), gWinW, gWinH, gOutW, gOutH);
    if (!Inside(p, x, y, w, h)) return LegendLook::Plain;
    if (gLegendDown < 0) return (gFrame.kbm.mouseButtons & kMouseLeft) ? LegendLook::Plain : LegendLook::Hovered;
    return gLegendDown == i && gLegendMenu == m ? LegendLook::Pressed : LegendLook::Plain;
}

void SetTouchMenus(bool on) {
    if (!on) gDrag = {};
    gTouchMenus = on;
}

bool TouchMenus() { return gTouchMenus; }

// A headset's pinch or trigger, pointing at a place of the window: whether it is a finger there. With nothing to choose from (the
// title page, a film) it is one wherever it points. Else a hand has to point at the screen (`on`), and a trigger is the
// button for the chosen control unless there is something to press where it points.
bool TakesFinger(float x, float y, int winW, int winH, int outW, int outH, bool hand, bool on) {
    CUIMenu* m = MenuManager()->GetCurrMenu();
    if (!m || !Focusable(m->Focus())) return true;
    if (!on || hand) return on;
    const Vec2 p = WindowToUi(x, y, winW, winH, outW, outH);
    return m->LegendAt(p) >= 0 || ControlAt(m, p);
}

bool TouchPointerDown(Vec2* p) {
    if (!gTouchMenus || !gDrag.down || gDrag.dragged) return false;
    *p = gDrag.start;
    return true;
}

Device LastDevice() { return PromptFamily() == Family::Keyboard ? Device::Keyboard : Device::Pad; }

}  // namespace ui::kbm
