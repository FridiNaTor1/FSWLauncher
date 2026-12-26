#pragma once
// The keyboard and mouse in the missions: what can be done with them, and the keys for it, which the player can choose
// (ui/menusystem/ControlsMenu). The input maps know the commands as buttons of two devices (InputSysMouse.cpp), so a new
// key counts at once.
#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include "platform/key_names.h"

namespace fsw::ini {
struct Document;
}
namespace fsw::input {
struct KbmState;
}

namespace fswth::bindings {

enum Command : int {
    PAUSE, REPORTS, SOLDIER_UP, SOLDIER_DOWN, SOLDIER_LEFT, SOLDIER_RIGHT, ZOOM, SWITCH_TEAMS, AIM, FRAG, SMOKE,
    INTERACT, TAKE_COVER, SET_FALLBACK, FALLBACK, FIRE_MENU, MOVE_CURSOR, COVER_MENU, RELOAD_MENU, TEAM1, TEAM2,
    CONFIRM, CANCEL, LEAVE, ORDER_TYPE, HOT_MOVE, GRENADE_AXIS, STOP_VEHICLE, COMMAND_COUNT
};

// Where a command counts: two commands of one situation cannot share a key
enum Situation : int { TEAM, MOVEMENT, TARGET, GRENADE, PRECISION, VEHICLE, VEHICLE_CURSOR, RADAR, RADIAL, SITUATION_COUNT };

struct Info {
    const char *name;             // in fswth.ini and, in braces, in the texts
    unsigned int situations;      // 1 << Situation
    char16_t pad;                 // the controller's button for it as the texts' glyphs name it, 0: none
};
const Info &GetInfo(int command);
int FindCommand(std::string_view name);  // -1: none

inline constexpr int SLOTS = 2;

struct Bindings {
    std::array<std::array<int, SLOTS>, COMMAND_COUNT> keys;
    bool operator==(const Bindings &) const = default;

    static const Bindings &Defaults();  // the PC version's
    bool Has(int command, int key) const;
    // The commands that have this key in a situation where `command` counts too
    std::vector<int> GetConflicts(int command, int key) const;
    // What these commands lose is the key alone; the commands are returned
    std::vector<int> Bind(int command, int slot, int key);
};
Bindings &Get();

// The key a prompt shows for a command, kNoKey: none
int GetKey(int command);
bool IsDown(int command, const fsw::input::KbmState &keys, bool bMouse);

// [controls] `<name> = <key> <key>`
void Read(const fsw::ini::Document &doc);
void Write(fsw::ini::Document &doc);

}  // namespace fswth::bindings
