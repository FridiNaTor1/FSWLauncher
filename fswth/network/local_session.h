#pragma once
// A session of several players at this machine without network (split screen). For the simulation they are network
// players like any others: each has an ID, slots and commands of their own; the one with the local index k is the k-th
// of this machine in the session's order (local_players::Current).
#include <span>
#include <string>
#include <vector>

#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {
class CNetPlayer;
class CPlayer;
}

namespace fswth::local_session {

struct LocalPlayer {
    std::string name;
    CRC faction;               // none: the campaign's own side
    std::vector<CRC> slots;    // none: a share of the faction's
    bool spectator = false;
};

// Before the mission is loaded; the session stays over missions until End. false: a level that does not exist, more
// players than local_players::kMax or a slot that two of them ask for.
bool Start(CRC level, std::span<const LocalPlayer> players);
void End();
bool IsRunning();

// Several players at this machine in a game over the network: the names of those beside the one who hosts or joins.
// They come and go with that one, and his READY counts for all of them. To be set before hosting or joining.
void SetParty(std::vector<std::string> names);
std::vector<CNetPlayer> PartyPlayers();  // with the first one

// -1: a player at another machine
int IndexOf(const CPlayer *pPlayer);
CPlayer *PlayerAt(int index);

}  // namespace fswth::local_session
