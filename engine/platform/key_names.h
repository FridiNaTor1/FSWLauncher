#pragma once
// The keys and mouse buttons that both games' mapping pages know: names for the settings files (the first game's PC
// version's, its table 0x106de6d0), labels, the pictures in the keyboard's prompt atlas; and the controller's button
// map in a settings file.
//
// Keys are SDL scancodes (0..511); the mouse buttons 512 + the SDL button (1 left, 2 middle, 3 right, 4 / 5 the side
// buttons = the PC's MOUSE3 / MOUSE4, up to MOUSE7 = 520), the wheel 530 (up) / 531 (down).
#include <cstdint>
#include <string>

#include "platform/input_frame.h"

namespace fsw::ini {
struct Document;
}

namespace fsw::keys {

inline constexpr int kMouseBase = 512;
inline constexpr int kWheelUp = 530, kWheelDown = 531;
inline constexpr int kKeyCount = 532;
inline constexpr int kNoKey = -1;

// The KeyMap name of a key ("LMOUSE", "SPACE", "`"), or the port's own for keys the PC table lacks ("SC123");
// keyFromName reads both. For the player: keyLabel ("Left mouse", "Space", "`").
std::string keyName(int key);
int keyFromName(const std::string& name);
std::string keyLabel(int key);

// Its cell in the keyboard's atlas (prompt_cells.h); -1: no picture
int atlasCell(int key);

// A section `<button> = <physical button>` by PS2 position names ("cross = circle": the bottom face button acts as the
// right one). Missing or bad lines keep the default; a result that is not a permutation is the default.
const char* padButtonName(uint16_t bit);  // "cross" ... "select"
input::ButtonMap readButtonMap(const ini::Document& doc, const std::string& section);
void writeButtonMap(const input::ButtonMap& map, ini::Document& doc, const std::string& section);

}  // namespace fsw::keys
