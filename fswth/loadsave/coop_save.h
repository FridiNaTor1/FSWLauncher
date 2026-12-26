#pragma once
// The save of the campaign played together. The original has none: with more than one player its autosaves only pretend.
// Here who hosts the game (or has everybody at his machine) writes it, beside the single player's and in the same form.
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth::coop_save {

// A mission is played together: the saves that the game reads and writes now are these, not the single player's
bool IsActive();
// This machine writes them
bool IsWriter();

// One for each campaign, in the current profile
std::string GetFileName(CRC campaign);
bool Exists(CRC campaign);
// The mission it was made in, for the session that goes on from it; none without a save
CRC GetLevel(CRC campaign);
bool IsReadable(CRC campaign);  // CLoadSaveManager::s_Last says why not
void Delete(CRC campaign);

// When the session for that mission stands and before its level is loaded, which then loads the save. false: unreadable.
bool Load(CRC campaign);
// The file for the other machines of the session. They write none: what the host sent and the saves since then are kept
// for the session only, for the case that the host leaves and one of them goes on alone. As long as there is one it
// stands for the file.
bool Read(CRC campaign, std::vector<unsigned char> &data);
void SetKept(std::vector<unsigned char> data);  // empty: none
bool HasKept();
const std::vector<unsigned char> &GetKept();
// A session begins with nothing kept. A guest who becomes its host later leaves a save of his own that is further on
// alone, and goes on keeping the session's.
void Enter(bool bGuest);
// This machine has become the host: what it has kept is its file now.
void TakeOver();
// Whom each player of the session takes over, in the session's order: numbers in the order of the session that was
// saved. For the next Load; without it everybody has the place of the one with his name, the others those left over.
void SetOrder(std::span<const int> order);

// The level has read the save: its players become those of the session. Who finds no squad there gets one of the player
// with the most, and the squads of those who are missing go to the others.
void TakePlayers();

}  // namespace fswth::coop_save
