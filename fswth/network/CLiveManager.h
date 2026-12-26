#pragma once
#include "fswth/fwd.h"
#include "fswth/network/CLiveDownloadableContentHelper.h"
#include "fswth/network/CLiveFeedback.h"
#include "fswth/network/CLiveFriends.h"
#include "fswth/network/CLiveLogon.h"
#include "fswth/network/CLiveMuteList.h"
#include "fswth/network/CNetService.h"
#include "fswth/network/CNetTimer.h"
#include "fswth/network/live/CLiveMessage.h"
#include "fswth/network/live/Match.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

enum euploadstats : int {
    UPLOADSTATS_NONE, UPLOADSTATS_READ, UPLOADSTATS_WRITE,
};

struct tsort {
    int32_t Rank;
    uint32_t Index;
};

class CLiveAccounts {
public:
    CLiveAccounts();
    ~CLiveAccounts();
    uint32_t GetCount() const;
    const _XONLINE_USER &GetUser(uint32_t index) const;
    const _XONLINE_USER &operator[](uint32_t index) const;
    const _XONLINE_USER *GetUserByXUID(const _XUID &xuid) const;

    uint32_t _usersCount;
    _XONLINE_USER _Users[16];
};

class CLiveManager : public CNetService {
public:
    struct QosData {
        QosData();

        char _gamerTag[kNameSize];
        bool _voiceEnabled : 1;
        short _savepointIndex : 7;
    };
    typedef CNetService SuperClass;

    CLiveManager(CLiveManager &) = default;
    CLiveManager();
    virtual ~CLiveManager();
    virtual void Update() override;
    virtual bool HostGame() override;
    virtual bool JoinGame(const XNKID &xnHostKeyID, const XNKEY &xnHostKeyExchange, const XNADDR &xnHostAddr);
    virtual bool JoinGame(const CNetGameSearchResult &GameResult) override;
    virtual bool IsMatchCreated() override;
    virtual bool CreateMatch(CRC, uint32_t, uint32_t, uint32_t, bool) override;
    virtual bool QuickMatch(CRC, uint32_t, uint32_t, uint32_t) override;
    virtual bool QuickMatchUpdate() override;
    virtual void QuickMatchCancel() override;
    virtual CQuickMatchQueryResults &GetQuickMatchResult() override;
    virtual bool OptiMatch(CRC, uint32_t, uint32_t, uint32_t) override;
    virtual bool OptiMatchUpdate() override;
    virtual void OptiMatchCancel() override;
    virtual COptiMatchQueryResults &GetOptiMatchResult() override;
    virtual bool CloseMatch() override;
    virtual bool EndMatch(const bool bDestroySession) override;
    bool LeaderboardResetStats();
    bool LeaderboardResetStatsUpdate();
    bool LeaderboardFriendsStats();
    bool LeaderboardFriendsStatsUpdate();
    bool LeaderboardFriendsStatsCancel();
    void TakeStats();  // ours: what leaderboards.h has read
    uint32_t GetPlayerRank(const CNetUserID &UserID, const bool bOverride);
    virtual bool DownloadStats() override;
    virtual bool DownloadStatsUpdate() override;
    virtual bool UploadStats() override;
    virtual bool UploadStatsUpdate() override;
    virtual bool IsLoggedIn() const override;
    virtual bool IsLoginFailed() const override;
    virtual bool Login(_XONLINE_USER *users, uint32_t primaryGamepadIndex);
    virtual bool Login(const _XONLINE_USER &user);
    virtual bool Login() override;
    virtual bool SignOut() override;
    virtual void Kill() override;
    virtual CNetUserID GetFriendUserID(const uint32_t index) const override;
    virtual uint32_t GetFriendIndex(const CNetUserID &UserID) const override;
    virtual uint32_t GetFriendsCount() const override;
    virtual bool IsFriendOnline(const uint32_t index) const override;
    virtual bool IsAlreadyFriend(const CNetUserID &UserID) const override;
    virtual bool AddFriend(const CNetUserID &UserID) override;
    virtual bool RemoveFriend(const uint32_t index) override;
    virtual bool AcceptRequest(const uint32_t index) override;
    virtual bool RejectRequest(const uint32_t index, const bool bBlock) override;
    virtual bool WithdrawRequest(const uint32_t index) override;
    virtual bool WithdrawRequest(const CNetUserID &userID) override;
    virtual bool SendGameInvite(const uint32_t index) override;
    const char *GetLatestInvitingUserGamertag() const;
    const char *GetLatestAcceptedUserGamertag();
    const _XONLINE_USER *GetLatestAcceptedUser();
    void LeaderboardSetPivotUser(const CNetUserID *pUserID);
    void LeaderboardSetRankStart(const uint32_t LeaderboardRankStart);
    void LeaderboardSetNumEntries(const uint32_t NumEntries);
    void LeaderboardFriends(const bool bFriendsLeaderboard);
    uint32_t LeaderboardGetSize() const;
    uint32_t LeaderboardGetNumEntries() const;
    uint32_t LeaderboardGetStatsRank(const uint32_t index) const;
    uint64_t LeaderboardGetStatsRating(const uint32_t index) const;
    uint32_t LeaderboardGetStatsPerformance(const uint32_t index) const;
    uint32_t LeaderboardGetStatsMedalA(const uint32_t index) const;
    uint32_t LeaderboardGetStatsMedalB(const uint32_t index) const;
    uint32_t LeaderboardGetStatsMedalC(const uint32_t index) const;
    uint32_t LeaderboardGetStatsMedalD(const uint32_t index) const;
    uint32_t LeaderboardGetStatsReprimands(const uint32_t index) const;
    uint32_t LeaderboardGetStatsFeats(const uint32_t index, const unsigned char feat) const;
    const unsigned short *const LeaderboardGetStatsNickname(const uint32_t index) const;
    static CLiveManager &Get();
    bool SilentLogin();
    bool RestoreLogin();
    CLiveLogon &GetLiveLogon();
    bool IsMatchCreateFailed();
    bool IsGuest(uint32_t AccountIndex) const;
    const CLiveAccounts &GetAccounts(const bool bForceRefresh);
    bool AddPlayer(const _XUID &xuid);
    bool RemovePlayer();
    bool BeginMatch();
    const CNetGame &GetGame();
    bool IsOptiMatchQueryDone();
    const CLiveFeedback &GetFeedback() const;
    bool SendFeedback(const CNetUserID &rUserID, XONLINE_FEEDBACK_TYPE feedback);
    CLiveFriends &GetFriends();
    void ReleaseFriends();
    bool JoinFromGameInvite(const _XONLINE_FRIEND *pFriend);
    bool RejectGameInvite(const _XUID &player);
    bool JoinFriendsGame(const _XUID &player, bool reboot);
    bool IsSessionJoinable() const;
    bool SetOnlineStateFlag(bool flag);
    bool SetPlayingStateFlag(bool flag);
    bool SetJoinableStateFlag(bool flag);
    bool SetVoiceStateFlag(bool flag);
    bool SetStateFlag(uint32_t state, bool flag);
    const _XONLINE_USER &GetLoggedInUser();
    unsigned int GetPrimaryGamepadIndex();
    CLiveMuteList &GetMuteList();
    bool IsStringAllowable(const wchar *pwString);
    CLiveMessage &GetMessages();
    bool IsAcceptedCrossGameInvite() const;
    bool RevokeAllGameInvites();
    bool BootstrapFriendsObject();
    void ShowPresence() const;
    CLiveManager &operator=(const CLiveManager &) = default;

    CLiveDownloadableContentHelper _downloadableContentHelper;
    CLiveAccounts _accounts;
    CNetTimer _accountsRefresh;
    bool _isInit;
    bool _isXInit;
    CLiveLogon _logon;
    CLiveFriends _friends;
    CLiveMessage _Messages;
    CLiveFeedback _feedback;
    CLiveMuteList _mutelist;
    CLiveManager::QosData _qosData;
    CSession _session;
    CQuickMatchQuery _quickmatchQuery;
    COptiMatchQuery _optimatchQuery;
    CNetTimer _optimatchQueryTimer;
    CNetTimer _LeaderboardEnumerateTimer;
    uint32_t _primaryGamepadIndex;
    uint32_t _stateFlags;
    bool _bCancelQuickMatch;
    bool _bCancelOptiMatch;
    bool _bCreateMatch;
    _XONLINE_LATEST_ACCEPTED_GAMEINVITE _LatestAcceptedGameInvite;
    bool _bAcceptedCrossGameInvite;
    _XONLINE_STAT_USER _StatUsers[100];
    _XONLINE_STAT_SPEC _Spec[100];
    _XONLINE_STAT _Attributes[100][18];
    XONLINETASK_HANDLE__ *_hStatsTask;
    euploadstats _UploadState;
    uint32_t _CurrentLeaderboard;
    uint32_t _LeaderboardNumEntries;
    uint32_t _NumStatSpecs;
    uint32_t _LeaderboardRankStart;
    uint32_t _LeaderboardSize;
    _XUID _LeaderboardPivotXUID;
    bool _bLeaderboardPivot : 1;
    bool _bLeaderboardInvalidate : 1;
    bool _bFriendsLeaderboard : 1;
    bool _bPrivate : 1;
};

int compare(const void *pA, const void *pB);

extern unsigned char ExtraBuffer[10696];

}  // namespace fswth
