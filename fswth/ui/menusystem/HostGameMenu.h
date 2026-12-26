#pragma once
// The host's page of the network ("MATCH SETTINGS") has an entry more than the original: the save of the campaign played
// together, from which a session can go on. And the lobby says which mission it is for, as that changes after a mission.

namespace fswth {

void AddHostGameMenu();

namespace host_game_menu {

inline constexpr int kBegin = 6, kContinue = 7;  // the last entries of the page

// The page opens: which entry is selected, and whether it is chosen at once (the save was in the way and is deleted)
int Open(bool &bStart);
// The mission that is chosen would write over the save of another one: true asks, and Overwrite is the answer then.
bool IsSaveInTheWay();
bool IsAsking();
void Overwrite();
void Begin();
bool Continue();

}  // namespace host_game_menu

}  // namespace fswth
