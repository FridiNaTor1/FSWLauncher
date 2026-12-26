#pragma once
// Split screen: the front end of a mission. Reports, objectives, hints and the maps are in each player's window, with a
// menu system of the player's own (local_players::PerShell). What stops the game or ends it, the pause menu above all, is
// the machine's: it lies over the whole display and belongs to the player who opened it, who works it alone. While the
// session goes on at other machines the game does not stop, and that player's window is its place.
// With one player there is only the machine's menu system, and nothing here differs from the original.
#include "fswth/runtime/local_players.h"

namespace fswth::mission_shells {

// After the machine's own (CMenuSystem::Init) and before its cleanup
void Init(const char *menus);
void Cleanup();
void Update(int dt);

// The machine's menu system is up: the pause menu, a film, the score
bool IsOpen();
// Who works it
int GetOwner();
// The game goes on meanwhile, so it stays in its owner's window
bool IsInWindow();
// A menu takes the buttons of the current player
bool HasInput();

// The menu system that hears a player: their window's, or the machine's when it is theirs
class Focus : local_players::Scope {
public:
    explicit Focus(int player);
};

// The machine's, for its owner
class Machine : local_players::Scope {
public:
    Machine();
};

}  // namespace fswth::mission_shells
