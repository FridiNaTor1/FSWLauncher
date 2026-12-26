#pragma once

#include "game/ai.h"

namespace fsw::game {

// Developer override for the same damage checks as CHumanScript::SetInvincibility
// (0x2e1eb8). Leave script flags alone so switching off restores mission rules.
inline bool soldiersCantDie = false;

// Shared by the settings loader, the debug menu and mission triggers. Leave
// authored end-game actions independent of the squad casualty rule.
inline bool infiniteDowns = false;

inline bool ProtectedByDeveloper(const CAISoldier* actor) {
    return soldiersCantDie && actor && actor->side == 0 && actor->ActiveTeam();
}

}  // namespace fsw::game
