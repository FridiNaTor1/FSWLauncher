#include "fswth/network/local_session.h"

#include <algorithm>
#include <iterator>

#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/main/GameWorld.h"
#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetGame.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/wire.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/strings.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/menusystem/UIGlobals.h"

namespace fswth::local_session {

static bool g_bRunning;

// The slots nobody asked for go one at a time to the players without a wish, at most four to one.
static bool ShareSlots(const CamLevel &level, std::span<const LocalPlayer> players, std::vector<std::vector<CRC>> &slots) {
    std::vector<CRC> taken;
    for (size_t i = 0; i < players.size(); i++) {
        if (players[i].slots.size() > 4)
            return false;
        for (const CRC slot : players[i].slots) {
            if (std::find(taken.begin(), taken.end(), slot) != taken.end())
                return false;
            taken.push_back(slot);
        }
        slots.push_back(players[i].slots);
    }
    for (bool given = true; given;) {
        given = false;
        for (size_t i = 0; i < players.size(); i++) {
            if (!players[i].slots.empty() || players[i].spectator || slots[i].size() == 4)
                continue;
            const CamFaction &faction = players[i].faction == CRC() ? level.GetSinglePlayerFaction()
                                                                    : level.GetFaction(players[i].faction);
            for (int k = 0; k < faction.count; k++) {
                const CRC slot = faction.slots[k].name;
                if (std::find(taken.begin(), taken.end(), slot) != taken.end())
                    continue;
                taken.push_back(slot);
                slots[i].push_back(slot);
                given = true;
                break;
            }
        }
    }
    return true;
}

bool Start(CRC levelName, std::span<const LocalPlayer> players) {
    CCampaignManager &campaigns = CCampaignManager::Get();
    if (players.empty() || players.size() > local_players::kMax || !campaigns.CampaignExistsFromLevel(levelName))
        return false;
    const CamLevel &level = campaigns.GetCampaign(campaigns.GetCampaignFromLevel(levelName)).GetLevel(levelName);
    std::vector<std::vector<CRC>> slots;
    if (!ShareSlots(level, players, slots))
        return false;

    CNetManager &manager = CNetManager::Get();
    manager.Reset();
    manager.Init();
    CSlotManager::Get().Initialise(levelName);
    CNetGame &game = manager._game;
    for (size_t i = 0; i < players.size(); i++) {
        CNetPlayer player;
        str::Copy(player._szPlayerName, players[i].name.c_str(), kNameSize);
        player._inAddr.S_un.S_addr = static_cast<uint32_t>(i);  // SetPlayer tells players apart by it
        player._bHost = i == 0;
        player._bSynced = true;
        player._bReady = true;
        player._bConnected = true;
        player._bGore = CGameWorld::_bGoreOption;
        player._bSpectator = players[i].spectator;
        for (size_t k = 0; k < slots[i].size() && k < std::size(player._SlotID); k++)
            player._SlotID[k] = player._SlorPriorities[k] = CSlotManager::Get().GetIndexFromCRC(slots[i][k]);
        game.SetPlayer(&player, true);
    }
    game._bManualSlotSelection = true;
    game._MaxPlayers = static_cast<uint32_t>(players.size());
    CNetState &state = CNetState::Get();
    state.SetLevel(levelName);
    state._bNetworking = false;
    state._bLAN = false;
    state._uNumPlayers = game._NumPlayers;
    state._GameCopy = game;
    manager._isHost = true;
    manager._state = MULTIPLAYER_GAME_STATE_IN_GAME;
    g_bRunning = true;
    return true;
}

void End() {
    if (!g_bRunning)
        return;
    g_bRunning = false;
    CNetManager::Get().Reset();
    CNetManager::Get().Init();
    CNetState::Get().ClearGameCopy();
}

bool IsRunning() {
    return g_bRunning;
}

static std::vector<std::string> g_Party;

void SetParty(std::vector<std::string> names) {
    if (names.size() > local_players::kMax - 1)
        names.resize(local_players::kMax - 1);
    g_Party = std::move(names);
}

std::vector<CNetPlayer> PartyPlayers() {
    std::vector<CNetPlayer> players(1 + g_Party.size());
    for (size_t i = 0; i < players.size(); i++) {
        CNetPlayer &player = players[i];
        player._inAddr.S_un.S_addr = wire::Self(static_cast<int>(i));
        player._bEmpty = false;
        player._bLocal = true;
        player._bVoicePuckIn = CNetManager::Get()._voice.IsVoicePuckIn();
        player._bGore = CUIVideoSettings::Get().GetGore();
        player.SetPlayerName(i ? g_Party[i - 1].c_str() : nullptr);
        if (i == 0 && CNetService::Get().IsLoggedIn())
            player._UserID._xuid = CLiveManager::Get()._logon._loggedInUser.xuid;
    }
    return players;
}

int IndexOf(const CPlayer *pPlayer) {
    if (!pPlayer)
        return -1;
    if (!CNetState::Get().IsMultiplayer())
        return pPlayer == PlayerAt(0) ? 0 : -1;
    return CNetManager::Get()._game.GetLocalIndex(pPlayer->_playerID._UniqueID);
}

CPlayer *PlayerAt(int index) {
    CPlayerManager &players = CPlayerManager::Get();
    if (CNetState::Get().IsMultiplayer())
        return players.GetPlayer(CNetManager::Get()._game.GetLocalPlayer(index));
    return index == 0 && players._PlayerList.count > 0 ? players._PlayerList.first->info : nullptr;
}

}  // namespace fswth::local_session
