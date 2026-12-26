#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

enum TLeaderBoardType : int {
    eLRanks, eLFriends, eLDemerits,
};
enum TListType : int {
    eLTop, eLNearest, eLBottom,
};

struct CLBPlayer {
    CLBPlayer();

    wchar _name[17];
    wchar _perf[9];
    uint32_t _medals[5];
    uint32_t _reprimands;
    uint32_t _featCount;
    int _feats[32];
    uint32_t _rank;
};

class CUILeaderBoardManager {
public:
    CUILeaderBoardManager(const CUILeaderBoardManager &) = default;
    CUILeaderBoardManager();
    ~CUILeaderBoardManager();
    static void Cleanup();
    static CUILeaderBoardManager &Get();
    void SetCampaignName(CRC);
    CRC GetCampaignName();
    void SetLeaderBoardID(int id);
    int GetLeaderBoardID();
    void SetSelectedPlayerIndex(uint32_t index);
    uint32_t GetSelectedPlayerIndex();
    uint32_t GetPivot();
    void SetPivot(uint32_t);
    bool MoveUp(uint32_t &itemIndex);
    bool MoveDown(uint32_t &itemIndex);
    bool GetNeedsUpdate();
    void SetNeedsUpdate(bool);
    void SetNumEntries(int);
    int GetNumEntries();
    void SetLeaderBoardType(TLeaderBoardType);
    TLeaderBoardType GetLeaderBoardType();
    void SetListType(TListType);
    TListType GetListType();
    bool IsInGameLobby();
    void SetIsInGameLobby(bool);
    void SetResetToPivot(bool);
    bool IsLastItem() const;
    bool IsFirstPage() const;
    void SetMyRank();
    int GetMyRank();
    void UpdatePlayers();
    uint32_t GetPlayerCount();
    const CLBPlayer &GetPlayer(uint32_t index) const;
    CUILeaderBoardManager &operator=(const CUILeaderBoardManager &) = default;

    CRC _campaignName;
    uint32_t _selectedPlayerIndex;
    ZeroList<CLBPlayer *> _playerList;
    uint32_t _playerCount;
    uint32_t _leaderboardsize;
    uint32_t _pivot;
    bool _bNeedsUpdate;
    int _selectedLeaderBoardID;
    TLeaderBoardType _leaderboardType;
    TListType _listType;
    bool _bResetToPivot;
    int _numEntries;
    bool _bIsInGameLobby : 1;
    int _myRank;
};

}  // namespace fswth
