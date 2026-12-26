#include "fswth/input/InputSysBindings.h"

#include <SDL.h>

#include <algorithm>
#include <sstream>

#include "platform/settings_ini.h"

namespace fswth::bindings {

using namespace fsw::keys;

static constexpr int LMB = kMouseBase + SDL_BUTTON_LEFT, RMB = kMouseBase + SDL_BUTTON_RIGHT,
                     MMB = kMouseBase + SDL_BUTTON_MIDDLE;

static constexpr unsigned int IN_TEAM = 1u << TEAM | 1u << MOVEMENT | 1u << TARGET | 1u << GRENADE | 1u << PRECISION,
                              IN_VEHICLE = 1u << VEHICLE | 1u << VEHICLE_CURSOR,
                              IN_MISSION = IN_TEAM | IN_VEHICLE;

static constexpr struct {
    Info info;
    int keys[SLOTS];
} COMMANDS[COMMAND_COUNT] = {
    {{"pause", IN_MISSION, u')'}, {SDL_SCANCODE_ESCAPE, kNoKey}},
    {{"reports", IN_MISSION, u'('}, {SDL_SCANCODE_LCTRL, kNoKey}},
    {{"soldier_up", IN_MISSION | 1u << RADIAL, u'8'}, {SDL_SCANCODE_W, kNoKey}},
    {{"soldier_down", IN_MISSION | 1u << RADIAL, u'2'}, {SDL_SCANCODE_S, kNoKey}},
    {{"soldier_left", IN_MISSION | 1u << RADIAL | 1u << RADAR, u'4'}, {SDL_SCANCODE_A, kNoKey}},
    {{"soldier_right", IN_MISSION | 1u << RADIAL | 1u << RADAR, u'6'}, {SDL_SCANCODE_D, kNoKey}},
    {{"zoom", IN_MISSION | 1u << RADAR, u'L'}, {SDL_SCANCODE_LSHIFT, kNoKey}},
    {{"switch_teams", IN_MISSION | 1u << RADAR, u'Y'}, {SDL_SCANCODE_TAB, kNoKey}},
    {{"precision_aim", IN_MISSION, u'R'}, {SDL_SCANCODE_E, MMB}},
    {{"frag_grenade", IN_TEAM, 0}, {SDL_SCANCODE_F, kNoKey}},
    {{"smoke_grenade", IN_MISSION, 0}, {SDL_SCANCODE_G, kNoKey}},
    {{"interact", IN_TEAM, u'A'}, {SDL_SCANCODE_I, kNoKey}},
    {{"take_cover", IN_TEAM, 0}, {SDL_SCANCODE_C, kNoKey}},
    {{"set_fallback", IN_TEAM, 0}, {SDL_SCANCODE_V, kNoKey}},
    {{"fallback", IN_TEAM, 0}, {SDL_SCANCODE_B, kNoKey}},
    {{"fire_menu", 1u << TEAM | 1u << VEHICLE, u'X'}, {LMB, SDL_SCANCODE_RETURN}},
    {{"move_cursor", 1u << TEAM | 1u << TARGET | 1u << VEHICLE, u'<'}, {RMB, SDL_SCANCODE_M}},
    {{"cover_menu", 1u << TEAM, u'B'}, {SDL_SCANCODE_SPACE, kNoKey}},
    {{"reload_menu", 1u << TEAM, u'A'}, {SDL_SCANCODE_R, kNoKey}},
    {{"team1", IN_MISSION | 1u << RADIAL, u'0'}, {SDL_SCANCODE_1, kNoKey}},
    {{"team2", IN_MISSION | 1u << RADIAL, u'1'}, {SDL_SCANCODE_2, kNoKey}},
    {{"confirm", 1u << MOVEMENT | 1u << TARGET | 1u << GRENADE | 1u << PRECISION | 1u << VEHICLE_CURSOR | 1u << RADAR |
                    1u << RADIAL, u'A'}, {LMB, SDL_SCANCODE_RETURN}},
    {{"cancel", 1u << MOVEMENT | 1u << TARGET | 1u << GRENADE | 1u << PRECISION | 1u << VEHICLE_CURSOR | 1u << RADAR |
                    1u << RADIAL, u'B'}, {SDL_SCANCODE_SPACE, kNoKey}},
    {{"leave", 1u << GRENADE | 1u << VEHICLE_CURSOR | 1u << RADIAL, u'B'}, {RMB, kNoKey}},
    {{"order_type", 1u << MOVEMENT | 1u << RADAR, u'l'}, {RMB, kNoKey}},
    {{"hot_move", 1u << MOVEMENT, 0}, {SDL_SCANCODE_H, kNoKey}},
    {{"grenade_axis", 1u << GRENADE, 0}, {SDL_SCANCODE_LALT, kNoKey}},
    {{"stop_vehicle", 1u << VEHICLE, u'B'}, {SDL_SCANCODE_SPACE, kNoKey}},
};

const Info &GetInfo(int command) {
    return COMMANDS[command].info;
}

int FindCommand(std::string_view name) {
    for (int i = 0; i < COMMAND_COUNT; i++)
        if (name == COMMANDS[i].info.name)
            return i;
    return -1;
}

const Bindings &Bindings::Defaults() {
    static const Bindings defaults = [] {
        Bindings b;
        for (size_t i = 0; i < COMMAND_COUNT; i++)
            std::copy_n(COMMANDS[i].keys, SLOTS, b.keys[i].begin());
        return b;
    }();
    return defaults;
}

bool Bindings::Has(int command, int key) const {
    const auto &slots = keys[static_cast<size_t>(command)];
    return key != kNoKey && std::find(slots.begin(), slots.end(), key) != slots.end();
}

std::vector<int> Bindings::GetConflicts(int command, int key) const {
    std::vector<int> found;
    for (int i = 0; i < COMMAND_COUNT; i++)
        if (i != command && (GetInfo(i).situations & GetInfo(command).situations) && Has(i, key))
            found.push_back(i);
    return found;
}

std::vector<int> Bindings::Bind(int command, int slot, int key) {
    const std::vector<int> conflicts = key == kNoKey ? std::vector<int>() : GetConflicts(command, key);
    for (const int other : conflicts)
        std::replace(keys[static_cast<size_t>(other)].begin(), keys[static_cast<size_t>(other)].end(), key, kNoKey);
    auto &slots = keys[static_cast<size_t>(command)];
    if (key != kNoKey)
        std::replace(slots.begin(), slots.end(), key, kNoKey);
    slots[static_cast<size_t>(slot)] = key;
    return conflicts;
}

Bindings &Get() {
    static Bindings bindings = Bindings::Defaults();
    return bindings;
}

int GetKey(int command) {
    for (const int key : Get().keys[static_cast<size_t>(command)])
        if (key != kNoKey)
            return key;
    return kNoKey;
}

bool IsDown(int command, const fsw::input::KbmState &keys, bool bMouse) {
    for (const int key : Get().keys[static_cast<size_t>(command)])
        if (key != kNoKey && (key >= kMouseBase) == bMouse &&
                (bMouse ? (keys.mouseButtons >> (key - kMouseBase) & 1) != 0 : keys.key(key)))
            return true;
    return false;
}

void Read(const fsw::ini::Document &doc) {
    Bindings bindings = Bindings::Defaults();
    for (size_t i = 0; i < COMMAND_COUNT; i++) {
        const std::string *text = doc.find("controls", COMMANDS[i].info.name);
        if (!text)
            continue;
        bindings.keys[i].fill(kNoKey);
        std::istringstream in(*text);
        std::string word;
        for (size_t slot = 0; slot < SLOTS && in >> word; slot++)
            if (const int key = keyFromName(word); key < kWheelUp)
                bindings.keys[i][slot] = key;
    }
    Get() = bindings;
}

void Write(fsw::ini::Document &doc) {
    for (size_t i = 0; i < COMMAND_COUNT; i++) {
        const auto &slots = Get().keys[i];
        std::string text = keyName(slots[0]);
        for (size_t slot = 1; slot < SLOTS; slot++)
            if (slots[slot] != kNoKey)
                text += " " + keyName(slots[slot]);
        doc.set("controls", COMMANDS[i].info.name, text);
    }
}

}  // namespace fswth::bindings
