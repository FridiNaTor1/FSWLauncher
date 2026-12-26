#include "fswth/ui/manager/CPlayerManager.h"

#include <algorithm>
#include <vector>

#include "engine/once.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/hud/hud_indicators/CHUDObjectiveBox.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/hud/hud_util/HUDTextTicker.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/main/Constants.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetGame.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CUIRecentPlayerManager.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

CUIPlayerManager *CUIPlayerManager::s_playerManager;
CSlotManager g_SlotManager;

static const CamLevel &CurrentLevel() {
    CSettings &settings = CSettings::Get();
    return CCampaignManager::Get().GetCampaign(settings.GetCurrentCampaign()).GetLevel(settings.GetCurrentLevel());
}

static int CountSlots(const unsigned char (&slots)[4]) {
    return static_cast<int>(4 - std::count(std::begin(slots), std::end(slots), 0xff));
}

static bool HoldsSlot(const CUIPlayer &player, unsigned char slot) {
    return std::find(std::begin(player._acquiredSlots), std::end(player._acquiredSlots), slot) !=
            std::end(player._acquiredSlots);
}

// In the lobby one speaks for everybody at this machine: they are on one side and share its squads.
template <typename F>
static void ForEachHere(F &&f) {
    CNetGame &game = CNetManager::Get()._game;
    for (int i = 0; i < local_players::kMax; i++)
        if (CNetPlayer *pPlayer = game.GetLocalPlayer(i))
            f(*pPlayer);
}

static CNetPlayer *HolderHere(unsigned char slot) {
    CNetPlayer *pHolder = nullptr;
    ForEachHere([&](CNetPlayer &here) {
        if (std::find(std::begin(here._SlotID), std::end(here._SlotID), slot) != std::end(here._SlotID))
            pHolder = &here;
    });
    return pHolder;
}

static void AddPlayerMessage(HUDTextTicker &ticker, const char *key, const wchar *name) {
    wchar text[260];
    LocationFormatStringArray(text, 260, LocationGetString(key), &name, 1);
    ticker.AddString(text);
}

CSlotManager &CSlotManager::Get() {
    return g_SlotManager;
}

// The slots of all factions of a level, in the campaign's order
void CSlotManager::Initialise(CRC levelName) {
    if (_levelName == levelName)
        return;
    _levelName = levelName;
    CCampaignManager &campaigns = CCampaignManager::Get();
    const CamLevel &level = campaigns.GetCampaign(campaigns.GetCampaignFromLevel(levelName)).GetLevel(levelName);
    _slotCount = 0;
    for (int i = 0; i < level.count; i++)
        for (int k = 0; k < level.factions[i].count; k++)
            _slotsNames[_slotCount++] = level.factions[i].slots[k].name;
}

void CSlotManager::SetMyPriorities() {
    CUIPlayer &player = CUIPlayerManager::Get().GetLocalPlayer();
    std::fill(std::begin(player._slotPriorites), std::end(player._slotPriorites), 0xff);
    std::fill(std::begin(player._acquiredSlots), std::end(player._acquiredSlots), 0xff);
    if (!CUIPlayerManager::Get()._bManualSlotSelection) {
        const CFactionPriority &priority = CProfileManager::Get().GetFactionPriority(player._factionName);
        for (uint32_t i = 0; i < priority._slotCount; i++)
            player._slotPriorites[i] = GetIndexFromCRC(priority._slotCRC[i]);
    }
    player._bIsSpectator = false;
    CNetState &net = CNetState::Get();
    if (!net.IsMultiplayer())
        return;
    ForEachHere([&](CNetPlayer &here) {
        for (uint32_t i = 0; i < 4; i++)
            here.SetSlotPriority(i, player._slotPriorites[i]);
        here.SetSpectatorFlag(player._bIsSpectator);
    });
    net.Update(NETSTATEEVENT_UPDATE, 0, nullptr);
}

unsigned char CSlotManager::GetIndexFromCRC(CRC slotNameCRC) {
    for (unsigned char i = 0; i < _slotCount; i++)
        if (_slotsNames[i] == slotNameCRC)
            return i;
    return 0xff;
}

CRC CSlotManager::GetCRCFromIndex(unsigned char index) {
    return index <= _slotCount && index < 33 ? _slotsNames[index] : CRC(-1);
}

CSlotManager::CSlotManager() {
    _slotCount = 0;
}

CUIPlayer::CUIPlayer()
    : _factionName(FACTION_CLEAR), _slotCount(0), _bIsReady(false), _bHasFlag(false), _playerName{},
      _slotPriorites{0xff, 0xff, 0xff, 0xff}, _acquiredSlots{0xff, 0xff, 0xff, 0xff}, _bIsSpectator(false), _rank(0) {
}

int CUIPlayer::GetAssignedSlotCount() {
    return CountSlots(_acquiredSlots);
}

unsigned char CUIPlayer::GetNextAvailableSlotID() {
    for (unsigned char slot : _slotPriorites)
        if (slot != 0xff && !CUIPlayerManager::Get().IsSlotTaken(slot))
            return slot;
    return 0xff;
}

void CUIPlayer::AssignSlot(unsigned char iID) {
    if (iID == 0xff)
        return;
    for (unsigned char &slot : _acquiredSlots)
        if (slot == 0xff) {
            slot = iID;
            return;
        }
}

int CUIPlayer::GetTicketCount() {
    int tickets = 0;
    for (int i = 0; i < _slotCount && tickets >= 0; i++) {
        const CSlot *pSlot = CFactionManager::Get().GetSlot(g_SlotManager.GetCRCFromIndex(_acquiredSlots[i]));
        if (pSlot)
            tickets = pSlot->_iSpawnTickets < 0 ? -1 : tickets + pSlot->_iSpawnTickets;
    }
    return tickets;
}

wchar *CUIPlayer::GetPlayerName() {
    if (!CNetState::Get().IsMultiplayer())
        str::Copy(_playerName, CProfileManager::Get().GetCurrentProfileName().GetString(), kNameSize);
    return _playerName;
}

unsigned char CUIPlayer::GetAcquiredSlot(int index) {
    int count = 0;
    for (unsigned char slot : _acquiredSlots)
        if (slot != 0xff && count++ == index)
            return slot;
    return 0xff;
}

void CUIPlayerManager::Initialise() {
    Cleanup();
    s_playerManager = new CUIPlayerManager;
}

void CUIPlayerManager::Cleanup() {
    delete s_playerManager;
    s_playerManager = nullptr;
}

CUIPlayerManager &CUIPlayerManager::Get() {
    if (!s_playerManager)
        Initialise();
    return *s_playerManager;
}

void CUIPlayerManager::SetLevelName(CRC levelName) {
    if (_levelName == levelName)
        return;
    _playerCount = 0;
    _levelName = levelName;
}

// One player with the first slots of the level's singleplayer faction
void CUIPlayerManager::SetSinglePlayerLevelName(CRC levelName) {
    _playerCount = 0;
    _levelName = levelName;
    _bUpdate = false;
    CUIPlayer player;
    g_SlotManager.Initialise(levelName);
    const CCampaign &campaign = CCampaignManager::Get().GetCampaign(CSettings::Get().GetCurrentCampaign());
    const CamFaction &faction = campaign.GetLevel(levelName).GetSinglePlayerFaction();
    _currentfactionCRC = faction.name;
    player._factionName = faction.name;
    player._slotCount = std::min(faction.count, 4);
    for (int i = 0; i < player._slotCount; i++) {
        player._slotPriorites[i] = g_SlotManager.GetIndexFromCRC(faction.slots[i].name);
        player._acquiredSlots[i] = player._slotPriorites[i];
    }
    player._bIsReady = true;
    _players[_playerCount++] = player;
}

void CUIPlayerManager::InitPlayerList() {
    _playerCount = 0;
}

int CUIPlayerManager::GetAllotedSlotCount(CNetPlayer &player) {
    return CountSlots(player._SlotID);
}

int CUIPlayerManager::GetPrioritySlotCount(CNetPlayer &player) {
    return CountSlots(player._SlorPriorities);
}

void CUIPlayerManager::RemoveExtraPlayers() {
    for (unsigned int i = 0; i < _playerCount; i++)
        if (_players[i]._factionName != SPECTATOR_FACTION && !_players[i]._slotCount)
            CNetManager::Get().KickPeer(_players[i]._playerID);
}

// The original looks at one entry more than there are players.
bool CUIPlayerManager::IsPlayersWithSlotsReady() {
    for (unsigned int i = 0; i <= _playerCount && i < 8; i++)
        if (_players[i]._slotCount > 0 && !_players[i]._bIsReady)
            return false;
    return true;
}

bool CUIPlayerManager::HasFactionOrSlots() {
    return GetLocalPlayer()._bIsSpectator || GetLocalPlayer()._slotCount > 0;
}

ZeroColor CUIPlayerManager::GetFactionColor(int index) {
    const CUIPlayer &player = _players[index];
    if (player._bIsSpectator || player._factionName == FACTION_CLEAR)
        return ZeroColor(0xffffffffu);
    return ZeroColor(0xff000000u | static_cast<uint32_t>(CurrentLevel().GetFaction(player._factionName).color));
}

void CUIPlayerManager::AddPlayerInfo(CNetPlayer &netplayer) {
    CUIPlayer player;
    player._playerID = netplayer._UserID;
    player._rank = netplayer._Rank;
    const CamLevel &level = CurrentLevel();
    player._slotCount = GetAllotedSlotCount(netplayer);
    for (int i = 0; i < 4; i++) {
        player._slotPriorites[i] = netplayer._SlorPriorities[i];
        player._acquiredSlots[i] = netplayer._SlotID[i];
    }
    player._bIsSpectator = netplayer._bSpectator;
    if (player._bIsSpectator) {
        player._factionName = SPECTATOR_FACTION;
    } else if (!_bManualSlotSelection && GetPrioritySlotCount(netplayer)) {
        const unsigned char *slot = player._slotPriorites;
        while (*slot == 0xff)
            slot++;
        player._factionName = level.GetFactionNameFromSlotName(g_SlotManager.GetCRCFromIndex(*slot));
    } else if (player._slotCount > 0) {
        player._factionName = level.GetFactionNameFromSlotName(g_SlotManager.GetCRCFromIndex(player.GetAcquiredSlot(0)));
    } else if (!_bManualSlotSelection && netplayer._bLocal) {
        player._factionName = _currentfactionCRC;
    }
    player._bHasFlag = netplayer._bCaptureObject;
    player._bIsReady = netplayer._bReady;
    str::Copy(player._playerName, netplayer._szPlayerName, kNameSize);
    _players[_playerCount++] = player;
}

// The original compares with NO_SLOT the wrong way round: every priority becomes "none" here.
void CUIPlayerManager::UpdateLocalPriorities() {
    if (_bManualSlotSelection || _currentfactionCRC == FACTION_CLEAR || !_bPrioritiesChanged)
        return;
    _bPrioritiesChanged = false;
    CNetPlayer *pPlayer = CNetManager::Get()._game.GetLocalPlayer();
    const CFactionPriority &priority = CUIGameSettings::Get()._factionPriority;
    for (uint32_t i = 0; i < 4; i++) {
        unsigned char index = 0xff;
        if (i < priority._slotCount && priority._slotCRC[i] == NO_SLOT)
            index = g_SlotManager.GetIndexFromCRC(priority._slotCRC[i]);
        pPlayer->_SlorPriorities[i] = index;
    }
}

// The host gives the slots out by the players' wishes; optional ones stay where they are.
void CUIPlayerManager::UpdateSlotAllotment() {
    if (!CNetState::Get().IsHost() || _bManualSlotSelection)
        return;
    const CamLevel &level = CurrentLevel();
    for (unsigned int i = 0; i < _playerCount; i++)
        for (unsigned char &slot : _players[i]._acquiredSlots)
            if (slot != 0xff && !level.IsOptional(g_SlotManager.GetCRCFromIndex(slot)))
                slot = 0xff;
    AssignSlots();
    CNetGame &game = CNetManager::Get()._game;
    const uint32_t count = game._NumPlayers;
    for (uint32_t i = 0; i < count; i++) {
        CNetPlayer *pPlayer = game.GetPlayerByIndex(i);
        for (unsigned int k = 0; k < _playerCount; k++)
            if (pPlayer->_UserID._UniqueID == _players[k]._playerID._UniqueID)
                std::copy(std::begin(_players[k]._acquiredSlots), std::end(_players[k]._acquiredSlots), pPlayer->_SlotID);
    }
}

void CUIPlayerManager::Update() {
    if (!_bUpdate)
        return;
    CSettings &settings = CSettings::Get();
    CNetState &net = CNetState::Get();
    if (settings.GetCurrentLevel() != net._crcLevel) {
        const CRC levelName = net._crcLevel;
        const CRC campaign = CCampaignManager::Get().GetCampaignFromLevel(levelName);
        if (!net.IsHost())
            settings.SetCurrentCampaign(campaign);
        globals._SelectedlevelName = levelName;
        settings._currentLevel = levelName;
    }
    g_SlotManager.Initialise(settings.GetCurrentLevel());
    CNetManager &manager = CNetManager::Get();
    const uint32_t count = manager._game._NumPlayers;
    CheckForPlayerChange();
    _playerCount = 0;
    for (uint32_t i = 0; i < count; i++) {
        CNetPlayer *pPlayer = manager._game.GetPlayerByIndex(i);
        AddPlayerInfo(*pPlayer);
        if (!pPlayer->_bLocal && !net._bLAN)
            CUIRecentPlayerManager::Get().AddPlayer(CUIRecentPlayer(pPlayer));
    }
    enetstateevent event = NETSTATEEVENT_NONE;
    if (manager._bPriorityChanged || (_bPrioritiesChanged && net.IsHost())) {
        manager._bPriorityChanged = false;
        _bPrioritiesChanged = false;
        UpdateSlotAllotment();
        _playerCount = 0;
        for (uint32_t i = 0; i < manager._game._NumPlayers; i++)
            AddPlayerInfo(*manager._game.GetPlayerByIndex(i));
        event = NETSTATEEVENT_UPDATE;
    }
    if (GetLocalPlayer()._bIsSpectator)
        _currentfactionCRC = SPECTATOR_FACTION;
    if (_currentfactionCRC != FACTION_CLEAR && count > 0)
        SetMyFactionName(GetLocalPlayer()._bIsSpectator ? SPECTATOR_FACTION : _currentfactionCRC);
    AddTriggers();
    net.Update(event, 0, nullptr);
}

CUIPlayer &CUIPlayerManager::GetLocalPlayer() {
    if (CNetState::Get().IsMultiplayer()) {
        const CNetPlayer *pPlayer = CNetManager::Get()._game.GetLocalPlayer();
        for (unsigned int i = 0; pPlayer && i < _playerCount; i++)
            if (pPlayer->_UserID._UniqueID == _players[i]._playerID._UniqueID)
                return _players[i];
    }
    return _players[0];
}

CUIPlayer &CUIPlayerManager::GetPlayer(uint32_t index) {
    return _players[index < _playerCount ? index : 0];
}

void CUIPlayerManager::SetMyFactionName(CRC factionNameCRC) {
    _currentfactionCRC = factionNameCRC;
    if (!CNetState::Get().IsMultiplayer())
        return;
    if (factionNameCRC != SPECTATOR_FACTION)
        GetLocalPlayer()._bIsSpectator = false;
    GetLocalPlayer()._factionName = factionNameCRC;
}

CRC CUIPlayerManager::GetMyFactionName() {
    return GetLocalPlayer()._factionName;
}

void CUIPlayerManager::FreeAllMySlots() {
    std::vector<unsigned char> slots;
    ForEachHere([&](CNetPlayer &here) { slots.insert(slots.end(), std::begin(here._SlotID), std::end(here._SlotID)); });
    for (unsigned char slot : slots)
        if (slot != 0xff)
            RemoveFromMySlots(slot, true);
}

int CUIPlayerManager::GetMySlotCount() {
    return GetLocalPlayer()._slotCount;
}

void CUIPlayerManager::AddToMySlots(unsigned char slotIdx) {
    if (!_bManualSlotSelection && !CurrentLevel().IsOptional(g_SlotManager.GetCRCFromIndex(slotIdx)))
        return;
    if (HolderHere(slotIdx))
        return;
    CNetPlayer *pPlayer = CNetManager::Get()._game.GetLocalPlayer();
    ForEachHere([&](CNetPlayer &here) {
        if (CountSlots(here._SlotID) < CountSlots(pPlayer->_SlotID))
            pPlayer = &here;
    });
    for (unsigned char &slot : pPlayer->_SlotID)
        if (slot == 0xff) {
            slot = slotIdx;
            CNetState::Get().Update(NETSTATEEVENT_UPDATE, 0, nullptr);
            return;
        }
}

void CUIPlayerManager::RemoveFromMySlots(unsigned char slotIdx, bool bEvenOptional) {
    CNetPlayer *pPlayer = HolderHere(slotIdx);
    if (!pPlayer)
        return;
    int index = 0;
    while (index < 4 && pPlayer->_SlotID[index] != slotIdx)
        index++;
    if (!_bManualSlotSelection && !bEvenOptional &&
            !CurrentLevel().IsOptional(g_SlotManager.GetCRCFromIndex(slotIdx))) {
        if (index < 4) {
            pPlayer->_SlorPriorities[index] = 0xff;
            pPlayer->_SlotID[index] = 0xff;
        }
        return;
    }
    if (index == 4)
        return;
    // The slots behind it move up.
    std::copy(pPlayer->_SlotID + index + 1, pPlayer->_SlotID + 4, pPlayer->_SlotID + index);
    pPlayer->_SlotID[3] = 0xff;
    std::stable_partition(std::begin(pPlayer->_SlotID), std::end(pPlayer->_SlotID),
            [](unsigned char slot) { return slot != 0xff; });
    CNetState::Get().Update(NETSTATEEVENT_UPDATE, 0, nullptr);
}

void CUIPlayerManager::ToggleMySlot(unsigned char slotIdx) {
    if (IsSlotSelected(slotIdx))
        RemoveFromMySlots(slotIdx, false);
    else
        AddToMySlots(slotIdx);
}

bool CUIPlayerManager::IsSlotSelected(unsigned char slotIdx) {
    return slotIdx != 0xff && HolderHere(slotIdx);
}

bool CUIPlayerManager::HasEverybodyHereSlots() {
    bool bAll = true;
    ForEachHere([&](CNetPlayer &here) { bAll &= CountSlots(here._SlotID) > 0; });
    return bAll;
}

bool CUIPlayerManager::IsSlotTaken(unsigned char slotindex) {
    for (unsigned int i = 0; slotindex != 0xff && i < _playerCount; i++)
        if (HoldsSlot(_players[i], slotindex))
            return true;
    return false;
}

bool CUIPlayerManager::IsSlotTakenByMe(unsigned char slotindex) {
    return IsSlotSelected(slotindex);
}

const wchar *CUIPlayerManager::GetSlotStatus(unsigned char slotIdx) {
    for (unsigned int i = 0; slotIdx != 0xff && i < _playerCount; i++)
        if (HoldsSlot(_players[i], slotIdx))
            return _players[i].GetPlayerName();
    return LocationGetString("UI.MPLobby.Available");
}

void CUIPlayerManager::ToggleSpectatorSlot() {
    CUIPlayer &player = GetLocalPlayer();
    if (player._bIsSpectator) {
        player._bIsSpectator = false;
    } else {
        int here = 0;
        ForEachHere([&](CNetPlayer &) { here++; });
        if (GetAvailableSpectatorSlots() < here)
            return;
        player._bIsSpectator = true;
        std::fill(std::begin(player._slotPriorites), std::end(player._slotPriorites), 0xff);
        std::fill(std::begin(player._acquiredSlots), std::end(player._acquiredSlots), 0xff);
    }
    ForEachHere([&](CNetPlayer &here) {
        here.SetSpectatorFlag(player._bIsSpectator);
        for (uint32_t i = 0; i < 4; i++) {
            here.SetSlotPriority(i, player._slotPriorites[i]);
            here.SetSlotID(i, player._acquiredSlots[i]);
        }
    });
    CNetState::Get().Update(NETSTATEEVENT_UPDATE, 0, nullptr);
}

int CUIPlayerManager::GetAvailableSpectatorSlots() {
    int spectators = 0;
    for (unsigned int i = 0; i < _playerCount; i++)
        spectators += _players[i]._bIsSpectator;
    return std::min(8 - CurrentLevel().count, 8 - Get().GetPlayerWithFactions()) - spectators;
}

const wchar *CUIPlayerManager::GetSpectatorSlotStatus(uint32_t index) {
    uint32_t spectator = 0;
    for (unsigned int i = 0; i < _playerCount; i++)
        if (_players[i]._bIsSpectator && spectator++ == index)
            return _players[i].GetPlayerName();
    return LocationGetString("UI.MPLobby.Available");
}

bool CUIPlayerManager::IsSpectatorFactionMine(uint32_t index) {
    uint32_t spectator = 0;
    for (unsigned int i = 0; i < _playerCount; i++)
        if (_players[i]._bIsSpectator && spectator++ == index)
            return &GetLocalPlayer() == &_players[i];
    return false;
}

int CUIPlayerManager::GetPlayerCount() {
    return _playerCount;
}

int CUIPlayerManager::GetPlayerWithFactions() {
    int count = 0;
    for (unsigned int i = 0; i < _playerCount; i++)
        count += _players[i]._factionName != FACTION_CLEAR && _players[i]._factionName != SPECTATOR_FACTION;
    return count;
}

const wchar *CUIPlayerManager::GetPlayerGamerTag(int index) {
    return _players[index].GetPlayerName();
}

bool CUIPlayerManager::IsSelectionComplete() {
    const CamLevel &level = CurrentLevel();
    int taken = 0;
    for (unsigned int i = 0; i < _playerCount; i++)
        for (unsigned char slot : _players[i]._acquiredSlots)
            taken += slot != 0xff && !level.IsOptional(g_SlotManager.GetCRCFromIndex(slot));
    return taken == level.GetRequiredSlots();
}

void CUIPlayerManager::AddTriggers() {
    _triggers.RemoveAll();
    if (!CNetState::Get().IsMultiplayer())
        return;
    const CCampaign &campaign = CCampaignManager::Get().GetCampaign(CSettings::Get().GetCurrentCampaign());
    const CamChapter &chapter = campaign._Chapters[0];
    for (int i = 0; i < chapter.paramCount; i++)
        if (chapter.params[i].count == -1)
            _triggers.Append(chapter.params[i].triggers[0]);
}

void CUIPlayerManager::AddTrigger(CRC triggerName) {
    _triggers.Append(triggerName);
}

void CUIPlayerManager::RemoveTrigger(CRC triggerName) {
    _triggers.Remove(triggerName);
}

void CUIPlayerManager::RemoveAllTriggers() {
    _triggers.RemoveAll();
}

bool CUIPlayerManager::IsGameAborted() {
    return CScoreManager::Get()._bGameAborted;
}

bool CUIPlayerManager::HasHostEnded() {
    return _bHasHostEnded;
}

void CUIPlayerManager::SetHostEnded(bool flag) {
    _bHasHostEnded = flag;
}

CUIPlayerManager::CUIPlayerManager()
    : _playerCount(0), _levelName(-1), _currentfactionCRC(FACTION_CLEAR), _spectatorVisibleFlag(false),
      _manualSlotSelectionFlag(false), _recycleGamesFlag(false), _bShowOptionalSlots(false), _bUpdate(false),
      _bManualSlotSelection(true), _bPrioritiesChanged(false), _bHasHostEnded(false) {
}

CUIPlayerManager::~CUIPlayerManager() {
    _triggers.RemoveAll();
}

bool CUIPlayerManager::IsSquadControls() {
    const CFaction *pFaction = CFactionManager::Get().GetFaction(GetLocalPlayer()._factionName);
    return !pFaction || pFaction->_bUseSquadInterface;
}

int CUIPlayerManager::GetPlayerIndex(CUIPlayer *pPlayer) {
    for (int i = 0; i < 8; i++)
        if (pPlayer == &_players[i])
            return i;
    return -1;
}

bool CUIPlayerManager::PlayerSlotsDistributed() {
    for (unsigned int i = 0; i < _playerCount; i++)
        if (_players[i].GetNextAvailableSlotID() != 0xff && _players[i].GetAssignedSlotCount() < 4)
            return false;
    return true;
}

// One slot at a time to those with the fewest
void CUIPlayerManager::AssignSlots() {
    while (!PlayerSlotsDistributed()) {
        const int least = CalcMinSlotAssignement();
        for (unsigned int i = 0; i < _playerCount; i++) {
            CUIPlayer &player = _players[i];
            if (!player._bIsSpectator && player.GetAssignedSlotCount() == least)
                player.AssignSlot(player.GetNextAvailableSlotID());
        }
    }
}

int CUIPlayerManager::CalcMinSlotAssignement() {
    int least = 4;
    for (unsigned int i = 0; i < _playerCount; i++)
        if (_players[i].GetNextAvailableSlotID() != 0xff && !_players[i]._bIsSpectator)
            least = std::min(least, _players[i].GetAssignedSlotCount());
    return least;
}

// "left the game", "joined the game" in the lobby's ticker
void CUIPlayerManager::CheckForPlayerChange() {
    switch (CNetState::Get().GetState()) {
    case NETSTATE_BRIEFING:
    case NETSTATE_SETTINGS:
    case NETSTATE_FACTIONSELECTION:
    case NETSTATE_SLOTSELECTION:
    case NETSTATE_PLAYERS:
    case NETSTATE_PRIORITYSELECTION:
    case NETSTATE_GAMELOBBY: break;
    default: return;
    }
    CNetGame &game = CNetManager::Get()._game;
    const uint32_t count = game._NumPlayers;
    for (unsigned int i = 0; i < _playerCount; i++) {
        bool found = false;
        for (uint32_t k = 0; k < count && !found; k++) {
            const CNetPlayer *pPlayer = game.GetPlayerByIndex(k);
            found = pPlayer && pPlayer->_UserID._UniqueID == _players[i]._playerID._UniqueID;
        }
        if (!found)
            AddPlayerMessage(g_SHLPlayerTicker, "code.mp.leftgame", _players[i].GetPlayerName());
    }
    for (uint32_t k = 0; k < count; k++) {
        const CNetPlayer *pPlayer = game.GetPlayerByIndex(k);
        bool found = !pPlayer;
        for (unsigned int i = 0; i < _playerCount && !found; i++)
            found = _players[i]._playerID._UniqueID == pPlayer->_UserID._UniqueID;
        if (!found) {
            wchar name[kNameSize];
            str::Copy(name, pPlayer->_szPlayerName, kNameSize);
            AddPlayerMessage(g_SHLPlayerTicker, "code.mp.joinedgame", name);
        }
    }
}

void CPlayerManager::SetSpectatorFactionName(CRC NameCRC) {
    *_spectatorFactionCRC = NameCRC;
    UpdateSpectatorControlList();
}

void CPlayerManager::UpdateSpectatorControlList() {
    _SpectatorControlList->RemoveAll();
    CFactionManager &factions = CFactionManager::Get();
    const CFaction *pFaction = factions.GetFaction(*_spectatorFactionCRC);
    if (!pFaction)
        return;
    for (auto *pName = pFaction->_slotNames.first; pName; pName = pName->next) {
        const CSlot *pSlot = factions.GetSlot(pName->info);
        for (auto *pGroupName = pSlot ? pSlot->_GroupNames.first : nullptr; pGroupName; pGroupName = pGroupName->next) {
            const CGroupDefinition *pGroup = CGroupManager::Get().GetGroupDefinition(pGroupName->info);
            for (auto *pNode = pGroup ? pGroup->_coreList.first : nullptr; pNode; pNode = pNode->next)
                _SpectatorControlList->Append(pNode->info);
        }
    }
}

const ZeroList<CCore *> &CPlayerManager::GetViewableCoreList(bool bIsSpectator) {
    return bIsSpectator ? *_SpectatorControlList : Get().GetLocalPlayer()->_controlledCoreList;
}

CPlayer::CPlayer()
    : _slotPriorites{0xff, 0xff, 0xff, 0xff}, _bHasFlag(false), _bIsSpectator(false), _bInGame(true) {
    const CamFaction &faction = CurrentLevel().GetSinglePlayerFaction();
    _cFactionName = faction.name;
    for (int i = 0; i < faction.count; i++) {
        CSlot *pSlot = CFactionManager::Get().GetSlot(faction.slots[i].name);
        if (!pSlot)
            continue;
        _slotList.Append(pSlot);
        if (_cFactionName == FACTION_CLEAR)
            _cFactionName = CurrentLevel().GetFactionNameFromSlotName(faction.slots[i].name);
    }
    str::Copy(_playerName, CProfileManager::Get().GetCurrentProfileName().GetString(), kNameSize);
}

CPlayer::CPlayer(const CNetPlayer *pNetPlayer)
    : _slotPriorites{}, _playerName{}, _bHasFlag(false), _bIsSpectator(false), _bInGame(false) {
    if (!pNetPlayer)
        return;
    _playerID = pNetPlayer->_UserID;
    _cFactionName = pNetPlayer->_bSpectator ? SPECTATOR_FACTION : FACTION_CLEAR;
    for (unsigned char index : pNetPlayer->_SlotID) {
        if (index == 0xff)
            continue;
        const CRC slotName = g_SlotManager.GetCRCFromIndex(index);
        CSlot *pSlot = CFactionManager::Get().GetSlot(slotName);
        if (!pSlot)
            continue;
        _slotList.Append(pSlot);
        if (_cFactionName == FACTION_CLEAR)
            _cFactionName = CurrentLevel().GetFactionNameFromSlotName(slotName);
    }
    str::Copy(_playerName, pNetPlayer->_szPlayerName, kNameSize);
    _bInGame = true;
    _bIsSpectator = pNetPlayer->_bSpectator;
    std::copy(std::begin(pNetPlayer->_SlorPriorities), std::end(pNetPlayer->_SlorPriorities), _slotPriorites);
}

// The soldiers of the player's slots; with the squad interface only those in one of the faction's four teams
void CPlayer::UpdateControlledCoreList() {
    _controlledCoreList.RemoveAll();
    const CFaction *pFaction = CFactionManager::Get().GetFaction(_cFactionName);
    if (!pFaction)
        return;
    CGroupManager &groups = CGroupManager::Get();
    CGroupDefinition *teams[4] = {groups.GetGroupDefinition(pFaction->_alphaGroup),
            groups.GetGroupDefinition(pFaction->_bravoGroup), groups.GetGroupDefinition(pFaction->_charlieGroup),
            groups.GetGroupDefinition(pFaction->_deltaGroup)};
    for (auto *pSlot = _slotList.first; pSlot; pSlot = pSlot->next)
        for (auto *pName = pSlot->info->_GroupNames.first; pName; pName = pName->next) {
            CGroupDefinition *pGroup = groups.GetGroupDefinition(pName->info);
            for (auto *pNode = pGroup ? pGroup->_coreList.first : nullptr; pNode; pNode = pNode->next) {
                CCore *pCore = pNode->info;
                const bool controlled = !pFaction->_bUseSquadInterface ||
                        std::any_of(std::begin(teams), std::end(teams),
                                [pCore](CGroupDefinition *pTeam) { return pTeam && pTeam->ContainsCore(pCore); });
                if (!controlled)
                    continue;
                pCore->_pControllingPlayer = this;
                _controlledCoreList.Append(pCore);
                HUDFacade::SoldierSpawned(pCore, false);
            }
        }
}

CPlayer::~CPlayer() {
    _controlledCoreList.RemoveAll();
    _slotList.RemoveAll();
}

int CPlayer::GetTicketCount() {
    int tickets = 0;
    for (auto *pNode = _slotList.first; pNode && tickets >= 0; pNode = pNode->next)
        tickets = pNode->info->_iSpawnTickets < 0 ? -1 : tickets + pNode->info->_iSpawnTickets;
    return tickets;
}

bool CPlayer::HasSlot(CSlot *pSlot) {
    return pSlot && _slotList.CalcIndex(pSlot) >= 0;
}

void CPlayer::AddSlot(CSlot *pSlot) {
    if (pSlot && !HasSlot(pSlot))
        _slotList.Append(pSlot);
}

CSlot *CPlayer::GetNextAvailableRequestedSlot() {
    for (unsigned char index : _slotPriorites) {
        CSlot *pSlot = index == 0xff ? nullptr : CFactionManager::Get().GetSlot(g_SlotManager.GetCRCFromIndex(index));
        if (pSlot && !CPlayerManager::Get().SlotTaken(pSlot))
            return pSlot;
    }
    return nullptr;
}

CPlayerManager &CPlayerManager::Get() {
    return fsw::Once([]() -> auto & {
        static CPlayerManager me;
        return me;
    });
}

CPlayerManager::CPlayerManager() : _bAutomaticSlotSelection(false) {
    *_spectatorFactionCRC = FACTION_CLEAR;
}

CPlayerManager::~CPlayerManager() {
    Cleanup();
}

void CPlayerManager::Cleanup() {
    _PlayerList.DeleteAll();
    local_players::ForEach([&] {
        *_spectatorFactionCRC = FACTION_CLEAR;
        _SpectatorControlList->RemoveAll();
    });
}

void CPlayerManager::InitializePlayerData(CNetGame &netGame) {
    _PlayerList.DeleteAll();
    const uint32_t count = netGame._NumPlayers;
    _bAutomaticSlotSelection = !netGame._bManualSlotSelection;
    if (!count)
        _PlayerList.Append(new CPlayer);
    for (uint32_t i = 0; i < count; i++)
        AddPlayer(netGame.GetPlayerByIndex(i));
    UpdateAllControlLists();
}

void CPlayerManager::AddPlayer(CNetPlayer *pNetPlayer) {
    _PlayerList.Append(new CPlayer(pNetPlayer));
}

CPlayer *CPlayerManager::GetPlayer(const CNetPlayer *pNetPlayer) {
    return pNetPlayer ? GetPlayer(pNetPlayer->_UserID._UniqueID) : nullptr;
}

CPlayer *CPlayerManager::GetPlayer(const CNetUserID &netUserID) {
    return GetPlayer(netUserID._UniqueID);
}

CPlayer *CPlayerManager::GetPlayer(uint32_t iNetUniqueID) {
    for (auto *pNode = _PlayerList.first; pNode; pNode = pNode->next)
        if (pNode->info->_playerID._UniqueID == iNetUniqueID)
            return pNode->info;
    return nullptr;
}

CPlayer *CPlayerManager::GetPlayer(CSlot *pSlot) {
    for (auto *pNode = _PlayerList.first; pNode; pNode = pNode->next)
        if (pNode->info->_slotList.CalcIndex(pSlot) >= 0)
            return pNode->info;
    return nullptr;
}

// Ours, to the one of two players who is left: that he has two squads now would be a riddle.
static void TellAlone(const char *key) {
    const CPlayer *pLeft = nullptr;
    for (auto *pNode = CPlayerManager::Get()._PlayerList.first; pNode; pNode = pNode->next) {
        if (!pNode->info->_bInGame || pNode->info->_bIsSpectator)
            continue;
        if (pLeft)
            return;
        pLeft = pNode->info;
    }
    if (pLeft && pLeft->_slotList.count == 2)
        HUDObjectiveBox->ShowNotice(key, 5.0f);
}

// His vehicles and soldiers die unless the slot is needed; the others share his slots.
void CPlayerManager::PlayerDisconnected(uint32_t iUniqueID) {
    CPlayer *pDroppedPlayer = GetPlayer(iUniqueID);
    if (!pDroppedPlayer)
        return;
    pDroppedPlayer->_bInGame = false;
    // The original ends a campaign played together when one goes. Here the others take over his squads and go on.
    const bool bTogether = !AsOriginal() && !CCampaignManager::Get().IsVSMultiplayer();
    if (bTogether)
        TakeOverSlots(*pDroppedPlayer);
    for (auto *pSlot = pDroppedPlayer->_slotList.first; pSlot; pSlot = pSlot->next) {
        if (pSlot->info->_bRequired)
            continue;
        for (auto *pName = pSlot->info->_GroupNames.first; pName; pName = pName->next) {
            const CGroupDefinition *pGroup = CGroupManager::Get().GetGroupDefinition(pName->info);
            for (auto *pNode = pGroup ? pGroup->_coreList.first : nullptr; pNode; pNode = pNode->next) {
                CCore *pCore = pNode->info;
                if (pCore->_coreState == CCore::CSTATE_INACTIVE)
                    continue;
                CAIVehicle *pVehicle = pCore->_eType == CCore::CT_VEHICLE && pCore->_pActor ? pCore->_pActor->GetVehiclePtr() : nullptr;
                if (pVehicle)
                    pVehicle->Kill();
                else
                    CSpawnManager::Get().KillCore(pCore, false);
            }
        }
    }
    if (_bAutomaticSlotSelection)
        ReassignSlots();
    AddPlayerMessage(*g_HUDMessageTicker, "code.mp.leftgame", pDroppedPlayer->_playerName);
    if (bTogether && CNetState::Get()._bNetworking)
        TellAlone(CNetManager::Get().TakeLeft(iUniqueID) ? "ui.port.mp.partnerleft" : "ui.port.mp.connectionlost");
    CScoreManager &score = CScoreManager::Get();
    if (!score._bGameAborted && AbortConditionsMet(pDroppedPlayer)) {
        score._bWantDisplay = true;
        score._bGameAborted = true;
    }
}

// To the others on his side, one squad after the other to who has the fewest; nobody left: they stay his.
void CPlayerManager::TakeOverSlots(CPlayer &dropped) {
    while (dropped._slotList.first) {
        CPlayer *pLeast = nullptr;
        for (auto *pNode = _PlayerList.first; pNode; pNode = pNode->next) {
            CPlayer &player = *pNode->info;
            if (player._bInGame && !player._bIsSpectator && player._cFactionName == dropped._cFactionName
                    && (!pLeast || player._slotList.count < pLeast->_slotList.count))
                pLeast = &player;
        }
        if (!pLeast)
            return;
        pLeast->AddSlot(dropped._slotList.first->info);
        dropped._slotList.RemoveFirst();
    }
    UpdateAllControlLists();
}

// Against each other: over when one faction is left. Chosen slots or together: over at once.
bool CPlayerManager::AbortConditionsMet(const CPlayer *pDroppedPlayer) {
    if (!pDroppedPlayer || pDroppedPlayer->_cFactionName == SPECTATOR_FACTION)
        return false;
    if (!AsOriginal() && !CCampaignManager::Get().IsVSMultiplayer()) {
        for (auto *pNode = _PlayerList.first; pNode; pNode = pNode->next)
            if (pNode->info->_bInGame && !pNode->info->_bIsSpectator)
                return false;
        return true;
    }
    if (_bAutomaticSlotSelection && CCampaignManager::Get().IsVSMultiplayer()) {
        CRC left;
        bool any = false;
        for (auto *pNode = _PlayerList.first; pNode; pNode = pNode->next) {
            const CPlayer &player = *pNode->info;
            if (!player._bInGame || player._cFactionName == SPECTATOR_FACTION)
                continue;
            if (any && left != player._cFactionName)
                return false;
            left = player._cFactionName;
            any = true;
        }
    }
    return true;
}

CPlayer *CPlayerManager::GetLocalPlayer() {
    if (CNetState::Get().IsMultiplayer())
        if (const CNetPlayer *pPlayer = CNetManager::Get()._game.GetLocalPlayer())
            return GetPlayer(pPlayer);
    return _PlayerList.count > 0 ? _PlayerList.first->info : nullptr;
}

bool CPlayerManager::IsSquadControls() {
    const CFaction *pFaction = CFactionManager::Get().GetFaction(GetLocalPlayer()->_cFactionName);
    return pFaction && pFaction->_bUseSquadInterface;
}

void CPlayerManager::UpdateAllControlLists() {
    for (auto *pNode = _PlayerList.first; pNode; pNode = pNode->next)
        if (pNode->info->_bInGame)
            pNode->info->UpdateControlledCoreList();
    local_players::ForEach([&] { UpdateSpectatorControlList(); });
}

void CPlayerManager::ReassignSlots() {
    while (!PlayerSlotsDistributed()) {
        const int least = CalcMinSlotAssignement();
        for (auto *pNode = _PlayerList.first; pNode; pNode = pNode->next) {
            CPlayer &player = *pNode->info;
            if (player._bInGame && !player._bIsSpectator && player._slotList.count == least)
                player.AddSlot(player.GetNextAvailableRequestedSlot());
        }
    }
    UpdateAllControlLists();
}

void CPlayerManager::DespawnSlot(CSlot *pSlot) {
    for (auto *pName = pSlot ? pSlot->_GroupNames.first : nullptr; pName; pName = pName->next) {
        const CGroupDefinition *pGroup = CGroupManager::Get().GetGroupDefinition(pName->info);
        for (auto *pNode = pGroup ? pGroup->_coreList.first : nullptr; pNode; pNode = pNode->next) {
            const CCore *pCore = pNode->info;
            if ((pCore->_eType != CCore::CT_CIVILIAN && pCore->_eType != CCore::CT_SOLDIER) || !pCore->_pScript)
                continue;
            if (CGroupMemberScript *pMember = static_cast<CHumanScript *>(pCore->_pScript)->GetGroupMemberScript())
                pMember->BeginDespawn();
        }
    }
}

bool CPlayerManager::PlayerSlotsDistributed() {
    for (auto *pNode = _PlayerList.first; pNode; pNode = pNode->next)
        if (pNode->info->_bInGame && pNode->info->GetNextAvailableRequestedSlot() && pNode->info->_slotList.count < 4)
            return false;
    return true;
}

int CPlayerManager::CalcMinSlotAssignement() {
    int least = 4;
    for (auto *pNode = _PlayerList.first; pNode; pNode = pNode->next) {
        CPlayer &player = *pNode->info;
        if (player._bInGame && !player._bIsSpectator && player.GetNextAvailableRequestedSlot())
            least = std::min(least, player._slotList.count);
    }
    return least;
}

bool CPlayerManager::SlotTaken(CSlot *pSlot) {
    for (auto *pNode = _PlayerList.first; pSlot && pNode; pNode = pNode->next)
        if (pNode->info->_bInGame && pNode->info->HasSlot(pSlot))
            return true;
    return false;
}

void CPlayerManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_TYPE_SAVE:
        pStream->WriteCRC(*_spectatorFactionCRC);
        pStream->WriteBit(_bAutomaticSlotSelection);
        pStream->WriteI32(static_cast<uint32_t>(_PlayerList.count));
        break;
    case LSP_TYPE_LOAD:
        _PlayerList.DeleteAll();
        *_spectatorFactionCRC = pStream->ReadCRC();
        _bAutomaticSlotSelection = pStream->ReadBit();
        for (int count = static_cast<int>(pStream->ReadI32()); count > 0; count--)
            _PlayerList.Append(new CPlayer);
        break;
    case LSP_LINK_SAVE:
        pStream->WriteI32(static_cast<uint32_t>(_SpectatorControlList->count));
        for (auto *pNode = _SpectatorControlList->first; pNode; pNode = pNode->next)
            pStream->WriteCRC(pNode->info->_cCoreName);
        break;
    case LSP_LINK_LOAD:
        for (int count = static_cast<int>(pStream->ReadI32()); count > 0; count--)
            if (CCore *pCore = CSpawnManager::Get().GetCore(pStream->ReadCRC()))
                _SpectatorControlList->Append(pCore);
        break;
    default: return;
    }
    for (auto *pNode = _PlayerList.first; pNode; pNode = pNode->next)
        pNode->info->LoadSave(pStream, pass);
}

void CPlayer::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_TYPE_SAVE:
        for (unsigned char slot : _slotPriorites)
            pStream->WriteI8(slot);
        pStream->WriteCRC(_cFactionName);
        for (int i = 0; i < 16; i++) {  // as many as the original's names had
            const wchar c = _playerName[i];
            pStream->WriteI8(static_cast<unsigned char>(c & 0xff));
            pStream->WriteI8(static_cast<unsigned char>(c >> 8));
        }
        pStream->WriteBit(_bHasFlag);
        pStream->WriteBit(_bIsSpectator);
        pStream->WriteBit(_bInGame);
        pStream->WriteI32(_playerID._UniqueID);
        break;
    case LSP_TYPE_LOAD:
        for (unsigned char &slot : _slotPriorites)
            slot = pStream->ReadI8();
        _cFactionName = pStream->ReadCRC();
        std::fill(std::begin(_playerName), std::end(_playerName), wchar(0));
        for (int i = 0; i < 16; i++) {
            wchar &c = _playerName[i];
            c = pStream->ReadI8();
            c = static_cast<wchar>(c | pStream->ReadI8() << 8);
        }
        _bHasFlag = pStream->ReadBit();
        _bIsSpectator = pStream->ReadBit();
        _bInGame = pStream->ReadBit();
        _playerID._UniqueID = pStream->ReadI32();
        break;
    case LSP_LINK_SAVE:
        pStream->WriteI32(static_cast<uint32_t>(_slotList.count));
        for (auto *pNode = _slotList.first; pNode; pNode = pNode->next)
            pStream->WriteCRC(pNode->info->_crcSlotName);
        pStream->WriteI32(static_cast<uint32_t>(_controlledCoreList.count));
        for (auto *pNode = _controlledCoreList.first; pNode; pNode = pNode->next)
            pStream->WriteCRC(pNode->info->_cCoreName);
        break;
    case LSP_LINK_LOAD:
        _slotList.RemoveAll();
        _controlledCoreList.RemoveAll();
        for (int count = static_cast<int>(pStream->ReadI32()); count > 0; count--)
            if (CSlot *pSlot = CFactionManager::Get().GetSlot(pStream->ReadCRC()))
                _slotList.Append(pSlot);
        for (int count = static_cast<int>(pStream->ReadI32()); count > 0; count--)
            if (CCore *pCore = CSpawnManager::Get().GetCore(pStream->ReadCRC()))
                _controlledCoreList.Append(pCore);
        break;
    default: break;
    }
}

// The campaign played together goes on alone: everything to the local player
void CPlayerManager::ReassignCoopSlots() {
    if (CPlayer *pLocal = GetLocalPlayer())
        for (auto *pNode = _PlayerList.first; pNode; pNode = pNode->next) {
            CPlayer &player = *pNode->info;
            if (&player == pLocal)
                continue;
            player._bInGame = false;
            for (auto *pSlot = player._slotList.first; pSlot; pSlot = pSlot->next)
                pLocal->AddSlot(pSlot->info);
            player._slotList.RemoveAll();
        }
    UpdateAllControlLists();
}

void CUIPlayerManager::SetUpdateFlag(bool value) {
    _bUpdate = value;  // inlined
}

CUIPlayer *CUIPlayerManager::GetPlayerArray() {
    return _players;  // inlined
}

void CUIPlayerManager::ApplyTriggers() {}

bool CUIPlayerManager::GetManualSlotSelection() const {
    return _bManualSlotSelection;  // inlined
}

void CUIPlayerManager::SetManualSlotSelection(bool value) {
    _bManualSlotSelection = value;  // inlined
}

bool CUIPlayerManager::HasPrioritiesChanged() const {
    return _bPrioritiesChanged;  // inlined
}

void CUIPlayerManager::SetPrioritiesChanged(bool value) {
    _bPrioritiesChanged = value;  // inlined
}

void CUIPlayerManager::SetSelectedPlayersUserID(const CNetUserID &value) {
    _selectedPlayersUserID = value;  // inlined
}

const CNetUserID &CUIPlayerManager::GetSelectedPlayersUserID() {
    return _selectedPlayersUserID;  // inlined
}

void CUIPlayerManager::SetShowOptionalSlots(bool value) {
    _bShowOptionalSlots = value;  // inlined
}

bool CUIPlayerManager::GetShowOptionalSlots() {
    return _bShowOptionalSlots;  // inlined
}

CUIPlayer::~CUIPlayer() = default;

bool CUIPlayer::IsReady() {
    return _bIsReady;  // inlined
}

const ZeroList<CPlayer *> &CPlayerManager::GetPlayerList() {
    return _PlayerList;
}

CRC CPlayerManager::GetSpectatorFactionName() const {
    return *_spectatorFactionCRC;  // inlined
}

const ZeroList<CCore *> &CPlayerManager::GetSpectatorControlList() {
    return *_SpectatorControlList;
}

void CPlayer::ClearSlotList() {
    _slotList.RemoveAll();  // inlined
}

const CNetUserID &CPlayer::GetNetUserID() const {
    return _playerID;  // inlined
}

CRC CPlayer::GetFaction() const {
    return _cFactionName;  // inlined
}

const wchar *CPlayer::GetPlayerName() const {
    return _playerName;
}

const ZeroList<CCore *> &CPlayer::GetControlledCoreList() {
    return _controlledCoreList;
}

const ZeroList<CSlot *> &CPlayer::GetSlotList() {
    return _slotList;
}

bool CPlayer::IsSpectator() const {
    return _bIsSpectator;  // inlined
}

void CPlayer::SetInGame(bool value) {
    _bInGame = value;  // inlined
}

bool CPlayer::IsInGame() const {
    return _bInGame;  // inlined
}

void CPlayer::SetHasFlag(bool value) {
    _bHasFlag = value;  // inlined
}

bool CPlayer::GetHasFlag() const {
    return _bHasFlag;  // inlined
}

}  // namespace fswth
