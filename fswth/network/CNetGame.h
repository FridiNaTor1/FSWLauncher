#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/network/CNetPlayer.h"
#include "fswth/network/CNetSessionKey.h"

namespace fswth {

class CNetGame {
public:
    CNetGame(const CNetGame &rhs);
    CNetGame();
    ~CNetGame();
    const wchar *GetName() const;
    void SetLevel(const CRC);
    CRC GetLevel() const;
    void SetMaxPlayers(const uint32_t);
    uint32_t GetMaxPlayers() const;
    CNetPlayer *GetPlayerByIndex(const uint32_t index);
    CNetPlayer *GetPlayerByUniqueID(const uint32_t UniqueID);
    CNetPlayer *GetPlayerByUserID(const CNetUserID &rUserID);
    CNetPlayer *GetPlayerByInAddr(const in_addr &rInAddr);
    CNetPlayer *GetHostPlayer();
    CNetPlayer *GetLocalPlayer();
    CNetPlayer *GetLocalPlayer(int index);
    int GetLocalIndex(uint32_t UniqueID) const;
    uint32_t GetNumPlayers() const;
    bool IsEveryoneReady() const;
    void ClearReady();
    void SetLocked(const bool);
    bool IsLocked() const;
    void SetManualSlotSelection(const bool);
    bool IsManualSlotSelection() const;
    void SetAllowSpectators(const bool);
    bool IsAllowSpectators() const;
    void AutoRecycleGames(const bool);
    bool IsAutoRecycleGames() const;
    void SetDifficulty(const uint32_t);
    uint32_t GetDifficulty() const;
    bool IsGore() const;
    CNetPlayer *SetHost(const CNetPlayer *pHost, const bool bLocalPlayer);
    CNetPlayer *SetPlayer(const CNetPlayer *pFindPlayer, const bool bLocalPlayer);
    void RemovePlayer(const uint32_t index, const bool bLocalPlayer);
    void Clear();
    bool InitSession(const char *pszHostGamerTag, const _XUID &xuidHost, const XNKID &sessionID,
            const XNKEY &exchangeKey);
    bool InitSession(const char *pszHostGamerTag, const _XUID &xuidHost);
    bool InitSession(const char *pszHostGamerTag);
    bool RegisterClient();
    CNetSessionKey &GetSessionKey();
    uint32_t GetGameUniqueID();
    CNetGame &operator=(const CNetGame &) = default;

    CNetSessionKey _key;
    CNetPlayer _Player[8];
    wchar _wszGameName[32];
    uint32_t _GameUniqueID;
    CRC _crcLevel;
    uint32_t _Version;  // not in the original: the host's CNetHandshake::kVersion
    uint32_t _Content;  // not in the original: the host's game_content::Of(_crcLevel), 0: not known
    uint32_t _HostIndex : 4;
    uint32_t _NumPlayers : 4;
    uint32_t _MaxPlayers : 4;
    uint32_t _Difficulty : 2;
    bool _bLocked : 1;
    bool _bManualSlotSelection : 1;
    bool _bAllowSpectators : 1;
    bool _bAutoRecycleGames : 1;
    bool _bGoreOption : 1;
    bool _bSavepoint : 1;  // not in the original: the host's save of the campaign played together goes on in it
};

}  // namespace fswth
