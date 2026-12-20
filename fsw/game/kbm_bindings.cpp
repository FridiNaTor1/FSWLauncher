#include "game/kbm_bindings.h"

#include <cstdio>
#include <cstdlib>
#include <sstream>

#include "platform/settings_ini.h"

namespace fsw::game::kbm {
namespace {

// 0x106de610 (sorted for bsearch there; listed here in KeyMap.txt's order)
const CommandInfo kCommands[kCommandCount] = {
    {"ACTION_BUTTON", 9, "Action"},
    {"CANCEL", 10, "Cancel"},
    {"MOVEMENT_CURSOR", 29, "Movement cursor"},
    {"SWITCH_TEAMS", 12, "Switch teams"},
    {"SELECT_TL", 1, "Select team leader"},
    {"SELECT_AR", 3, "Select auto rifleman"},
    {"SELECT_G", 2, "Select grenadier"},
    {"SELECT_R", 4, "Select rifleman"},
    {"TAKE_COVER", 18, "Take cover"},
    {"GPS", 13, "GPS"},
    {"REPORTING", 14, "Radio report"},
    {"FACING", 8, "Face direction"},
    {"FRAG_GRENADE", 19, "Frag grenade"},
    {"M4203_GRENADE", 20, "M203 grenade"},
    {"SMOKE_GRENADE", 21, "Smoke grenade"},
    {"INDIRECT_FIRE", 22, "Indirect fire"},
    {"ZOOM", 15, "Zoom (hold)"},
    {"ZOOM_IN", 16, "Zoom in"},
    {"ZOOM_OUT", 17, "Zoom out"},
    {"CHAT", 23, "Chat (online)"},
    {"MOVE_UP", 24, "View up"},
    {"MOVE_DOWN", 25, "View down"},
    {"MOVE_LEFT", 26, "View left"},
    {"MOVE_RIGHT", 27, "View right"},
    {"SOLDIER_VIEW", -1, "Soldier View"},  // held R1 axis, no PC button command
};

// The PC's key names (0x106de6d0) with the SDL scancode of the same key, then the port's labels.
struct KeyEntry {
    const char* name;
    int key;
    const char* label;
};
const KeyEntry kKeys[] = {
    {"F1", 58, "F1"}, {"F2", 59, "F2"}, {"F3", 60, "F3"}, {"F4", 61, "F4"}, {"F5", 62, "F5"}, {"F6", 63, "F6"},
    {"F7", 64, "F7"}, {"F8", 65, "F8"}, {"F9", 66, "F9"}, {"F10", 67, "F10"}, {"F11", 68, "F11"}, {"F12", 69, "F12"},
    {"`", 53, "`"}, {"1", 30, "1"}, {"2", 31, "2"}, {"3", 32, "3"}, {"4", 33, "4"}, {"5", 34, "5"}, {"6", 35, "6"},
    {"7", 36, "7"}, {"8", 37, "8"}, {"9", 38, "9"}, {"0", 39, "0"}, {"-", 45, "-"}, {"=", 46, "="},
    {"BACKSPACE", 42, "Backspace"}, {"INSERT", 73, "Insert"}, {"HOME", 74, "Home"}, {"PAGEUP", 75, "Page Up"},
    {"TAB", 43, "Tab"}, {"Q", 20, "Q"}, {"W", 26, "W"}, {"E", 8, "E"}, {"R", 21, "R"}, {"T", 23, "T"}, {"Y", 28, "Y"},
    {"U", 24, "U"}, {"I", 12, "I"}, {"O", 18, "O"}, {"P", 19, "P"}, {"[", 47, "["}, {"]", 48, "]"}, {"\\", 49, "\\"},
    {"DEL", 76, "Delete"}, {"END", 77, "End"}, {"PAGEDOWN", 78, "Page Down"}, {"A", 4, "A"}, {"S", 22, "S"},
    {"D", 7, "D"}, {"F", 9, "F"}, {"G", 10, "G"}, {"H", 11, "H"}, {"J", 13, "J"}, {"K", 14, "K"}, {"L", 15, "L"},
    {";", 51, ";"}, {"'", 52, "'"}, {"ENTER", 40, "Enter"}, {"LSHIFT", 225, "Left Shift"}, {"Z", 29, "Z"},
    {"X", 27, "X"}, {"C", 6, "C"}, {"V", 25, "V"}, {"B", 5, "B"}, {"N", 17, "N"}, {"M", 16, "M"}, {",", 54, ","},
    {".", 55, "."}, {"/", 56, "/"}, {"RSHIFT", 229, "Right Shift"}, {"UP", 82, "Up"}, {"LCTRL", 224, "Left Ctrl"},
    {"SPACE", 44, "Space"}, {"RCTRL", 228, "Right Ctrl"}, {"LEFT", 80, "Left"}, {"DOWN", 81, "Down"},
    {"RIGHT", 79, "Right"}, {"NUM/", 84, "Num /"}, {"NUM*", 85, "Num *"}, {"NUM-", 86, "Num -"}, {"NUM7", 95, "Num 7"},
    {"NUM8", 96, "Num 8"}, {"NUM9", 97, "Num 9"}, {"NUM+", 87, "Num +"}, {"NUM4", 92, "Num 4"}, {"NUM5", 93, "Num 5"},
    {"NUM6", 94, "Num 6"}, {"NUM1", 89, "Num 1"}, {"NUM2", 90, "Num 2"}, {"NUM3", 91, "Num 3"}, {"NUM0", 98, "Num 0"},
    {"NUM.", 99, "Num ."}, {"NUMENTER", 88, "Num Enter"},
    // the mouse: DirectInput buttons 0 left, 1 right, 2 middle, 3.. the side buttons (SDL: 1 left, 2 middle, 3 right,
    // 4 / 5 the side buttons)
    {"LMOUSE", kMouseBase + 1, "Left mouse"}, {"MMOUSE", kMouseBase + 2, "Middle mouse"},
    {"RMOUSE", kMouseBase + 3, "Right mouse"}, {"MOUSE3", kMouseBase + 4, "Mouse 4"},
    {"MOUSE4", kMouseBase + 5, "Mouse 5"}, {"MOUSE5", kMouseBase + 6, "Mouse 6"}, {"MOUSE6", kMouseBase + 7, "Mouse 7"},
    {"MOUSE7", kMouseBase + 8, "Mouse 8"}, {"WHEELUP", kWheelUp, "Wheel up"}, {"WHEELDOWN", kWheelDown, "Wheel down"},
    // keys the PC table does not name (the port's names)
    {"ESC", 41, "Escape"}, {"CAPSLOCK", 57, "Caps Lock"}, {"LALT", 226, "Left Alt"}, {"RALT", 230, "Right Alt"},
};

const KeyEntry* EntryOf(int key) {
    for (const KeyEntry& e : kKeys)
        if (e.key == key) return &e;
    return nullptr;
}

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

std::string KeyName(int key) {
    if (key < 0) return "none";
    if (const KeyEntry* e = EntryOf(key)) return e->name;
    char buf[16];
    std::snprintf(buf, sizeof buf, "SC%d", key);
    return buf;
}

int KeyFromName(const std::string& name) {
    for (const KeyEntry& e : kKeys)
        if (ini::equalNoCase(name, e.name)) return e.key;
    if (name.size() > 2 && (name[0] == 'S' || name[0] == 's') && (name[1] == 'C' || name[1] == 'c')) {
        char* end = nullptr;
        const long v = std::strtol(name.c_str() + 2, &end, 10);
        if (end && !*end && v >= 0 && v < kKeyCount) return int(v);
    }
    return kNoKey;
}

std::string KeyLabel(int key) {
    if (key < 0) return "-";
    if (const KeyEntry* e = EntryOf(key)) return e->label;
    return KeyName(key);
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

std::string AdjustMouse(Bindings& b, int row, int direction) {
    if (row == 2) {
        b.mouseInvertY = (b.mouseInvertY + 4 + direction) % 3 - 1;
        return b.mouseInvertY < 0 ? "Use profile" : b.mouseInvertY ? "On" : "Off";
    }
    int& value = row == 0 ? b.cameraSensitivity : b.cursorSensitivity;
    // PC SetupControlsMenu 0x101a0000 ranges. Step by 16 for wheel / D-pad navigation.
    value = std::clamp(value + 16 * direction, 0, row == 0 ? 254 : 256);
    return std::to_string(value);
}

Bindings& PlayerBindings(int player) {
    static Bindings b[2] = {Bindings::Defaults(), Bindings::Defaults()};
    return b[player <= 0 ? 0 : 1];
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
        // Both binding pages edit numbered columns. Keep holes before a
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

const char* PadButtonName(uint16_t bit) {
    static constexpr const char* names[input::ButtonMap::kCount] = {
        "cross", "circle", "square", "triangle", "l1", "r1", "l2", "r2", "l3", "r3", "start", "select"};
    for (int i = 0; i < input::ButtonMap::kCount; ++i)
        if (input::ButtonMap::kBits[i] == bit) return names[i];
    return "";
}

input::ButtonMap& PlayerButtonMap(int player) {
    static input::ButtonMap map[2];
    return map[player <= 0 ? 0 : 1];
}

namespace {
const char* PadSection(int player) { return player <= 0 ? "pad" : "pad2"; }
}  // namespace

input::ButtonMap ReadButtonMap(const ini::Document& doc, int player) {
    using input::ButtonMap;
    ButtonMap map;
    const ini::Section* s = doc.section(PadSection(player));
    if (!s) return map;
    auto bitOf = [](const std::string& name) -> uint16_t {
        for (uint16_t bit : ButtonMap::kBits)
            if (ini::equalNoCase(name, PadButtonName(bit))) return bit;
        return 0;
    };
    for (const ini::Entry& e : s->entries) {
        const uint16_t to = bitOf(e.key), from = bitOf(e.value);
        for (int i = 0; i < ButtonMap::kCount; ++i)
            if (to && from && ButtonMap::kBits[i] == to) map.source[i] = from;
    }
    uint16_t seen = 0;
    for (uint16_t source : map.source) seen |= source;
    uint16_t all = 0;
    for (uint16_t bit : ButtonMap::kBits) all |= bit;
    return seen == all ? map : ButtonMap{};
}

void WriteButtonMap(const input::ButtonMap& map, ini::Document& doc, int player) {
    for (int i = 0; i < input::ButtonMap::kCount; ++i)
        doc.set(PadSection(player), PadButtonName(input::ButtonMap::kBits[i]), PadButtonName(map.source[i]));
}

}  // namespace fsw::game::kbm
