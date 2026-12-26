#include "ui/bind_menu.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "game/hud_widgets.h"
#include "game/kbm_bindings.h"
#include "interface/crc.h"
#include "interface/location_table.h"
#include "main/level.h"
#include "main/location.h"
#include "main/menu_text.h"
#include "ui/display_menu.h"
#include "ui/our_art.h"
#include "ui/shell.h"
#include "ui/ui_kbm.h"
#include "ui/ui_menu.h"

namespace ui {
#ifndef __vita__
namespace {
namespace keys = fsw::game::kbm;
using fsw::input::ButtonMap;

std::u16string text(const char* key) {
    const char16_t* found = fsw::menutext::Find(CalcStrCRC(key));
    return found ? found : LocationFromUtf8(key);
}

std::u16string fill(const char* key, const std::u16string& first, const std::u16string& second = {}) {
    std::u16string out;
    const std::u16string pattern = text(key);
    for (size_t i = 0; i < pattern.size(); ++i) {
        if (pattern[i] == u'%' && i + 1 < pattern.size() && (pattern[i + 1] == u'1' || pattern[i + 1] == u'2'))
            out += pattern[++i] == u'1' ? first : second;
        else out += pattern[i];
    }
    return out;
}

std::u16string number(int value) { return LocationFromUtf8(std::to_string(value)); }

// A key's full name (status line, keycaps without a picture).
std::u16string keyName(int key) {
    if (key > keys::kMouseBase + 3 && key <= keys::kMouseBase + 8) return fill("menu.port.key.mouse", number(key - keys::kMouseBase));
    const std::string name = keys::KeyName(key), label = keys::KeyLabel(key);
    if (label.starts_with("Num ")) return fill("menu.port.key.num", LocationFromUtf8(label.substr(4)));
    const char16_t* found = fsw::menutext::Find(CalcStrCRC(("menu.port.key." + name).c_str()));
    return found ? found : LocationFromUtf8(label);
}

struct Entry {
    const char* label;  // text key
    int id;             // Command, ButtonMap index or mouse setting; kHeading
};
constexpr int kHeading = -1;
constexpr int kSetting = 1000;  // + the row of keys::AdjustMouse

constexpr Entry kKeyRows[] = {
    {"menu.port.bind.group.mouse", kHeading},
    {"menu.port.bind.cameraspeed", kSetting}, {"menu.port.bind.cursorspeed", kSetting + 1},
    {"menu.port.bind.invert", kSetting + 2},
    {"menu.Shell.Keyboard.Orders", kHeading},
    {"menu.shell.Keyboard.Action", keys::kActionButton}, {"menu.shell.Keyboard.Cancel", keys::kCancel},
    {"menu.shell.Keyboard.MovementCursor", keys::kMovementCursor}, {"menu.shell.Keyboard.TakeCover", keys::kTakeCover},
    {"menu.shell.Keyboard.Facing", keys::kFacing},
    {"menu.port.bind.group.team", kHeading},
    {"menu.shell.Keyboard.SwitchTeam", keys::kSwitchTeams}, {"menu.shell.Keyboard.TeamLeader", keys::kSelectTL},
    {"menu.port.bind.ar", keys::kSelectAR}, {"menu.shell.Keyboard.Grenadier", keys::kSelectG},
    {"menu.shell.Keyboard.RifleMan", keys::kSelectR},
    {"menu.port.bind.group.weapons", kHeading},
    {"menu.shell.Keyboard.Frag", keys::kFragGrenade}, {"menu.shell.Keyboard.M4203", keys::kM203Grenade},
    {"menu.shell.Keyboard.Smoke", keys::kSmokeGrenade}, {"menu.shell.Keyboard.Indirect", keys::kIndirectFire},
    {"menu.Shell.Keyboard.Camera", kHeading},
    {"menu.port.bind.viewup", keys::kMoveUp}, {"menu.port.bind.viewdown", keys::kMoveDown},
    {"menu.port.bind.viewleft", keys::kMoveLeft}, {"menu.port.bind.viewright", keys::kMoveRight},
    {"menu.shell.Keyboard.Zoom", keys::kZoom}, {"menu.port.bind.zoomin", keys::kZoomIn},
    {"menu.port.bind.zoomout", keys::kZoomOut}, {"menu.InGame.ControllerHelp.SoldierView", keys::kSoldierView},
    {"menu.port.bind.group.radio", kHeading},
    {"menu.shell.Keyboard.GPS", keys::kGps}, {"menu.shell.Keyboard.Reporting", keys::kReporting},
    {"menu.shell.Keyboard.Chat", keys::kChat},
};

// ButtonMap's order: Cross Circle Square Triangle L1 R1 L2 R2 L3 R3 Start Select
constexpr Entry kPadRows[] = {
    {"menu.Shell.Keyboard.Orders", kHeading},
    {"menu.shell.Keyboard.Action", 0}, {"menu.shell.Keyboard.Cancel", 1}, {"menu.port.bind.target", 2},
    {"menu.shell.Keyboard.Facing", 9}, {"menu.port.bind.formation", 8},
    {"menu.port.bind.group.team", kHeading}, {"menu.shell.Keyboard.SwitchTeam", 3},
    {"menu.Shell.Keyboard.Camera", kHeading},
    {"menu.shell.Keyboard.Zoom", 4}, {"menu.InGame.ControllerHelp.SoldierView", 5},
    {"menu.port.bind.group.radio", kHeading},
    {"menu.shell.Keyboard.Reporting", 6}, {"menu.shell.Keyboard.GPS", 7},
    {"menu.port.bind.group.menus", kHeading},
    {"menu.InGame.ControllerHelp.Pause", 10}, {"menu.port.bind.select", 11},
};

// The page, in UI units (640 x 480)
constexpr float kPanelX = 44.8f, kPanelY = 67.2f, kPanelW = 550.4f, kPanelH = 324;
constexpr float kLabelX = 55, kLabelW = 204, kCellsX = 265, kCellsW = 307, kGap = 4;
constexpr float kBarX = 578, kBarW = 9;
constexpr float kHeaderY = 71, kRowsY = 91, kRowsH = 252, kStatusY = 347;
constexpr int kRows = 12, kTouchRows = 7;

// The front end's colours: the headings' cream, the options' grey and white, the button art's gold
constexpr uint32_t kCream = 0xfffae6a0, kGrey = 0xffcecece, kWhite = 0xffffffff, kDim = 0xff7a7a70;
constexpr uint32_t kGold = 0xff8c7a2c, kEdge = 0xff4e4720, kCell = 0xb0100c08, kInk = 0xff181410, kCap = 0xffe4e0cc, kShade = 0x98000000;
constexpr uint32_t kWarning = 0xffffa23c;

constexpr uint32_t kWaitMs = 10000, kFirstRepeatMs = 400, kRepeatMs = 90, kSaveMs = 250;

void fillRect(float x, float y, float w, float h, uint32_t colour) {
    const QuadCorner q[4] = {{x, y, 0, 0}, {x, y + h, 0, 0}, {x + w, y + h, 0, 0}, {x + w, y, 0, 0}};
    DrawQuad(nullptr, q, colour);
}

void frameRect(float x, float y, float w, float h, float t, uint32_t colour) {
    fillRect(x, y, w, t, colour);
    fillRect(x, y + h - t, w, t, colour);
    fillRect(x, y + t, t, h - 2 * t, colour);
    fillRect(x + w - t, y + t, t, h - 2 * t, colour);
}

FontRef tableFont() { return FontSysGetFont(CalcStrCRC("OCRAEXT12")); }

float textWidth(const std::u16string& s, float scale) {
    const FontRef f = tableFont();
    return f.font ? float(TextWidth(*f.font, s.c_str())) * scale : 0;
}

// One line in a box, centred in height; a line wider than the box is drawn narrower.
void drawLine(const std::u16string& s, float x, float y, float w, float h, uint32_t justify, uint32_t colour, float scale) {
    const FontRef f = tableFont();
    if (!f.font || s.empty()) return;
    const float wide = textWidth(s, scale), fit = wide > w ? w / wide : 1;
    const float left = justify == kJustifyCenter ? x + (w - wide * fit) * .5f : justify == kJustifyRight ? x + w - wide * fit : x;
    DrawText(f, scale * fit, scale, 0, left, y + (h - scale * float(f.font->headerByte(5))) * .5f, s.c_str(), s.size(), colour);
}

struct Art : CUIIcon3D {
    explicit Art(OurArt art) { m_surface = OurArtSurface(art); }
};

void drawArt(CUIIcon3D& art, float x, float y, float w, float h) {
    art.SetPos({x, y});
    art.width = w, art.height = h;
    art.Submit(false, false, false);
}

struct BindGrid;
BindGrid* gOpen = nullptr;     // the page on the menu stack
BindGrid* gWaiting = nullptr;  // the page whose selected cell waits

struct BindGrid : CUIButton {
    bool pad = false;
    std::vector<Entry> rows;
    int row = 0, column = 0, first = 0;
    std::u16string status, detail;
    bool warning = false;
    int warnedCommand = -1, warnedColumn = -1;  // the command a message names, and its changed cell
    uint32_t since = 0;          // the wait's start
    int held = 0;                // the held direction's message (0 none), and when it repeats
    uint32_t repeatAt = 0;
    bool unsaved = false;
    uint32_t changedAt = 0;
    Vec2 dragFrom{-1, -1};
    int dragFirst = 0;
    mutable CUIIcon3D focusArt;  // (the level's own picture: loaded with the page)

    explicit BindGrid(bool controller) : CUIButton(CalcStrCRC("CUIButton")), pad(controller) {
        if (pad) rows.assign(std::begin(kPadRows), std::end(kPadRows));
        else rows.assign(std::begin(kKeyRows), std::end(kKeyRows));
        row = 1;
        focusArt.Load("SHELL_Launch_Button_Selected.tga");
        legendBits = pad ? 0xb : 0xf;
        gOpen = this;
    }
    BindGrid(const BindGrid&) = default;
    ~BindGrid() override {
        if (gWaiting == this) gWaiting = nullptr, kbm::SetRebindLegend(false);
        if (gOpen == this) gOpen = nullptr;
    }
    std::unique_ptr<CUIControl> Clone() const override { return std::make_unique<BindGrid>(*this); }

    keys::Bindings& bindings() const { return keys::PlayerBindings(0); }
    int columns() const { return pad ? 2 : keys::kSlots; }
    int visible() const { return kbm::TouchMenus() ? kTouchRows : kRows; }
    float pitch() const { return kRowsH / float(visible()); }
    int count() const { return int(rows.size()); }
    bool setting(int r) const { return rows[size_t(r)].id >= kSetting; }
    bool command(int r) const { return rows[size_t(r)].id >= 0 && !setting(r); }
    bool slider(int r) const { return setting(r) && rows[size_t(r)].id != kSetting + 2; }
    std::u16string label(int r) const { return text(rows[size_t(r)].label); }
    std::u16string labelOf(int id) const {
        for (int r = 0; r < count(); ++r)
            if (rows[size_t(r)].id == id) return label(r);
        return {};
    }
    float cellW() const { return (kCellsW - kGap * float(columns() - 1)) / float(columns()); }
    float cellX(int c) const { return kCellsX + float(c) * (cellW() + kGap); }

    void say(std::u16string line, std::u16string more = {}, bool warn = false, int other = -1, int cell = -1) {
        status = std::move(line);
        detail = std::move(more);
        warning = warn;
        warnedCommand = other, warnedColumn = cell;
    }

    void show(int r) {
        // a group's first row brings its heading along
        const int top = r > 0 && rows[size_t(r - 1)].id == kHeading ? r - 1 : r;
        first = std::clamp(first, r - visible() + 1, top);
        scrollTo(first);
    }
    void scrollTo(int to) { first = std::clamp(to, 0, std::max(0, count() - visible())); }

    void select(int r, int c, bool follow) {
        if (r == row && c == column) return;
        row = r, column = c;
        PlaySound(focusSound);
        say({});
        if (follow) show(row);
    }
    void step(int dir) {
        int r = row;
        do r = (r + count() + dir) % count();
        while (rows[size_t(r)].id == kHeading);
        select(r, column, true);
    }
    void group(int dir) {
        int r = row;
        if (dir < 0) {
            while (rows[size_t(r)].id != kHeading) --r;
            if (r == row - 1) r = (r + count() - 1) % count();  // on the group's first row: the group before
            while (rows[size_t(r)].id != kHeading) --r;
        } else {
            do r = (r + 1) % count();
            while (rows[size_t(r)].id != kHeading);
        }
        select(r + 1, column, true);
        scrollTo(r);
    }

    void changed() {
        unsaved = true;
        changedAt = SysClock();
    }
    void save() {
        if (!unsaved) return;
        unsaved = false;
        if (DisplayOptions().apply) DisplayOptions().apply();
    }

    void adjust(int dir) {
        keys::AdjustMouse(bindings(), rows[size_t(row)].id - kSetting, dir);
        PlaySound(activatedSound);
        changed();
    }
    int* sliderValue(int r, int* top) const {
        const bool camera = rows[size_t(r)].id == kSetting;
        *top = camera ? 254 : 256;
        return camera ? &bindings().cameraSensitivity : &bindings().cursorSensitivity;
    }
    float trackW() const { return cellW() * 2 + kGap; }
    void slideTo(int r, float x) {
        int top;
        int* value = sliderValue(r, &top);
        // the cursor runs over the middle 3/4 of the bar (CUISliderControl::Render)
        const float t = (x - cellX(0) - trackW() * .125f) / (trackW() * .75f);
        const int next = std::clamp(int(std::lround(t * float(top))), 0, top);
        if (next == *value) return;
        *value = next;
        changed();
    }

    void wait() {
        PlaySound(activatedSound);
        gWaiting = this;
        since = SysClock();
        say(fill(pad ? "menu.port.bind.pressbutton" : "menu.port.bind.presskey", label(row)));
        setLegend();
    }
    void clear() {
        if (pad || !command(row)) return;
        const int id = rows[size_t(row)].id;
        if (bindings().keys[size_t(id)][size_t(column)] == keys::kNoKey) return;
        PlaySound(activatedSound);
        bindings().Clear(id, column);
        cleared(id);
        changed();
    }
    void cleared(int id) {
        const bool none = keys::PromptKey(id) == keys::kNoKey;
        say(fill("menu.port.bind.cleared", label(row)), none ? fill("menu.port.bind.nokey", label(row)) : std::u16string(), none, id, column);
    }
    void askDefaults() {
        PlaySound(activatedSound);
        const char* question = !pad ? "menu.port.bind.resetkeys" : column ? "menu.port.bind.resetpad2" : "menu.port.bind.resetpad1";
        UIMessageBox(menu ? headerKey() : 0, CalcStrCRC(question), 0x4c, [] {
            if (gOpen) gOpen->defaults();
        });
    }
    uint32_t headerKey() const { return CalcStrCRC(pad ? "menu.port.bind.titlepad" : "menu.port.bind.titlekeys"); }
    void defaults() {
        if (pad) keys::PlayerButtonMap(column) = {};
        else bindings().Reset();
        say(text("menu.port.bind.restored"));
        changed();
        save();
    }

    void finish(int value, bool cancel) {
        gWaiting = nullptr;
        setLegend();
        const int id = rows[size_t(row)].id;
        if (cancel) {
            say({});
            return;
        }
        PlaySound(activatedSound);
        if (pad) {
            auto& map = keys::PlayerButtonMap(column);
            const int moved = map.bind(id, uint16_t(value));
            const auto name = [&](int i) { return kbm::PadButtonLabel(kbm::PadFamily(), map.source[size_t(i)]); };
            if (moved >= 0) say(fill("menu.port.bind.taken", name(id), labelOf(moved)),
                                fill("menu.port.bind.now", labelOf(moved), name(moved)), true, moved, column);
            else say(label(row) + u": " + name(id));
        } else if (value == keys::kNoKey) {
            bindings().Clear(id, column);
            cleared(id);
        } else {
            const auto before = bindings();
            const int moved = bindings().Bind(id, column, value);
            if (moved >= 0) {
                std::u16string more;
                int cell = -1;
                for (int s = 0; s < keys::kSlots; ++s) {
                    const int now = bindings().keys[size_t(moved)][size_t(s)];
                    if (now == before.keys[size_t(moved)][size_t(s)]) continue;
                    cell = s;
                    if (now != keys::kNoKey)
                        more = fill("menu.port.bind.now", labelOf(moved), keyName(now));
                }
                if (keys::PromptKey(moved) == keys::kNoKey) more = fill("menu.port.bind.nokey", labelOf(moved));
                say(fill("menu.port.bind.taken", keyName(value), labelOf(moved)), more, true, moved, cell);
            } else say(label(row) + u": " + keyName(value));
        }
        changed();
        save();
    }

    void setLegend() const {
        if (!menu) return;
        const bool waiting = gWaiting == this;
        menu->legendText[0] = CalcStrCRC("menu.globals.Change");
        menu->legendText[1] = CalcStrCRC(waiting ? "menu.Globals.Cancel" : "menu.Globals.Back");
        menu->legendText[2] = CalcStrCRC("menu.port.bind.clear");
        menu->legendText[3] = CalcStrCRC("menu.port.bind.defaults");
        menu->legendOff = waiting ? pad ? 0xd : 0x9 : pad ? 0x4 : 0;
        kbm::SetRebindLegend(waiting);
    }

    bool ProcessMessage(const CUIMessage& m) override {
        if (gWaiting == this) return m.msg != kMsgBack && m.msg != kMsgBackUp;
        switch (m.msg) {
        case kMsgUp: case kMsgDown: case kMsgLeft: case kMsgRight:
            held = m.msg;
            repeatAt = SysClock() + kFirstRepeatMs;
            move(m.msg);
            return true;
        case kMsgA:
            if (command(row)) wait();
            else if (!slider(row)) adjust(1);
            return true;
        case kMsgX: clear(); return true;
        case kMsgY: askDefaults(); return true;
        case kMsgL1: group(-1); return true;
        case kMsgR1: group(1); return true;
        case kMsgFocus: focused = true; return true;  // (the page's only control: no focus sound as it opens)
        case kMsgUnfocus: focused = false; save(); return true;
        case kMsgRefresh: return true;
        default: return CUIButton::ProcessMessage(m);
        }
    }
    void move(int msg) {
        if (msg == kMsgUp || msg == kMsgDown) step(msg == kMsgUp ? -1 : 1);
        else if (setting(row)) adjust(msg == kMsgLeft ? -1 : 1);
        else select(row, (column + columns() + (msg == kMsgLeft ? -1 : 1)) % columns(), true);
    }

    void Update(uint32_t ms) override {
        CUIButton::Update(ms);
        const uint32_t now = SysClock();
        if (held) {
            // the menus only send a direction's press: a held one repeats here
            if (MenuManager()->GetCurrMenu() != menu || gWaiting || !UIInputManager()->Held(held)) held = 0;
            else if (int32_t(now - repeatAt) >= 0) {
                repeatAt = now + kRepeatMs;
                move(held);
            }
        }
        if (unsaved && now - changedAt >= kSaveMs) save();
        scrollTo(first);
    }

    // The row and cell at a point (false: none); a setting's cells are one.
    bool at(Vec2 p, int* r, int* c) const {
        if (p.y < kRowsY || p.y >= kRowsY + kRowsH || p.x < kLabelX || p.x >= kCellsX + kCellsW) return false;
        *r = first + int((p.y - kRowsY) / pitch());
        if (*r >= count() || rows[size_t(*r)].id == kHeading) return false;
        *c = p.x < kCellsX || setting(*r) ? column : std::min(int((p.x - kCellsX) / (cellW() + kGap)), columns() - 1);
        return true;
    }
    bool onBar(Vec2 p) const { return p.x >= kBarX - 4 && p.x < kBarX + kBarW + 8 && p.y >= kRowsY && p.y < kRowsY + kRowsH; }

    bool PointerOver(Vec2 p) override {
        int r, c;
        if (at(p, &r, &c)) select(r, c, false);
        return true;
    }
    bool PointerDown(Vec2 p) override {
        int r, c;
        if (onBar(p)) return PointerDrag(p, p);
        if (!at(p, &r, &c)) return true;
        if (slider(r)) {
            if (p.x >= cellX(0) && p.x < cellX(0) + trackW()) slideTo(r, p.x), PlaySound(activatedSound);
        } else if (setting(r)) {
            if (p.x >= kCellsX) adjust(p.x < kCellsX + kCellsW * .5f ? -1 : 1);
        } else if (p.x >= kCellsX) wait();
        return true;
    }
    bool PointerDrag(Vec2 from, Vec2 p) override {
        if (from.x != dragFrom.x || from.y != dragFrom.y) dragFrom = from, dragFirst = first;
        int r, c;
        if (onBar(from)) {
            const float size = float(visible()) / float(count());
            scrollTo(int(std::lround(((p.y - kRowsY) / kRowsH - size * .5f) * float(count()))));
        } else if (kbm::TouchMenus() && std::abs(p.y - from.y) > std::abs(p.x - from.x)) {
            scrollTo(dragFirst + int(std::lround((from.y - p.y) / pitch())));
        } else if (first == dragFirst && at(from, &r, &c) && slider(r) && from.x >= cellX(0)) {
            slideTo(r, p.x);
        }
        keepSelection();
        return true;
    }
    bool PointerScroll(int notches) override {
        scrollTo(first - notches);
        keepSelection();
        return true;
    }
    // The view moved: the selection stays on a row that is shown.
    void keepSelection() {
        int r = std::clamp(row, first, std::min(first + visible(), count()) - 1);
        if (rows[size_t(r)].id == kHeading) r += r > first ? -1 : 1;
        if (r != row) row = r, say({});
    }

    // ---- drawing ----

    void drawGlyph(const fsw::render::Material2D& m, const float uv[4], float cx, float cy, float size, uint32_t colour) const {
        const float h = size * .5f;
        const QuadCorner q[4] = {{cx - h, cy - h, uv[0], uv[1]}, {cx - h, cy + h, uv[0], uv[3]},
                                 {cx + h, cy + h, uv[2], uv[3]}, {cx + h, cy - h, uv[2], uv[1]}};
        DrawQuad(&m, q, colour);
    }
    // A picture and a word beside it, together in the cell's middle.
    void drawPair(const fsw::render::Material2D& m, const float uv[4], const std::u16string& word, float x, float y, float w,
                  float h, float size, uint32_t colour) const {
        const float scale = .8f, gap = word.empty() ? 0 : 3;
        const float wide = std::min(textWidth(word, scale), w - size - gap - 6);
        const float left = x + (w - size - gap - wide) * .5f;
        drawGlyph(m, uv, left + size * .5f, y + h * .5f, size, colour);
        drawLine(word, left + size + gap, y, wide, h, kJustifyLeft, colour, scale);
    }
    void drawKey(int key, float x, float y, float w, float h, uint32_t colour) const {
        if (key == keys::kNoKey) return fillRect(x + w * .5f - 5, y + h * .5f - .75f, 10, 1.5f, kDim);
        fsw::render::Material2D m;
        float uv[4];
        const float size = std::min(h, 24.f) * 1.1f;
        const bool mouse = key >= keys::kMouseBase;
        const int cell = fsw::game::KeyAtlasCell(key);
        if (mouse && kbm::KeycapMaterial(cell, &m, uv)) {
            const char* names[] = {"menu.port.key.short.left", "menu.port.key.short.middle", "menu.port.key.short.right"};
            const int button = key - keys::kMouseBase;
            const std::u16string word = key == keys::kWheelUp ? text("menu.port.key.short.up") :
                                        key == keys::kWheelDown ? text("menu.port.key.short.down") :
                                        button <= 3 ? text(names[button - 1]) : number(button);
            return drawPair(m, uv, word, x, y, w, h, size, colour);
        }
        // the keys whose picture says everything; the others (Shift, keypad, Space ...) have their name on a cap
        const bool sign = (key >= 4 && key <= 39) || (key >= 58 && key <= 69) || (key >= 79 && key <= 82) ||
                          (key >= 45 && key <= 56);
        if (sign && kbm::KeycapMaterial(cell, &m, uv)) return drawGlyph(m, uv, x + w * .5f, y + h * .5f, size, colour);
        const std::u16string name = keyName(key);
        const float scale = .78f, capH = std::min(h, 24.f) * .8f;
        const float capW = std::min(w - 8, std::max(capH, textWidth(name, scale) + 10));
        const float cx = x + (w - capW) * .5f, cy = y + (h - capH) * .5f;
        fillRect(cx + 1.5f, cy, capW - 3, capH, colour);
        fillRect(cx, cy + 1.5f, 1.5f, capH - 3, colour);
        fillRect(cx + capW - 1.5f, cy + 1.5f, 1.5f, capH - 3, colour);
        if (!AdditivePass()) drawLine(name, cx + 4, cy, capW - 8, capH, kJustifyCenter, kInk, scale);
    }
    void drawButton(uint16_t bit, float x, float y, float w, float h, uint32_t colour) const {
        fsw::render::Material2D m;
        float uv[4];
        const auto name = kbm::PadButtonLabel(kbm::PadFamily(), bit);
        if (kbm::PadButtonMaterial(bit, &m, uv)) drawPair(m, uv, name, x, y, w, h, std::min(h, 26.f) * 1.05f, colour);
        else drawLine(name, x + 4, y, w - 8, h, kJustifyCenter, colour, .85f);
    }

    void drawRow(int r, float y, float h) const {
        static Art track(OurArt::OptionTrack), trackFocus(OurArt::OptionTrackFocus), knob(OurArt::OptionCursor),
            knobFocus(OurArt::OptionCursorFocus), choice(OurArt::OptionSelector), choiceFocus(OurArt::OptionSelectorFocus);
        const bool blink = AdditivePass(), current = r == row && focused, waiting = gWaiting == this;
        if (blink && (r != row || waiting)) return;
        const Entry& e = rows[size_t(r)];
        if (e.id == kHeading) {
            drawLine(label(r), kLabelX, y, kLabelW, h, kJustifyLeft, kCream, .9f);
            const float after = kLabelX + std::min(textWidth(label(r), .9f), kLabelW) + 8;
            return fillRect(after, y + h * .5f, kCellsX + kCellsW - after, 1, kGold);
        }
        const float top = y + 1, high = h - 2;
        if (!blink) {
            if (current) fillRect(kLabelX - 4, top, kLabelW + 8, high, 0x40c8b450);
            const bool warn = warning && warnedCommand == e.id;
            drawLine(label(r), kLabelX + 6, y, kLabelW - 6, h, kJustifyLeft, warn ? kWarning : current ? kWhite : kGrey, .9f);
        }
        const uint32_t ink = current ? kWhite : kGrey;
        if (slider(r)) {
            int most;
            const int value = *sliderValue(r, &most);
            CUIIcon3D &bar = current ? trackFocus : track, &dot = current ? knobFocus : knob;
            drawArt(bar, cellX(0), top, trackW(), high);
            drawArt(dot, cellX(0) + trackW() * (.125f + .75f * float(value) / float(most)), top + high * .25f, trackW() / 25, high * .5f);
            return drawLine(number(value), cellX(2), y, cellW(), h, kJustifyCenter, ink, .85f);
        }
        if (setting(r)) {
            drawArt(current ? choiceFocus : choice, cellX(0), top, kCellsW, high);
            const int invert = bindings().mouseInvertY;
            const char16_t* onOff = fsw::menutext::Tr(invert ? u"On" : u"Off");
            return drawLine(invert < 0 ? text("menu.port.bind.useprofile") : onOff, cellX(0), y, kCellsW, h, kJustifyCenter, ink, .85f);
        }
        for (int c = 0; c < columns(); ++c) {
            const bool chosen = current && c == column;
            if (blink && !chosen) continue;
            const float x = cellX(c), w = cellW();
            const int key = pad ? 0 : bindings().keys[size_t(e.id)][size_t(c)];
            if (chosen) {
                drawArt(focusArt, x - 2, top - 2, w + 4, high + 4);
            } else if (!blink) {
                fillRect(x, top, w, high, kCell);
                const bool shared = !pad && key >= 0 && sharedWith(e.id, key) >= 0;
                frameRect(x, top, w, high, 1, shared || (warning && warnedCommand == e.id && warnedColumn == c) ? kWarning : kEdge);
            }
            const uint32_t cap = chosen ? kWhite : kCap;
            if (chosen && waiting) {
                const uint32_t shade = (SysClock() / 400) % 2 ? kCream : kWhite;
                drawLine(text("menu.port.bind.waiting"), x + 4, y, w - 8, h, kJustifyCenter, shade, .8f);
            }
            else if (pad) drawButton(keys::PlayerButtonMap(c).source[size_t(e.id)], x, top, w, high, cap);
            else drawKey(key, x, top, w, high, cap);
        }
    }

    // Another command with the same key (a hand-edited fsw.ini only: Bind moves a key), -1 none.
    int sharedWith(int id, int key) const {
        for (int c = 0; c < keys::kCommandCount; ++c)
            if (c != id && bindings().Has(c, key)) return c;
        return -1;
    }

    // The two lines under the table.
    void message(std::u16string* line, std::u16string* more, bool* warn) const {
        *line = status, *more = detail, *warn = warning;
        if (gWaiting == this) {
            const uint32_t left = kWaitMs - std::min(kWaitMs, SysClock() - since);
            *more = fill("menu.port.bind.timeout", number(int((left + 999) / 1000)));
            return;
        }
        if (!line->empty()) return;
        if (setting(row)) {
            *line = text("menu.port.bind.hintvalue");
            return;
        }
        *line = text(pad ? "menu.port.bind.hintpad" : "menu.port.bind.hintkeys");
        if (pad) return;
        const int id = rows[size_t(row)].id, key = bindings().keys[size_t(id)][size_t(column)];
        if (const int other = sharedWith(id, key); key >= 0 && other >= 0) {
            *line = fill("menu.port.bind.shared", keyName(key), labelOf(other));
            *warn = true;
        } else if (keys::PromptKey(id) == keys::kNoKey) {
            *line = fill("menu.port.bind.nokey", label(row));
            *warn = true;
        }
    }

    void Render() override {
        if (HiddenOrBlinkOff()) return;
        const float h = pitch();
        if (!AdditivePass()) {
            drawLine(text("menu.port.bind.command"), kLabelX, kHeaderY, kLabelW, 18, kJustifyLeft, kCream, .85f);
            for (int c = 0; c < columns(); ++c) {
                const std::u16string title = pad ? std::u16string(fsw::menutext::Tr(c ? u"Player 2" : u"Player 1")) :
                                                   fill("menu.port.bind.key", number(c + 1));
                drawLine(title, cellX(c), kHeaderY, cellW(), 18, kJustifyCenter, kCream, .85f);
            }
            fillRect(kLabelX - 4, kRowsY - 2, kCellsX + kCellsW - kLabelX + 4, 1, kGold);
        }
        for (int i = 0; i < visible() && first + i < count(); ++i) drawRow(first + i, kRowsY + float(i) * h, h);
        if (AdditivePass()) return;
        if (gWaiting == this) {  // the other rows step back while a key is awaited
            const float top = kRowsY + float(row - first) * h, end = kRowsY + float(std::min(visible(), count())) * h;
            fillRect(kLabelX - 4, kRowsY, kCellsX + kCellsW - kLabelX + 4, top - kRowsY, kShade);
            fillRect(kLabelX - 4, top + h, kCellsX + kCellsW - kLabelX + 4, end - top - h, kShade);
        }
        if (count() > visible()) {
            fillRect(kBarX, kRowsY, kBarW, kRowsH, kCell);
            frameRect(kBarX, kRowsY, kBarW, kRowsH, 1, kEdge);
            const float unit = (kRowsH - 4) / float(count());
            fillRect(kBarX + 2, kRowsY + 2 + unit * float(first), kBarW - 4, unit * float(visible()), 0xffc8b450);
        }
        std::u16string line, more;
        bool warn = false;
        message(&line, &more, &warn);
        fillRect(kLabelX - 4, kStatusY - 2, kCellsX + kCellsW - kLabelX + 4, 1, kGold);
        const float wide = kBarX + kBarW - kLabelX;
        const uint32_t ink = warn ? kWarning : gWaiting == this ? kWhite : kGrey;
        drawLine(line, kLabelX, kStatusY + 1, wide, 20, kJustifyCenter, ink, .85f);
        drawLine(more, kLabelX, kStatusY + 20, wide, 20, kJustifyCenter, ink, .85f);
    }
};

template<class T, class... Args>
T& put(CUIMenu& menu, const char* name, float x, float y, float w, float h, Args... args) {
    auto p = std::make_unique<T>(args...);
    auto& c = *p;
    c.menu = &menu;
    c.crc = CalcStrCRC(name);
    c.xPos = x / kScreenW, c.yPos = y / kScreenH;
    c.SetPos(c.xPos, c.yPos);
    c.width = w, c.height = h;
    menu.controls.emplace_back(c.crc, std::move(p));
    return c;
}

void open(bool pad) {
    if (!MenuManager()->GetCurrMenu()) return;
    auto menu = std::make_shared<CUIMenu>(CalcStrCRC(pad ? "PadMenu" : "KeyboardMenu"));
    menu->backMenu = MenuManager()->GetCurrMenu()->Crc();
    menu->legend[0] = {.15f, .865f}, menu->legend[1] = {.55f, .865f};
    menu->legend[2] = {.15f, .815f}, menu->legend[3] = {.55f, .815f};
    const uint32_t image = CalcStrCRC("CUIImageControl");
    for (const char* art : {"SHELL_MM_BUTTON_PAD.tga", "SHELL_DEPLOY_HIGHLIGHT.tga"}) {
        auto& c = put<CUIImageControl>(*menu, art, kPanelX, kPanelY, kPanelW, kPanelH, image);
        c.overrideHDTV = true;
        c.icon.Load(art);
    }
    auto& header = put<CUIStaticControl>(*menu, "Header", 0, kPanelY - 34, kScreenW, 30, CalcStrCRC("CUIStaticControl"));
    header.font = CalcStrCRC("OCRAEXT14");
    header.justify = kJustifyCenter;
    header.textColor = kWhite;
    auto& grid = put<BindGrid>(*menu, "Bindings", kPanelX, kPanelY, kPanelW, kPanelH, pad);
    header.textCRC = grid.headerKey();
    grid.setLegend();
    menu->defaultControl = grid.crc;
    menu->SetFocusControl(&grid);
    MenuManager()->LaunchMenu(menu->Crc(), 0, 0, 1, menu);
}
}  // namespace

void OpenKeyboardMenu() { open(false); }
void OpenControllerMenu() { open(true); }

int RebindWaiting() { return gWaiting ? gWaiting->pad ? 2 : 1 : 0; }

void FinishRebind(int value, bool cancel) {
    if (gWaiting) gWaiting->finish(value, cancel);
}

bool RebindFrame(const fsw::input::InputFrame& in, uint16_t physical, int winW, int winH, int outW, int outH) {
    using namespace fsw::input;
    static uint16_t wasPhysical = 0;
    static KbmState was;
    const KbmState &k = in.kbm, before = was;
    const uint16_t edges = physical & ~wasPhysical;
    wasPhysical = physical;
    was = k;
    if (!gWaiting) return false;
    if (MenuManager()->GetCurrMenu() != gWaiting->menu || SysClock() - gWaiting->since >= kWaitMs) {
        FinishRebind(0, true);
        return true;
    }
    constexpr int kEscape = 41, kBackspace = 42, kDelete = 76;
    const bool keyboard = !gWaiting->pad;
    // the page's own Cancel and Clear buttons, and with a finger nothing but them
    const uint32_t down = k.mouseButtons & ~before.mouseButtons;
    if (down) {
        const bool touch = kbm::TouchMenus();
        const int legend = kbm::ButtonLegend() && winW > 0 && winH > 0 && outW > 0 && outH > 0
            ? gWaiting->menu->LegendAt(kbm::WindowToUi(float(k.mouseX), float(k.mouseY), winW, winH, outW, outH)) : -1;
        if (legend == 2) FinishRebind(keys::kNoKey);
        else if (legend == 1 || !keyboard) FinishRebind(0, true);
        if (legend >= 0 || touch || !gWaiting) return true;
    }
    int key = keys::kNoKey;
    for (int code = 1; code < keys::kMouseBase && key == keys::kNoKey; ++code)
        if (k.key(code) && !before.key(code)) key = code;
    if (key == kEscape) {
        FinishRebind(0, true);
        return true;
    }
    if (keyboard) {
        for (int b = 1; b <= 8 && key == keys::kNoKey; ++b)
            if (down & (1u << b)) key = keys::kMouseBase + b;
        if (key == keys::kNoKey && k.wheel != before.wheel) key = k.wheel > before.wheel ? keys::kWheelUp : keys::kWheelDown;
        if (key == kDelete || key == kBackspace) FinishRebind(keys::kNoKey);
        else if (key != keys::kNoKey) FinishRebind(key);
        else if (edges & (kCircle | kTriangle)) FinishRebind(0, true);
        else if (edges & kSquare) FinishRebind(keys::kNoKey);
        return true;
    }
    for (uint16_t bit : ButtonMap::kBits)
        if (edges & bit) {
            FinishRebind(bit);
            break;
        }
    return true;
}

bool BindPage(BindView* out) {
    if (!gOpen || MenuManager()->GetCurrMenu() != gOpen->menu) return false;
    std::u16string more;
    out->row = gOpen->row, out->column = gOpen->column;
    out->first = gOpen->first, out->visible = gOpen->visible(), out->rows = gOpen->count();
    out->command = gOpen->command(gOpen->row) ? gOpen->rows[size_t(gOpen->row)].id : -1;
    out->label = gOpen->label(gOpen->row);
    out->warning = false;
    gOpen->message(&out->status, &more, &out->warning);
    if (!more.empty()) out->status += u"\n" + more;
    return true;
}
#else
void OpenKeyboardMenu() {}
void OpenControllerMenu() {}
#endif
}  // namespace ui
