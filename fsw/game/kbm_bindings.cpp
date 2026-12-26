#include "game/kbm_bindings.h"

#include <sstream>

#include "platform/settings_ini.h"

namespace fsw::game::kbm {
namespace {

// 0x106de610 (sorted for bsearch there; listed here in KeyMap.txt's order)
const CommandInfo kCommands[kCommandCount] = {
    {"ACTION_BUTTON", 9},
    {"CANCEL", 10},
    {"MOVEMENT_CURSOR", 29},
    {"SWITCH_TEAMS", 12},
    {"SELECT_TL", 1},
    {"SELECT_AR", 3},
    {"SELECT_G", 2},
    {"SELECT_R", 4},
    {"TAKE_COVER", 18},
    {"GPS", 13},
    {"REPORTING", 14},
    {"FACING", 8},
    {"FRAG_GRENADE", 19},
    {"M4203_GRENADE", 20},
    {"SMOKE_GRENADE", 21},
    {"INDIRECT_FIRE", 22},
    {"ZOOM", 15},
    {"ZOOM_IN", 16},
    {"ZOOM_OUT", 17},
    {"CHAT", 23},
    {"MOVE_UP", 24},
    {"MOVE_DOWN", 25},
    {"MOVE_LEFT", 26},
    {"MOVE_RIGHT", 27},
    {"SOLDIER_VIEW", -1},  // held R1 axis, no PC button command
};

Bindings MakeDefaults() {
    // Steam KeyMap.txt (the Readme's "Keyboard Controls" / "Mouse Controls" list the same)
    static const char* const kKeyMap[kCommandCount][kSlots] = {
        {"LMOUSE", "RCTRL"}, {"`", "X", "MOUSE3"}, {"RMOUSE", "NUM0"}, {"MMOUSE", "TAB"}, {"W"}, {"A"}, {"S"}, {"D"},
        {"SPACE", "MOUSE4"}, {"E"}, {"F1", "Q"}, {"F"}, {"1"}, {"2"}, {"3"}, {"4"}, {"LSHIFT"}, {"WHEELUP"},
        {"WHEELDOWN"}, {"T", "/", "\\"}, {"UP"}, {"DOWN"}, {"LEFT"}, {"RIGHT"}, {"C"},
    };
    Bindings b;
    for (int c = 0; c < kCommandCount; ++c)
        for (int s = 0; s < kSlots; ++s)
            if (kKeyMap[c][s]) b.keys[size_t(c)][size_t(s)] = KeyFromName(kKeyMap[c][s]);
    return b;
}

}  // namespace

const CommandInfo& Info(int command) { return kCommands[command < 0 || command >= kCommandCount ? 0 : command]; }

int CommandFromName(const std::string& name) {
    const std::string u = ini::keyForm(name);
    for (int c = 0; c < kCommandCount; ++c)
        if (ini::keyForm(kCommands[c].name) == u) return c;
    return -1;
}

const Bindings& Bindings::Defaults() {
    static const Bindings b = MakeDefaults();
    return b;
}

Bindings Bindings::PcBuiltIn() {
    // 0x106deb38: {DirectInput code, HUD command} pairs, -1 ends (FUN_10321290); the codes by the PC key table
    // (17 W, 31 S, 30 A, 32 D, 1 Escape (HUD command 5: Start), 256 LMOUSE, 157 RCTRL, 41 `, 45 X, 15 TAB, 258 MMOUSE,
    // 18 E, 59 F1, 16 Q, 42 LSHIFT, 264 / 265 the wheel, 57 SPACE, 2..5 the digits, 28 ENTER (CHAT), the arrows,
    // 257 RMOUSE, 82 NUM0, 33 F). Escape is no command here (the port's Start).
    static const struct { const char* key; int command; } kTable[] = {
        {"W", kSelectTL}, {"S", kSelectG}, {"A", kSelectAR}, {"D", kSelectR}, {"LMOUSE", kActionButton},
        {"RCTRL", kActionButton}, {"`", kCancel}, {"X", kCancel}, {"TAB", kSwitchTeams}, {"MMOUSE", kSwitchTeams},
        {"E", kGps}, {"F1", kReporting}, {"Q", kReporting}, {"LSHIFT", kZoom}, {"WHEELUP", kZoomIn},
        {"WHEELDOWN", kZoomOut}, {"SPACE", kTakeCover}, {"1", kFragGrenade}, {"2", kM203Grenade},
        {"3", kSmokeGrenade}, {"4", kIndirectFire}, {"ENTER", kChat}, {"UP", kMoveUp}, {"DOWN", kMoveDown},
        {"LEFT", kMoveLeft}, {"RIGHT", kMoveRight}, {"RMOUSE", kMovementCursor}, {"NUM0", kMovementCursor},
        {"F", kFacing},
    };
    Bindings b;
    for (const auto& e : kTable) {
        auto& slots = b.keys[size_t(e.command)];
        for (int& k : slots)
            if (k == kNoKey) {
                k = KeyFromName(e.key);
                break;
            }
    }
    return b;
}

bool Bindings::Has(int command, int key) const {
    if (key < 0 || command < 0 || command >= kCommandCount) return false;
    for (int k : keys[size_t(command)])
        if (k == key) return true;
    return false;
}

int Bindings::CommandOf(int key) const {
    if (key < 0) return -1;
    for (int c = 0; c < kCommandCount; ++c)
        if (Has(c, key)) return c;
    return -1;
}

int Bindings::Bind(int command, int slot, int key) {
    if (command < 0 || command >= kCommandCount || slot < 0 || slot >= kSlots) return -1;
    int& here = keys[size_t(command)][size_t(slot)];
    if (key == kNoKey) {
        here = kNoKey;
        return -1;
    }
    if (here == key) return -1;
    const int old = here;
    int moved = -1;
    for (int c = 0; c < kCommandCount; ++c)
        for (int s = 0; s < kSlots; ++s) {
            int& k = keys[size_t(c)][size_t(s)];
            if (k != key || (c == command && s == slot)) continue;
            // the other place gets this slot's old key (a swap), unless the command already has that key
            k = (old != kNoKey && !(c == command) && !Has(c, old)) ? old : kNoKey;
            if (c != command) moved = c;
        }
    here = key;
    return moved;
}

void Bindings::Clear(int command, int slot) { Bind(command, slot, kNoKey); }

std::vector<int> Bindings::Conflicts() const {
    std::vector<int> out;
    for (int key = 0; key < kKeyCount; ++key) {
        int n = 0;
        for (int c = 0; c < kCommandCount; ++c) n += Has(c, key) ? 1 : 0;
        if (n > 1) out.push_back(key);
    }
    return out;
}

void AdjustMouse(Bindings& b, int row, int direction) {
    if (row == 2) {
        b.mouseInvertY = (b.mouseInvertY + 4 + direction) % 3 - 1;
        return;
    }
    int& value = row == 0 ? b.cameraSensitivity : b.cursorSensitivity;
    // PC SetupControlsMenu 0x101a0000 ranges. Step by 16 for wheel / D-pad navigation.
    value = std::clamp(value + 16 * direction, 0, row == 0 ? 254 : 256);
}

Bindings& PlayerBindings(int player) {
    static Bindings b[2] = {Bindings::Defaults(), Bindings::Defaults()};
    return b[player <= 0 ? 0 : 1];
}

bool FreeKey(int key) { return PlayerBindings(0).CommandOf(key) < 0; }

PortKey PortKeyFor(int key, int alt, bool capturing) {
    constexpr int kEnter = 40, kF9 = 66, kF12 = 69;
    if (capturing || !FreeKey(key)) return PortKey::None;
    if (key == kF9) return PortKey::DebugMenu;
    if (key == kF12) return PortKey::Screenshot;
    return key == kEnter && alt && FreeKey(alt) ? PortKey::Fullscreen : PortKey::None;
}

namespace {
std::string SectionName(int player) {
    if (player <= 0) return "controls";
    return "controls.p" + std::to_string(player + 1);
}
}  // namespace

Bindings ReadBindings(const ini::Document& doc, int player) {
    Bindings b = Bindings::Defaults();
    const ini::Section* s = doc.section(SectionName(player));
    if (!s) return b;
    auto setting = [&](const char* name, int fallback, int low, int high) {
        const auto* text = doc.find(s->name, name);
        if (!text) return fallback;
        int n;
        std::istringstream input(*text);
        if (!(input >> n) || !input.eof()) return fallback;
        return std::clamp(n, low, high);
    };
    b.cameraSensitivity = setting("camera_sensitivity", b.cameraSensitivity, 0, 254);
    b.cursorSensitivity = setting("cursor_sensitivity", b.cursorSensitivity, 0, 256);
    b.mouseInvertY = setting("mouse_invert_y", b.mouseInvertY, -1, 1);
    // An older controls file may have assigned C already. Preserve that binding without firing two actions.
    bool hasView = false;
    for (const ini::Entry& e : s->entries) {
        const int c = CommandFromName(e.key);
        if (c == kSoldierView) hasView = true;
        if (c < 0) continue;
        auto& slots = b.keys[size_t(c)];
        slots.fill(kNoKey);
        std::istringstream in(e.value);
        std::string tok;
        int slot = 0;
        while (slot < kSlots && in >> tok) {
            if (ini::equalNoCase(tok, "none")) {
                ++slot;
                continue;
            }
            const int k = KeyFromName(tok);
            if (k != kNoKey) slots[size_t(slot++)] = k;
        }
    }
    if (!hasView && b.CommandOf(b.keys[kSoldierView][0]) != kSoldierView) {
        b.Clear(kSoldierView, 0);
        for (const char* name : {"G", "B", "H"}) {
            const int key = KeyFromName(name);
            if (b.CommandOf(key) < 0) {
                b.Bind(kSoldierView, 0, key);
                break;
            }
        }
    }
    return b;
}

void WriteBindings(const Bindings& b, ini::Document& doc, int player) {
    const std::string sec = SectionName(player);
    doc.set(sec, "camera_sensitivity", std::to_string(b.cameraSensitivity));
    doc.set(sec, "cursor_sensitivity", std::to_string(b.cursorSensitivity));
    doc.set(sec, "mouse_invert_y", std::to_string(b.mouseInvertY));
    for (int c = 0; c < kCommandCount; ++c) {
        std::string v;
        // The controls page edits numbered columns. Keep holes before a
        // later binding, and leave trailing empty columns implicit.
        const auto& slots = b.keys[size_t(c)];
        int count = kSlots;
        while (count && slots[size_t(count - 1)] == kNoKey) --count;
        for (int i = 0; i < count; ++i) {
            if (i) v += ' ';
            v += KeyName(slots[size_t(i)]);
        }
        doc.set(sec, kCommands[c].name, v.empty() ? "none" : v);
    }
}

int PromptKey(int command, int player) {
    if (command < 0 || command >= kCommandCount) return kNoKey;
    for (int k : PlayerBindings(player).keys[size_t(command)])
        if (k != kNoKey) return k;
    return kNoKey;
}

input::ButtonMap& PlayerButtonMap(int player) {
    static input::ButtonMap map[2];
    return map[player <= 0 ? 0 : 1];
}

namespace {
const char* PadSection(int player) { return player <= 0 ? "pad" : "pad2"; }
}  // namespace

input::ButtonMap ReadButtonMap(const ini::Document& doc, int player) { return keys::readButtonMap(doc, PadSection(player)); }

void WriteButtonMap(const input::ButtonMap& map, ini::Document& doc, int player) {
    keys::writeButtonMap(map, doc, PadSection(player));
}

}  // namespace fsw::game::kbm
