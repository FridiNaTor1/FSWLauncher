#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/network/CNetTimeStamp.h"

namespace fswth {

class CNetSyncHash {
public:
    static void Update();
    static void UpdateAll(uint32_t turn);  // not in the original: the whole state, for a game over the network
    static void LogParts();  // the last turns' parts on stderr; every machine does it when a session ends by a difference or a loss
    static CNetSyncHash GetGameHash();
    static void SetGameHash(const uint32_t hash);
    static CNetSyncHash GetSoldierHash();
    static CNetSyncHash GetRandomHash();
    static CNetSyncHash GetHavokHash();
    static CNetSyncHash GetScriptHash();
    static CNetSyncHash GetPropHash();
    static CNetSyncHash GetProjectileHash();
    CNetSyncHash(uint32_t);
    CNetSyncHash();
    uint32_t GetFourByteHash() const;
    bool operator==(const CNetSyncHash &) const;
    bool operator!=(const CNetSyncHash &) const;
    CNetSyncHash &operator^=(const CNetSyncHash &);

    uint32_t _hash;
    static uint32_t _gameHash;
};

class CNetSyncEntry {
public:
    CNetSyncEntry();
    ~CNetSyncEntry();
    bool IsReady(const uint32_t NumPeers);
    bool IsSynced(const uint32_t NumPeers);
    bool operator==(const CNetSyncEntry &rEntry) const;

    bool _hasLocal : 1;
    bool _hasPeer[8];
    CNetSyncHash _local;
    CNetSyncHash _peer[8];
    uint32_t _peerUniqueID[8];
    CNetTimeStamp _turn;
};

class CNetSyncHistory {
public:
    CNetSyncHistory(const CNetSyncHistory &) = default;
    CNetSyncHistory();
    const CNetTimeStamp &GetLastSyncedTime() const;
    void AddLocal(const CNetSyncHash &hash, const CNetTimeStamp &turn);
    void AddPeer(const uint32_t UniqueID, const CNetSyncHash &hash, const CNetTimeStamp &turn);
    bool Update(const uint32_t NumPeers);
    void Clear();
    CNetSyncEntry *GetEntryAtTime(const CNetTimeStamp &turn);
    uint32_t GetPeerIndex(const CNetSyncEntry *pEntry, const uint32_t UniqueID);
    CNetSyncHistory &operator=(const CNetSyncHistory &) = default;

    uint32_t _LastTurn;
    CNetTimeStamp _lastSyncedTime;
    ZeroList<CNetSyncEntry> _history;
};

}  // namespace fswth
