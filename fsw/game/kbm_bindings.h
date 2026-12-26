#pragma once
// QoL (keyboard and mouse in a mission): the PC version's commands (FSW.dll 2004-10-07: CHUDCmd::InitHandlerSetup
// 0x102fe400 reads KeyMap.txt with FUN_10321730: the command table 0x106de610, 24 names -> HUD command ids; the key
// table 0x106de6d0, 103 names -> DirectInput codes, the mouse 256..265; the built-in defaults 0x106deb38 when the file
// is missing) with the Steam release's KeyMap.txt as the default bindings. No KeyMap text file in the port: the
// bindings live in fsw.ini [controls] (`<COMMAND> = <key> [<key> [<key>]]`, the KeyMap names) and are changed on the
// controls page (Options > Controls, ui/bind_menu.h). The arrow keys can be rebound too (the PC refuses it).
//
// The keys' numbers and names: platform/key_names.h.
//
// One Bindings per player (a second player gets its own set later: split screen).
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "platform/input_frame.h"
#include "platform/key_names.h"

namespace fsw::ini {
struct Document;
}

namespace fsw::game::kbm {

enum Command : int {
    kActionButton, kCancel, kMovementCursor, kSwitchTeams, kSelectTL, kSelectAR, kSelectG, kSelectR, kTakeCover,
    kGps, kReporting, kFacing, kFragGrenade, kM203Grenade, kSmokeGrenade, kIndirectFire, kZoom, kZoomIn, kZoomOut,
    kChat, kMoveUp, kMoveDown, kMoveLeft, kMoveRight,
    kSoldierView,  // port addition after the 24 PC commands (the lesson still asks for the right trigger on PC)
    kCommandCount
};

struct CommandInfo {
    const char* name;    // the KeyMap name ("ACTION_BUTTON")
    int hudCommand;      // the PC's HUD command id (0x106de610): 1..4 roles, 8 facing, 9 action, 10 cancel, ...
};
const CommandInfo& Info(int command);
int CommandFromName(const std::string& name);  // -1: unknown

using keys::kMouseBase, keys::kWheelUp, keys::kWheelDown, keys::kKeyCount, keys::kNoKey;
inline constexpr int kSlots = 3;  // KeyMap.txt binds up to three (CANCEL: ` X MOUSE3; CHAT: T / \)

inline std::string KeyName(int key) { return keys::keyName(key); }
inline int KeyFromName(const std::string& name) { return keys::keyFromName(name); }
inline std::string KeyLabel(int key) { return keys::keyLabel(key); }

struct Bindings {
    std::array<std::array<int, kSlots>, kCommandCount> keys;
    Bindings() { for (auto& c : keys) c.fill(kNoKey); }
    // PC CSettings +0x248 / +0x244, DefaultControlsMenu 0x101a14f0.
    int cameraSensitivity = 192, cursorSensitivity = 192;
    int mouseInvertY = -1;  // -1 follows the profile's Camera Y Axis, 0 normal, 1 inverted
    bool operator==(const Bindings&) const = default;

    // The Steam release's KeyMap.txt plus Soldier View.
    static const Bindings& Defaults();
    // The PC's built-in table (0x106deb38: used by FSW.dll when KeyMap.txt is missing): for the tests and RE.md.
    static Bindings PcBuiltIn();

    // The commands `key` is bound to (in slot order), and whether a command has it.
    bool Has(int command, int key) const;
    int CommandOf(int key) const;  // the first command with the key, -1 when free
    // Binds `key` to the command's slot. A key bound to another command moves: the other command gets this slot's old
    // key in the slot the key had (a swap), or loses it when this slot was empty. Returns the other command (-1: none)
    // so the page can say what moved.
    int Bind(int command, int slot, int key);
    void Clear(int command, int slot);
    void Reset() { *this = Defaults(); }
    // Keys bound to more than one command (none after Bind; a hand-edited fsw.ini may have some).
    std::vector<int> Conflicts() const;
};

// One step of a mouse setting (0 camera sensitivity, 1 cursor sensitivity, 2 invert Y) left or right.
void AdjustMouse(Bindings& b, int row, int direction);

Bindings& PlayerBindings(int player = 0);  // player 0: the keyboard and mouse of player 1

// QoL: the port's own keys, which no page rebinds: F9 the debug menu, F12 a screenshot, Alt+Enter fullscreen / window
// and the co-op voice key (fsw.ini [audio] voice_key). The player's bindings win: a key that a command has only does
// the command. FreeKey: no command has it; PortKeyFor: what the key pressed now does (`alt`: the Alt key held with it,
// 0 none; `capturing`: a page waits for the key).
enum class PortKey { None, DebugMenu, Screenshot, Fullscreen };
bool FreeKey(int key);
PortKey PortKeyFor(int key, int alt, bool capturing);

// fsw.ini [controls]: one line per command, the keys by KeyName ("ACTION_BUTTON = LMOUSE RCTRL"); a command missing
// from the file keeps its default, "none" clears it. `player` > 0: section [controls.p2] ...
Bindings ReadBindings(const ini::Document& doc, int player = 0);
void WriteBindings(const Bindings& b, ini::Document& doc, int player = 0);

// For the HUD's keyboard prompts (mout1d: hud_config's prompt table): the key the player sees for a PC command (its
// first bound slot), kNoKey when unbound. Changes take effect at once (the page edits the same Bindings).
int PromptKey(int command, int player = 0);

// QoL (controller rebinding, the in-game Controls > Controller page): fsw.ini [pad] `<button> = <physical button>`
// by PS2 position names ("cross = circle": the bottom face button acts as the right one). Missing or bad lines keep
// the default; a result that is not a permutation is the default. Each split screen player has a map of their own
// (player 2: [pad2]); the single player's is player 1's.
inline const char* PadButtonName(uint16_t bit) { return keys::padButtonName(bit); }  // "cross" ... "select"
input::ButtonMap& PlayerButtonMap(int player = 0);
input::ButtonMap ReadButtonMap(const ini::Document& doc, int player = 0);
void WriteButtonMap(const input::ButtonMap& map, ini::Document& doc, int player = 0);

}  // namespace fsw::game::kbm
