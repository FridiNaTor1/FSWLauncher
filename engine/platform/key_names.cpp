#include "platform/key_names.h"

#include <cstdio>
#include <cstdlib>

#include "platform/settings_ini.h"

namespace fsw::keys {
namespace {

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

}  // namespace

std::string keyName(int key) {
    if (key < 0) return "none";
    if (const KeyEntry* e = EntryOf(key)) return e->name;
    char buf[16];
    std::snprintf(buf, sizeof buf, "SC%d", key);
    return buf;
}

int keyFromName(const std::string& name) {
    for (const KeyEntry& e : kKeys)
        if (ini::equalNoCase(name, e.name)) return e.key;
    if (name.size() > 2 && (name[0] == 'S' || name[0] == 's') && (name[1] == 'C' || name[1] == 'c')) {
        char* end = nullptr;
        const long v = std::strtol(name.c_str() + 2, &end, 10);
        if (end && !*end && v >= 0 && v < kKeyCount) return int(v);
    }
    return kNoKey;
}

std::string keyLabel(int key) {
    if (key < 0) return "-";
    if (const KeyEntry* e = EntryOf(key)) return e->label;
    return keyName(key);
}

int atlasCell(int key) {
    if (key >= 4 && key <= 29) return 13 + key - 4;  // A–Z
    if (key >= 30 && key <= 38) return 40 + key - 30;  // 1–9
    if (key == 39 || key == 98) return 39;  // 0, keypad 0
    if (key >= 89 && key <= 97) return 40 + key - 89;  // keypad 1–9
    if (key >= 58 && key <= 69) return key - 1;  // F1–F12 (cells 57..68)
    // Mouse and editing keys use the corresponding cells of the bundled Kenney atlas.
    switch (key) {
    case 40: case 88: return 0;  // Enter
    case 41: return 1;           // Escape
    case 42: return 4;           // Backspace
    case 43: return 2;           // Tab
    case 44: return 3;           // Space
    case kMouseBase + 1: return 5;
    case kMouseBase + 3: return 49;
    case kMouseBase + 2: return 50;
    case kWheelUp: return 51;
    case kWheelDown: return 52;
    case kMouseBase + 4: return 53;
    case kMouseBase + 5: return 54;
    case 225: case 229: return 10;  // Shift
    case 224: case 228: return 11;  // Ctrl
    case 226: case 230: return 12;  // Alt
    case 82: return 6;           // Up
    case 81: return 7;           // Down
    case 80: return 8;           // Left
    case 79: return 9;           // Right
    case 45: case 86: return 69;  // Minus
    case 46: return 70;           // Equals
    case 47: return 71;           // [
    case 48: return 72;           // ]
    case 51: return 73;           // Semicolon
    case 52: return 74;           // Apostrophe
    case 54: return 75;           // Comma
    case 55: case 99: return 76;  // Period
    case 56: case 84: return 77;  // Slash
    case 49: return 78;           // Backslash
    case 53: return 79;           // Grave
    case 73: return 80;           // Insert
    case 76: return 81;           // Delete
    case 75: return 82;           // Page Up
    case 78: return 83;           // Page Down
    case 74: return 84;           // Home
    case 77: return 85;           // End
    case 57: return 86;           // Caps Lock
    case 87: return 87;           // Keypad plus
    case 85: return 88;           // Keypad multiply
    default: return -1;
    }
}

const char* padButtonName(uint16_t bit) {
    static constexpr const char* names[input::ButtonMap::kCount] = {
        "cross", "circle", "square", "triangle", "l1", "r1", "l2", "r2", "l3", "r3", "start", "select"};
    for (int i = 0; i < input::ButtonMap::kCount; ++i)
        if (input::ButtonMap::kBits[i] == bit) return names[i];
    return "";
}

input::ButtonMap readButtonMap(const ini::Document& doc, const std::string& section) {
    using input::ButtonMap;
    ButtonMap map;
    const ini::Section* s = doc.section(section);
    if (!s) return map;
    auto bitOf = [](const std::string& name) -> uint16_t {
        for (uint16_t bit : ButtonMap::kBits)
            if (ini::equalNoCase(name, padButtonName(bit))) return bit;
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

void writeButtonMap(const input::ButtonMap& map, ini::Document& doc, const std::string& section) {
    for (int i = 0; i < input::ButtonMap::kCount; ++i)
        doc.set(section, padButtonName(input::ButtonMap::kBits[i]), padButtonName(map.source[i]));
}

}  // namespace fsw::keys
