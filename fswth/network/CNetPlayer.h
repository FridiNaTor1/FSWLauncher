#pragma once
#include "fswth/fwd.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

class CNetUserID {
public:
    CNetUserID();
    ~CNetUserID();
    bool operator==(const CNetUserID &rhs) const;
    void Save(CBitStream *pStream);
    void Load(CBitStream *pStream);
    bool AreUsersIdentical(const CNetUserID &rhs) const;
    uint32_t GetUniqueID() const;
    void SetUniqueID(const uint32_t);
    const _XUID &GetXUID() const;
    void SetXUID(const _XUID &xuid);

    uint32_t _UniqueID;
    _XUID _xuid;
};

class CNetPlayer {
public:
    CNetPlayer(const CNetPlayer &) = default;
    CNetPlayer();
    ~CNetPlayer();
    void Clear();
    bool operator==(const CNetPlayer &rhs) const;
    bool IsVoiceBanned() const;
    bool IsVoicePuckIn() const;
    bool IsVoiceThroughSpeakers() const;
    bool IsConnected() const;
    bool IsEmpty() const;
    void SetSynced(const bool);
    bool IsSynced() const;
    bool IsSpectator() const;
    const in_addr &GetInAddr() const;
    void SetInAddr(const in_addr &);
    void SetInAddr(const sockaddr_in &);
    const CNetUserID &GetUserID() const;
    int SetUserID(const CNetUserID &);
    const XNADDR &GetXnAddr() const;
    void SetXnAddr(const XNADDR &);
    const char *GetPlayerName() const;
    void SetPlayerName(const char *pszName);
    void SetPlaying(bool);
    bool IsPlaying() const;
    void SetHost(bool);
    bool IsHost() const;
    void SetLocal(bool);
    bool IsLocal() const;
    void SetReady(bool);
    bool IsReady() const;
    void SetIndex(const uint32_t);
    uint32_t GetIndex() const;
    void SetCaptureObject(bool);
    bool IsCaptureObject() const;
    void SetSlotID(const uint32_t index, const unsigned char id);
    unsigned char GetSlotID(const uint32_t index) const;
    void SetSlotPriority(const uint32_t index, const unsigned char priority);
    unsigned char GetSlotPriority(const uint32_t index) const;
    void SetSpectatorFlag(bool);
    bool IsSpectatorFlag() const;
    void SetRank(const uint32_t);
    uint32_t GetRank() const;
    void SetMute(const bool bMute);
    bool IsMuted() const;
    void SetConnectedToAllPeers(const bool);
    bool IsConnectedToAllPeers() const;
    void SetGore(const bool);
    bool IsGore() const;
    uint32_t GetUniqueID() const;
    void SetVoicePuckIn(const bool);
    void SetVoiceThroughSpeakers(const bool);
    void SetUniqueID(const uint32_t);
    const _XUID &GetXUID() const;
    void SetXUID(const _XUID &);
    CNetPlayer &operator=(const CNetPlayer &) = default;

    CNetUserID _UserID;
    XNADDR _xnAddr;
    in_addr _inAddr;
    unsigned char _SlotID[4];
    unsigned char _SlorPriorities[4];
    char _szPlayerName[kNameSize];
    uint32_t _Index;
    uint32_t _Rank;
    bool _bSynced : 1;
    bool _bPlaying : 1;
    bool _bHost : 1;
    bool _bLocal : 1;
    bool _bEmpty : 1;
    bool _bReady : 1;
    bool _bCaptureObject : 1;
    bool _bSpectator : 1;
    bool _bVoicePuckIn : 1;
    bool _bVoiceThroughSpeakers : 1;
    bool _bConnected : 1;
    bool _bGore : 1;
};

}  // namespace fswth
