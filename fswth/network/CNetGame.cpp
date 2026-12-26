#include "fswth/network/CNetGame.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetHandshake.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/local_session.h"
#include "fswth/network/wire.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/strings.h"
#include "fswth/ui/menusystem/UIGlobals.h"

namespace fswth {

CNetGame::CNetGame() : _crcLevel(-1) {
    Clear();
}

CNetGame::~CNetGame() {
    Clear();
    _key.Clear();
}

CNetGame::CNetGame(const CNetGame &rhs) {
    *this = rhs;
}

// The nth of the players there are
CNetPlayer *CNetGame::GetPlayerByIndex(const uint32_t index) {
    uint32_t player = 0;
    for (CNetPlayer &p : _Player)
        if (!p._bEmpty && player++ == index)
            return &p;
    return nullptr;
}

CNetPlayer *CNetGame::GetPlayerByUniqueID(const uint32_t UniqueID) {
    for (CNetPlayer &p : _Player)
        if (!p._bEmpty && p._UserID._UniqueID == UniqueID)
            return &p;
    return nullptr;
}

CNetPlayer *CNetGame::GetPlayerByUserID(const CNetUserID &rUserID) {
    for (CNetPlayer &p : _Player)
        if (!p._bEmpty && p._UserID.AreUsersIdentical(rUserID))
            return &p;
    return nullptr;
}

CNetPlayer *CNetGame::GetPlayerByInAddr(const in_addr &rInAddr) {
    for (CNetPlayer &p : _Player)
        if (!p._bEmpty && !std::memcmp(&p._inAddr, &rInAddr, sizeof rInAddr))
            return &p;
    return nullptr;
}

CNetPlayer *CNetGame::GetHostPlayer() {
    return _Player[_HostIndex]._bEmpty ? nullptr : &_Player[_HostIndex];
}

// The one whose turn it is of the players at this machine; with more windows than players the first one's
CNetPlayer *CNetGame::GetLocalPlayer() {
    CNetPlayer *pPlayer = GetLocalPlayer(local_players::Current());
    return pPlayer ? pPlayer : GetLocalPlayer(0);
}

// The players at this machine count from 0 in the session's order.
CNetPlayer *CNetGame::GetLocalPlayer(int index) {
    for (CNetPlayer &p : _Player)
        if (!p._bEmpty && p._bLocal && index-- == 0)
            return &p;
    return nullptr;
}

// -1: not at this machine
int CNetGame::GetLocalIndex(uint32_t UniqueID) const {
    int index = 0;
    for (const CNetPlayer &p : _Player) {
        if (p._bEmpty || !p._bLocal)
            continue;
        if (p._UserID._UniqueID == UniqueID)
            return index;
        index++;
    }
    return -1;
}

uint32_t CNetGame::GetNumPlayers() const {
    return _NumPlayers;
}

// All but the host's machine, and there must be one
bool CNetGame::IsEveryoneReady() const {
    if (_NumPlayers < 2)
        return false;
    const uint32_t host = wire::MachineOf(_Player[_HostIndex & 7]._inAddr.S_un.S_addr);
    for (const CNetPlayer &p : _Player)
        if (!p._bEmpty && !p._bHost && wire::MachineOf(p._inAddr.S_un.S_addr) != host && !p._bReady)
            return false;
    return true;
}

void CNetGame::ClearReady() {
    for (CNetPlayer &p : _Player)
        if (!p._bHost && !p._bEmpty)
            p._bReady = false;
}

uint32_t CNetGame::GetGameUniqueID() {
    return ++_GameUniqueID;
}

bool CNetGame::IsGore() const {
    bool gore = true;
    for (const CNetPlayer &p : _Player)
        if (!p._bEmpty)
            gore = gore && p._bGore;
    return gore;
}

CNetPlayer *CNetGame::SetHost(const CNetPlayer *pHost, const bool bLocalPlayer) {
    str::Copy(_wszGameName, CNetState::Get()._wszGameName, 32);
    CNetPlayer *pPlayer = SetPlayer(pHost, bLocalPlayer);
    if (!pPlayer)
        return nullptr;
    _HostIndex = pPlayer->_Index & 0xf;
    pPlayer->_UserID._xuid = pHost->_UserID._xuid;
    pPlayer->SetPlayerName(pHost->_szPlayerName);
    pPlayer->_bHost = true;
    pPlayer->_bSynced = true;
    pPlayer->_bVoicePuckIn = CNetManager::Get()._voice.IsVoicePuckIn();
    pPlayer->_bGore = CUIVideoSettings::Get().GetGore();
    pPlayer->_Rank = 0xffffffff;
    if (CNetService::Get().IsLoggedIn())
        pPlayer->_Rank = CLiveManager::Get().GetPlayerRank(pPlayer->_UserID, true);
    return pPlayer;
}

CNetPlayer *CNetGame::SetPlayer(const CNetPlayer *pFindPlayer, const bool bLocalPlayer) {
    uint32_t index = 0;
    while (index < _NumPlayers && !(_Player[index] == *pFindPlayer))
        index++;
    if (index == _NumPlayers) {
        index = 0;
        while (index < 8 && !_Player[index]._bEmpty)
            index++;
        if (index == 8)
            return nullptr;
        _Player[index] = *pFindPlayer;
        _NumPlayers = (_NumPlayers + 1) & 0xf;
    }
    CNetPlayer &player = _Player[index];
    player._Index = index;
    player._bEmpty = false;
    player._bLocal = bLocalPlayer;
    player._UserID._UniqueID = GetGameUniqueID();
    return &player;
}

void CNetGame::RemovePlayer(const uint32_t index, const bool bLocalPlayer) {
    if (_Player[index]._bEmpty)
        return;
    if (_Player[index]._bLocal) {
        Clear();
        return;
    }
    _Player[index].Clear();
    if (_NumPlayers)
        _NumPlayers = (_NumPlayers - 1) & 0xf;
}

void CNetGame::Clear() {
    for (CNetPlayer &p : _Player)
        p.Clear();
    _bLocked = false;
    _HostIndex = 0;
    _NumPlayers = 0;
    _GameUniqueID = 0;
    _wszGameName[0] = 0;
    _Version = CNetHandshake::kVersion;
    _Content = 0;
    _bSavepoint = false;
    _key.Clear();
}

bool CNetGame::InitSession(const char *pszHostGamerTag) {
    return InitSession(pszHostGamerTag, _XUID{});
}

// The host's own place, and those of the others at this machine
bool CNetGame::InitSession(const char *pszHostGamerTag, const _XUID &xuidHost) {
    Clear();
    if (!_key.Create())
        return false;
    CNetPlayer host;
    host._inAddr.S_un.S_addr = wire::Self();
    host._UserID._xuid = xuidHost;
    host._bEmpty = false;
    host._bConnected = true;
    host.SetPlayerName(pszHostGamerTag);
    CNetPlayer *const pHost = SetHost(&host, true);
    const std::vector<CNetPlayer> party = local_session::PartyPlayers();
    for (size_t i = 1; i < party.size(); i++) {
        CNetPlayer player = party[i];
        player._bSynced = true;
        player._bReady = true;
        player._bConnected = true;
        SetPlayer(&player, true);
    }
    return pHost != nullptr;
}

bool CNetGame::InitSession(const char *pszHostGamerTag, const _XUID &xuidHost, const XNKID &sessionID,
        const XNKEY &exchangeKey) {
    if (!InitSession(pszHostGamerTag, xuidHost))
        return false;
    _key._xnHostKeyID = sessionID;
    _key._xnHostKeyExchange = exchangeKey;
    return true;
}

// The host's place in the game that was found has his address already.
bool CNetGame::RegisterClient() {
    const CNetPlayer *const pHost = GetHostPlayer();
    if (!pHost || !_key.RegisterWithHost())
        return false;
    wire::SetHost(pHost->_inAddr.S_un.S_addr);
    return true;
}

const wchar *CNetGame::GetName() const {
    return _wszGameName;  // inlined
}

void CNetGame::SetLevel(const CRC value) {
    _crcLevel = value;  // inlined
}

CRC CNetGame::GetLevel() const {
    return _crcLevel;  // inlined
}

void CNetGame::SetMaxPlayers(const uint32_t value) {
    _MaxPlayers = value;  // inlined
}

uint32_t CNetGame::GetMaxPlayers() const {
    return _MaxPlayers;  // inlined
}

void CNetGame::SetLocked(const bool value) {
    _bLocked = value;  // inlined
}

bool CNetGame::IsLocked() const {
    return _bLocked;  // inlined
}

void CNetGame::SetManualSlotSelection(const bool value) {
    _bManualSlotSelection = value;  // inlined
}

bool CNetGame::IsManualSlotSelection() const {
    return _bManualSlotSelection;  // inlined
}

void CNetGame::SetAllowSpectators(const bool value) {
    _bAllowSpectators = value;  // inlined
}

bool CNetGame::IsAllowSpectators() const {
    return _bAllowSpectators;  // inlined
}

void CNetGame::AutoRecycleGames(const bool value) {
    _bAutoRecycleGames = value;  // inlined
}

bool CNetGame::IsAutoRecycleGames() const {
    return _bAutoRecycleGames;  // inlined
}

void CNetGame::SetDifficulty(const uint32_t value) {
    _Difficulty = value;  // inlined
}

uint32_t CNetGame::GetDifficulty() const {
    return _Difficulty;  // inlined
}

CNetSessionKey &CNetGame::GetSessionKey() {
    return _key;  // inlined
}

}  // namespace fswth
