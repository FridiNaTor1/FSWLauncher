#pragma once
// SPLIT SCREEN of the MULTIPLAYER menu: which mission or map, who plays with which controller and on which side. The
// first player works the page; the others join with a button of theirs and choose their side themselves.
#include <vector>

#include "fswth/runtime/base_types.h"
#include "fswth/runtime/player_devices.h"

namespace fswth {

void AddSplitScreenMenu();

namespace split_screen_menu {

struct Player {
    player_devices::Device device;
    int side = 0;  // of the level's factions
};

// The page opens, from the menu before it or after a game
void Open();
// Every step of the open page: who joins, leaves or changes sides
void Update();
// Back in the menus: one player again, the session is over
void Close();
bool IsOpen();
// The game begins with those who are there; false: somebody is missing
bool Begin();
bool CanBegin();

// The campaign played together has a save of its own (loadsave/coop_save.h): its mission goes on from it. false as with
// Begin; the page has that mission then.
bool Continue();
// A mission that begins would take the place of that save: the player is asked, and with a yes it begins by itself
bool IsSaveInTheWay();
void Overwrite();
bool TakeStart();

bool Join(const player_devices::Device &device);
const std::vector<Player> &GetPlayers();
// The first one's is the profile's, the others are guests
const wchar *GetName(size_t index);
// The level is one of the campaign's: all on one side, against the computer
bool IsCoop();

}  // namespace split_screen_menu

}  // namespace fswth
