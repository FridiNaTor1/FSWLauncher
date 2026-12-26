#include "fswth/network/CNetSyncHash.h"

#include <algorithm>
#include <bit>
#include <cstdio>

#include "fswth/ai/CAIManager.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/network/CNetGame.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetPlayer.h"
#include "fswth/network/player_view.h"
#include "fswth/objects/havok/CRagdoll.h"
#include "fswth/script/CScriptManager.h"

namespace fswth {

uint32_t CNetSyncHash::_gameHash;

CNetSyncEntry::CNetSyncEntry()
    : _hasLocal(false),
      _hasPeer(),
      _peerUniqueID() {}

// Everybody who is still in the game in this turn
bool CNetSyncEntry::IsReady(const uint32_t) {
    const CNetManager &manager = CNetManager::Get();
    for (const CNetPlayer &player : manager._game._Player) {
        if (player._bEmpty || player._bLocal || !manager.IsExpected(player, _turn._netTime))
            continue;
        bool bThere = false;
        for (int peer = 0; peer < 8; peer++)
            bThere |= _hasPeer[peer] && _peerUniqueID[peer] == player._UserID._UniqueID;
        if (!bThere)
            return false;
    }
    return _hasLocal;
}

// The original counted the peers that agree, but nobody asked.
bool CNetSyncEntry::IsSynced(const uint32_t) {
    for (int peer = 0; peer < 8; peer++)
        if (_hasPeer[peer] && !(_peer[peer] == _local))
            return false;
    return true;
}

bool CNetSyncEntry::operator==(const CNetSyncEntry &rEntry) const {
    return _turn == rEntry._turn;
}

void CNetSyncHash::Update() {
    _gameHash = GetHavokHash()._hash;
}

// The last turns' parts: the logs of two machines side by side show the first turn that differs, and in which part. One machine
// is always some turns ahead of the other.
struct HashParts {
    uint32_t turn;
    uint32_t ragdolls, random, soldiers, scripts, projectiles, views;
    uint32_t seeds[4];
};
static HashParts g_Parts[16];

void CNetSyncHash::UpdateAll(uint32_t turn) {
    const CRandomManager &random = CRandomManager::Get();
    HashParts &parts = g_Parts[turn & 15];
    parts = {turn, GetHavokHash()._hash, GetRandomHash()._hash, GetSoldierHash()._hash, GetScriptHash()._hash,
            GetProjectileHash()._hash, player_view::HashState(),
            {random._projectileRand._seed, random._missionRand._seed, random._aiRand._seed, random._propRand._seed}};
    uint32_t hash = 0;
    for (const uint32_t part : {parts.ragdolls, parts.random, parts.soldiers, parts.scripts, parts.projectiles, parts.views})
        hash = std::rotl(hash, 5) * 0x01000193 ^ part;
    _gameHash = hash;
}

static void LogDifference(const CNetSyncEntry &entry) {
    const uint32_t turn = entry._turn._netTime;
    std::fprintf(stderr, "network: the games differ since turn %u (%.1f s): %08x here", turn, turn * 0.33, entry._local._hash);
    for (int peer = 0; peer < 8; peer++)
        if (entry._hasPeer[peer])
            std::fprintf(stderr, ", %08x with player %u", entry._peer[peer]._hash, entry._peerUniqueID[peer]);
    std::fprintf(stderr, "\n");
}

void CNetSyncHash::LogParts() {
    uint32_t last = 0;
    for (const HashParts &parts : g_Parts)
        last = std::max(last, parts.turn);
    for (uint32_t turn = last > 15 ? last - 15 : 1; turn <= last; turn++) {
        const HashParts &p = g_Parts[turn & 15];
        if (p.turn == turn)
            std::fprintf(stderr, "network: turn %u: ragdolls %08x soldiers %08x scripts %08x projectiles %08x views %08x"
                    " random shots %08x mission %08x ai %08x props %08x\n", turn, p.ragdolls, p.soldiers, p.scripts, p.projectiles,
                    p.views, p.seeds[0], p.seeds[1], p.seeds[2], p.seeds[3]);
    }
    for (HashParts &parts : g_Parts)
        parts = {};  // told once, and not again for the next session
}

CNetSyncHash CNetSyncHash::GetGameHash() {
    return CNetSyncHash(_gameHash);
}

void CNetSyncHash::SetGameHash(const uint32_t hash) {
    _gameHash = hash;
}

CNetSyncHash CNetSyncHash::GetSoldierHash() {
    return CNetSyncHash(CAIManager::Get().HashState());
}

CNetSyncHash CNetSyncHash::GetRandomHash() {
    CRandomManager &random = CRandomManager::Get();
    return CNetSyncHash(random._projectileRand._seed ^ random._missionRand._seed ^ random._aiRand._seed ^
            random._propRand._seed);
}

CNetSyncHash CNetSyncHash::GetHavokHash() {
    return CNetSyncHash(CRagdoll::HashRagdollBones());
}

CNetSyncHash CNetSyncHash::GetScriptHash() {
    return CNetSyncHash(CScriptManager::Get().HashState());
}

CNetSyncHash CNetSyncHash::GetPropHash() {
    return CNetSyncHash(0);
}

CNetSyncHash CNetSyncHash::GetProjectileHash() {
    return CNetSyncHash(CProjectileManager::Get().HashState());
}

CNetSyncHistory::CNetSyncHistory()
    : _LastTurn(0),
      _lastSyncedTime(0xffffffff) {}

void CNetSyncHistory::AddLocal(const CNetSyncHash &hash, const CNetTimeStamp &turn) {
    if (CNetSyncEntry *pEntry = GetEntryAtTime(turn)) {
        pEntry->_hasLocal = true;
        pEntry->_local = hash;
        return;
    }
    CNetSyncEntry entry;
    entry._hasLocal = true;
    entry._local = hash;
    entry._turn = turn;
    _history.Append(entry);
}

void CNetSyncHistory::AddPeer(const uint32_t UniqueID, const CNetSyncHash &hash, const CNetTimeStamp &turn) {
    if (CNetSyncEntry *pEntry = GetEntryAtTime(turn)) {
        const uint32_t peer = GetPeerIndex(pEntry, UniqueID);
        pEntry->_hasPeer[peer] = true;
        pEntry->_peer[peer] = hash;
        pEntry->_peerUniqueID[peer] = UniqueID;
        return;
    }
    CNetSyncEntry entry;
    entry._hasPeer[0] = true;
    entry._peer[0] = hash;
    entry._peerUniqueID[0] = UniqueID;
    entry._turn = turn;
    _history.Append(entry);
}

// false: this machine and another one no longer play the same game. The original took the hashes and never compared them.
bool CNetSyncHistory::Update(const uint32_t NumPeers) {
    for (auto it = _history.GetHead(); it.GetNode();) {
        CNetSyncEntry &entry = *it;
        if (static_cast<int32_t>(entry._turn._netTime - _LastTurn) > 1 || !entry.IsReady(NumPeers)) {
            ++it;
            continue;
        }
        if (!entry.IsSynced(NumPeers)) {
            LogDifference(entry);
            return false;
        }
        _LastTurn = entry._turn._netTime;
        _lastSyncedTime = entry._turn;
        _history.Remove(it.GetNode());
        it = _history.GetHead();
    }
    return true;
}

void CNetSyncHistory::Clear() {
    _LastTurn = 0;
    _lastSyncedTime._netTime = 0;
    _history.RemoveAll();
}

CNetSyncEntry *CNetSyncHistory::GetEntryAtTime(const CNetTimeStamp &turn) {
    for (auto it = _history.GetHead(); it.GetNode(); ++it)
        if ((*it)._turn == turn)
            return &*it;
    return nullptr;
}

uint32_t CNetSyncHistory::GetPeerIndex(const CNetSyncEntry *pEntry, const uint32_t UniqueID) {
    for (uint32_t i = 0; i < 8; i++)
        if (pEntry->_hasPeer[i] && pEntry->_peerUniqueID[i] == UniqueID)
            return i;
    for (uint32_t i = 0; i < 8; i++)
        if (!pEntry->_hasPeer[i])
            return i;
    return 0;
}

const CNetTimeStamp &CNetSyncHistory::GetLastSyncedTime() const {
    return _lastSyncedTime;  // inlined
}

CNetSyncHash::CNetSyncHash(uint32_t hash)
    : _hash(hash) {}

CNetSyncHash::CNetSyncHash()
    : _hash(0) {}

uint32_t CNetSyncHash::GetFourByteHash() const {
    return _hash;
}

bool CNetSyncHash::operator==(const CNetSyncHash &o) const {
    return _hash == o._hash;
}

bool CNetSyncHash::operator!=(const CNetSyncHash &o) const {
    return _hash != o._hash;
}

CNetSyncHash &CNetSyncHash::operator^=(const CNetSyncHash &o) {
    _hash ^= o._hash;
    return *this;
}

CNetSyncEntry::~CNetSyncEntry() {}

}  // namespace fswth
