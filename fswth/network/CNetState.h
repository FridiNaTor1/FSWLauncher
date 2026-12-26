#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetTimer.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

enum enetstate : int {
    NETSTATE_IDLE, NETSTATE_ERROR, NETSTATE_NETWORKERROR, NETSTATE_WARNING, NETSTATE_START, NETSTATE_TEST,
    NETSTATE_THQLOGO, NETSTATE_PANDEMICLOGO, NETSTATE_GLOBALSETTINGSCORRUPT, NETSTATE_PROFILESELECTION,
    NETSTATE_PROFILEALREADYEXISTS, NETSTATE_PROFILEMAXREACHED, NETSTATE_PROFILEDELETECONFIRM, NETSTATE_PROFILECREATE,
    NETSTATE_PROFILECORRUPT, NETSTATE_PROFILEEXCESSWARNING, NETSTATE_PROFILECHANGEWARNING,
    NETSTATE_PROFILEDISKSPACEWARNING, NETSTATE_CAMPAIGNSELECTION, NETSTATE_MAINMENU, NETSTATE_OPTIONS,
    NETSTATE_AUDIOOPTIONS, NETSTATE_VIDEOOPTIONS, NETSTATE_VIDEOOPTIONSADVANCED, NETSTATE_VIDEOOPTIONSRESOLUTION,
    NETSTATE_CONTROLLEROPTIONS, NETSTATE_CONTROLLERSELECT, NETSTATE_CONTROLLERSETUP, NETSTATE_MOUSESETUP,
    NETSTATE_KEYMAPPINGBASIC, NETSTATE_KEYMAPPINGADVANCED, NETSTATE_KEYMAPPINGORDERS, NETSTATE_BONUS,
    NETSTATE_CONCEPTART, NETSTATE_CREDITS, NETSTATE_BIOS, NETSTATE_CHEATS, NETSTATE_CHEATCONFIRMATION,
    NETSTATE_BATTLEDRILLS, NETSTATE_BATTLEDRILLMOVIEPLAYER, NETSTATE_BONUSMOVIES, NETSTATE_BONUSMOVIEPLAYER,
    NETSTATE_PLAYMENU, NETSTATE_MEDALS, NETSTATE_DIFFICULTY, NETSTATE_SAVECHECK, NETSTATE_RESTARTCHECK,
    NETSTATE_SAVESPACECHECK, NETSTATE_SAVESPACEWARNING, NETSTATE_SAVECORRUPTMSG, NETSTATE_RESTART,
    NETSTATE_RESTARTOVERWRITEMSG, NETSTATE_REPLAYSELECTION, NETSTATE_REPLAYOVERWRITEMSG, NETSTATE_REPLAYCORRUPTMSG,
    NETSTATE_REPLAYDELETECONFIRM, NETSTATE_CAMPAIGNMISSINGMSG, NETSTATE_MULTIPLAYERUI, NETSTATE_LEVELLOADING,
    NETSTATE_INTROMOVIE, NETSTATE_OUTROMOVIE, NETSTATE_SINGLEPLAYERLOOP, NETSTATE_SINGLEPLAYERPAUSEMENU,
    NETSTATE_SINGLEPLAYERPAUSEMENUEXIT, NETSTATE_REPLAYQUITCONFIRM, NETSTATE_REPLAYDISKSPACEWARNING,
    NETSTATE_REPLAYMAXREACHED, NETSTATE_INGAMEREPLAYSELECTION, NETSTATE_REPLAYNAMESELECTION,
    NETSTATE_REPLAYOVERWRITECONFIRM, NETSTATE_REPLAYSAVING, NETSTATE_REPLAYSAVINGFAILED, NETSTATE_REPLAYSAVED,
    NETSTATE_SAVEDISKSPACEWARNING, NETSTATE_SAVESAVING, NETSTATE_SAVESAVINGFAILED, NETSTATE_SAVESAVED, NETSTATE_HINT,
    NETSTATE_REPORTING, NETSTATE_OBJECTIVES, NETSTATE_SCOREOVERVIEW, NETSTATE_SCOREPERFORMANCE, NETSTATE_SCOREMEDALS,
    NETSTATE_SHELLLOADFADEOUT, NETSTATE_SHELLLOAD, NETSTATE_RADARMAP, NETSTATE_SPAWNMAP, NETSTATE_INGAMESAVING,
    NETSTATE_GAMEFAILEDMSG, NETSTATE_GAMEFAILEDMOVIE, NETSTATE_CREATEACCOUNT, NETSTATE_DOWNLOADABLECONTENT,
    NETSTATE_CHOOSEACCOUNT, NETSTATE_PASSCODEENTRY, NETSTATE_PASSCODEINVALID, NETSTATE_LOGIN, NETSTATE_LOGINFAILED,
    NETSTATE_SIGNOUT, NETSTATE_SIGNOUTCONFIRM, NETSTATE_MPMAINMENU, NETSTATE_MPOPTIONS, NETSTATE_GAMENAMECREATE,
    NETSTATE_OPTIMATCHSETTINGS, NETSTATE_CREATEMATCHSETTINGS, NETSTATE_LANMENU, NETSTATE_MULTIPLAYER,
    NETSTATE_MULTIPLAYERLOOP, NETSTATE_GAMESEARCH, NETSTATE_QUICKMATCH, NETSTATE_OPTIMATCH, NETSTATE_OPTIMATCHSEARCH,
    NETSTATE_JOINDENIED, NETSTATE_CREATINGMATCH, NETSTATE_CREATINGMATCHFAILED, NETSTATE_CREATEMATCHCONFIRM,
    NETSTATE_MPCAMPAIGNSELECTION, NETSTATE_MPDIFFICULTYSELECTION, NETSTATE_MPOPTIMATCHLEVELSELECTION,
    NETSTATE_FACTIONSELECTION, NETSTATE_SLOTSELECTION, NETSTATE_BRIEFING, NETSTATE_SETTINGS, NETSTATE_PLAYERS,
    NETSTATE_HOSTOPTIONS, NETSTATE_KICKPLAYERCONFIRMATION, NETSTATE_PRIORITYSELECTION, NETSTATE_GAMELOBBY,
    NETSTATE_ENTERLOBBY, NETSTATE_LEADERBOARDDOWNLOADSTATS, NETSTATE_LEADERBOARDUPLOADSTATS, NETSTATE_MPSCORESUMMARY,
    NETSTATE_MPPERFORMANCE, NETSTATE_MPMEDALS, NETSTATE_LEAVEGAME, NETSTATE_ENDGAME, NETSTATE_MPINGAMELOBBYMENU,
    NETSTATE_MATCHSETTINGS, NETSTATE_QUITCONFIRMMENU, NETSTATE_PLAYERSLIST, NETSTATE_MPLOSTHOST, NETSTATE_FRIENDSLIST,
    NETSTATE_FRIENDSLISTEXIT, NETSTATE_FRIENDSACTION, NETSTATE_FRIENDSREMOVECONFIRM, NETSTATE_FRIENDSBLOCKREQUEST,
    NETSTATE_FRIENDSLEAVEGAME, NETSTATE_CROSSINVITEDISCWARNING, NETSTATE_CROSSINVITEDISCINSERT,
    NETSTATE_RECENTPLAYERLIST, NETSTATE_RECENTPLAYERACTION, NETSTATE_RECENTPLAYERFEEDBACK,
    NETSTATE_RECENTPLAYERFEEDBACKCONFIRM, NETSTATE_MESSAGEINBOX, NETSTATE_MESSAGERECEIVE,
    NETSTATE_MESSAGERECEIVEFAILED, NETSTATE_MESSAGEREPLAY, NETSTATE_MESSAGEWRITESUMMARY, NETSTATE_MESSAGERECORD,
    NETSTATE_MESSAGESEND, NETSTATE_MESSAGESENDFAILED, NETSTATE_MESSAGEATTACH, NETSTATE_MESSAGERECORDER,
    NETSTATE_MESSAGEPOSTRECORD, NETSTATE_MESSAGEREPLAYER, NETSTATE_MESSAGEPLAYER, NETSTATE_MESSAGEFEEDBACK,
    NETSTATE_MESSAGEFEEDBACKCONFIRM, NETSTATE_JOINGAMEFROMINVITE, NETSTATE_XBKIOSKMODE, NETSTATE_XBCACHING,
    NETSTATE_XBSTARTMENU, NETSTATE_XBATTRACTMODE, NETSTATE_XBSILENTLOGIN, NETSTATE_XBRESTORELOGIN,
    NETSTATE_XBCONTROLLERLOST, NETSTATE_XBNETWORKCABLELOST, NETSTATE_XBDUPLICATESIGNIN, NETSTATE_XBCROSSINVITECHECK,
    NETSTATE_XBCROSSINVITEMSG, NETSTATE_XBDISKSPACECHECK, NETSTATE_XBDISKSPACEWARNING, NETSTATE_STARTUPSPACEWARNING,
    NETSTATE_DOWNLOADEDLEVELCORRUPT, NETSTATE_DOWNLOADEDLEVELMISSING, NETSTATE_DOWNLOADEDLEVELVERIFY,
    NETSTATE_DOWNLOADEDCAMFILECORRUPTCHECK, NETSTATE_DOWNLOADEDCAMFILECORRUPTMSG, NETSTATE_GAMESPY_LOGIN,
    NETSTATE_GAMESPY_REGISTRATION, NETSTATE_GAMESPY_CREATINGACCOUNT, NETSTATE_GAMESPY_CREATEACCOUNTFAILED,
    NETSTATE_GAMESPY_DELETEACCOUNTCONFIRM, NETSTATE_GAMESPY_ACCOUNTMAXREACHED, NETSTATE_GAMESPY_ACCOUNTALREADYEXIST,
    NETSTATE_STORAGEACCESS, NETSTATE_LEADERBOARDCAMPAIGNSELECTION, NETSTATE_LEADERBOARDDISPLAY,
    NETSTATE_LEADERBOARDPLAYERINFO, NETSTATE_LEADERBOARDFILTER, NETSTATE_LEADERBOARDNOSTATS,
    NETSTATE_SPLITSCREEN, NETSTATE_RENDERINGOPTIONS, NETSTATE_DETAILOPTIONS, NETSTATE_ADHOC, NETSTATE_ADHOCFAILED,  // the port's
    NETSTATE_DISCORD, NETSTATE_CLOUDSAVE, NETSTATE_PROFILEUNREAD, NETSTATE_OPTIONSUNSAVED,
    NETSTATE_NUM,
    NETSTATE_LAST, NETSTATE_FORCE_DWORD = 2147483647,
};
enum enetstateevent : int {
    NETSTATEEVENT_NONE, NETSTATEEVENT_UPDATE, NETSTATEEVENT_OK, NETSTATEEVENT_CANCEL, NETSTATEEVENT_INTERMEZZO,
    NETSTATEEVENT_LAST,
};
enum enetstatestatus : int {
    NETSTATESTATUS_FAILED, NETSTATESTATUS_UPDATE, NETSTATESTATUS_INTERRUPTED, NETSTATESTATUS_TIMEOUT,
    NETSTATESTATUS_SUCCESS, NETSTATESTATUS_SUCCESS1, NETSTATESTATUS_SUCCESS2, NETSTATESTATUS_SUCCESS3,
    NETSTATESTATUS_SUCCESS4, NETSTATESTATUS_SUCCESS5, NETSTATESTATUS_SUCCESS6, NETSTATESTATUS_SUCCESS7,
    NETSTATESTATUS_SUCCESS8, NETSTATESTATUS_SUCCESS9, NETSTATESTATUS_SUCCESSA, NETSTATESTATUS_SUCCESSB,
    NETSTATESTATUS_SUCCESSC, NETSTATESTATUS_SUCCESSD, NETSTATESTATUS_SUCCESSE, NETSTATESTATUS_SUCCESSF,
    NETSTATESTATUS_LAST,
};

// Where the front end is and how it got there
struct FrontEndFlow {
    enetstate _State = NETSTATE_IDLE;
    enetstatestatus _Status = NETSTATESTATUS_SUCCESS;
    uint32_t _Interrupted = 0;
    void *_pData = nullptr;
    bool _bTimeOut = false;
    CNetTimer _TimeOut;
    CNetTimer _Timer;
    bool _bInit = false;
    uint32_t _Delay = 0;
    uint32_t _Intermezzo = 0;
    uint32_t _Call = 0;
    float _fProgress = 0.0f;
    // Where CNetStateXbox::ProcessStates goes on, and the ways back of the calls and intermezzos under way
    uint16_t _CurrentAddress = 0;
    enetstate _ReturnState1[2] = {}, _ReturnState2[2] = {}, _PreIntermezzoState[4] = {};
    uint16_t _ReturnAddress1[2] = {}, _ReturnAddress2[2] = {}, _PreIntermezzoAddress[4] = {};
};

class CNetState {
public:
    typedef fastdelegate::FastDelegate0<void> tfninit;
    typedef fastdelegate::FastDelegate3<enetstateevent const ,uint32_t const ,void const *,void> tfnupdate;

    struct StateEntry {
        enetstate state;
        void (CNetState::*init)();
        void (CNetState::*update)(const enetstateevent, const uint32_t, const void *);
        const char *menu;
    };

    static CNetState &Get();
    void SetEntry(const StateEntry &entry);
    CNetUserID GetFriendUserID(const uint32_t index) const;
    uint32_t GetFriendIndex(const CNetUserID &UserID) const;
    uint32_t GetFriendsCount() const;
    bool IsFriendOnline(const uint32_t index) const;
    bool IsAlreadyFriend(const CNetUserID &UserID) const;
    bool AddFriend(const CNetUserID &UserID);
    bool RemoveFriend(const uint32_t index);
    bool AcceptRequest(const uint32_t index);
    bool RejectRequest(const uint32_t index, const bool bBlock);
    bool WithdrawRequest(const uint32_t index);
    bool WithdrawRequest(const CNetUserID &userID);
    bool SendGameInvite(const uint32_t index);
    virtual bool IsMuted(const CNetUserID &) = 0;
    virtual bool SetMute(const CNetUserID &, bool) = 0;
    bool IsAppearOffline() const;
    void SetAppearOffline(const bool bAppearOffline);
    bool IsVoiceThroughSpeakers(const CNetUserID *pUserID) const;
    void SetVoiceThroughSpeakers(const bool bVoiceThroughSpeakers);
    bool IsVoiceOn(const CNetUserID &rUserID) const;
    virtual bool IsSessionJoinable() const = 0;
    virtual bool IsRequestSentToFriend(const uint32_t) const = 0;
    virtual bool IsRequestSentToFriend(const CNetUserID &) const = 0;
    void SetState(const enetstate, const uint32_t);
    enetstate GetState() const;
    bool GetInit() const;
    bool IsLoggedIn() const;
    bool IsEveryoneReady() const;
    bool IsLobbyChanged() const;
    bool IsMatchCreated() const;
    bool IsGameRunning() const;
    bool IsSessionRunning() const;
    bool IsMultiplayer() const;
    // Also while a session's recording is played back: for what happens in the mission. The original asked for the running game
    // only: in the playback of a match everything stood still for the first man who went down, and the playback ended.
    bool IsSession() const;
    bool IsShared() const;
    bool IsHost() const;
    bool IsNetworkTurn() const;
    bool IsNetworkCableConnected();
    bool IsManualSlotSelection() const;
    bool IsAllowSpectators() const;
    bool IsAutoRecycleGames() const;
    bool IsAnyPlayerTalking() const;
    bool IsPlayerTalking(const uint32_t index) const;
    bool WasIKicked() const;
    uint32_t GetDifficulty() const;
    uint32_t GetMaxPlayers() const;
    virtual void Update(const enetstateevent, const uint32_t, const void *);
    const void *GetStateData() const;
    float GetStateProgress() const;
    HRESULT GetLastError() const;
    void SetFriendRequest(const bool bFriendRequest);
    bool HasFriendRequest() const;
    bool HasNewGameInvite() const;
    CNetGame &GetGameCopy() const;
    void ClearGameCopy();
    void SetNetworking(const bool);
    bool IsNetworking() const;
    void SetVersusQuickMatch(const bool);
    bool IsVersusQuickMatch() const;
    void SetNumPlayers(const uint32_t);
    uint32_t GetNumPlayers() const;
    void SetOptiMatchLevel(const CRC);
    CRC GetOptiMatchLevel() const;
    void SetLevel(const CRC);
    CRC GetLevel() const;
    void SetGameName(const char *pszGameName);
    void SetGameName(const wchar *pwszGameName);
    const wchar *GetGameName() const;
    bool IsLAN() const;
    bool IsIntermezzo() const;
    bool SendChatMessage(const char *pszMessage);
    void NetworkReset();
    bool IsRecycledGame() const;
    CNetState(const CNetState &) = default;
    CNetState();
    virtual ~CNetState();
    virtual void ProcessStates(const bool, const uint32_t) = 0;
    void UpdateWindow(const enetstateevent, const uint32_t, const void *);
    void InGameUpdate(const enetstateevent, const uint32_t, const void *);
    const CNetGameSearch *GameSearchGetData() const;
    void SetTimeOut(const uint32_t msecs);
    bool IsTimedOut() const;
    void NotImplementedInit();
    void NotImplementedUpdate(const enetstateevent, const uint32_t, const void *);
    void IdleInit();
    void IdleUpdate(const enetstateevent, const uint32_t, const void *);
    void ConfirmInit();
    void ConfirmUpdate(const enetstateevent, const uint32_t, const void *);
    void WarningInit();
    void WarningUpdate(const enetstateevent, const uint32_t, const void *);
    void ChoiceInit();
    void ChoiceUpdate(const enetstateevent, const uint32_t, const void *);
    void MultiplayerInit();
    void MultiplayerUpdate(const enetstateevent, const uint32_t, const void *);
    void MultiplayerLoopInit();
    void MultiplayerLoopUpdate(const enetstateevent, const uint32_t, const void *);
    void SinglePlayerLoopInit();
    void SinglePlayerLoopUpdate(const enetstateevent, const uint32_t, const void *);
    void GameSearchInit();
    void GameSearchUpdate(const enetstateevent, const uint32_t, const void *);
    void QuickMatchInit();
    void QuickMatchUpdate(const enetstateevent, const uint32_t, const void *);
    void OptiMatchInit();
    void OptiMatchUpdate(const enetstateevent, const uint32_t, const void *);
    void OptiMatchSearchInit();
    void OptiMatchSearchUpdate(const enetstateevent, const uint32_t, const void *);
    void SplitScreenInit();
    void AdHocInit();
    void AdHocUpdate(const enetstateevent, const uint32_t, const void *);
    void CreateMatchSettingsInit();
    void CreateMatchSettingsUpdate(const enetstateevent, const uint32_t, const void *);
    void CreatingMatchInit();
    void CreatingMatchUpdate(const enetstateevent, const uint32_t, const void *);
    void GameLobbyInit();
    void GameLobbyUpdate(const enetstateevent, const uint32_t, const void *);
    void MainMenuInit();
    void MainMenuUpdate(const enetstateevent, const uint32_t, const void *);
    void LANMenuInit();
    void LANMenuUpdate(const enetstateevent, const uint32_t, const void *);
    void MultiplayerMainMenuInit();
    void MultiplayerMainMenuUpdate(const enetstateevent, const uint32_t, const void *);
    void LeaveGameInit();
    void LeaveGameUpdate(const enetstateevent, const uint32_t, const void *);
    void EndGameInit();
    void EndGameUpdate(const enetstateevent, const uint32_t, const void *);
    void LoginInit();
    void LoginUpdate(const enetstateevent, const uint32_t, const void *);
    void SignOutInit();
    void SignOutUpdate(const enetstateevent, const uint32_t, const void *);
    void LeaderboardDownloadStatsInit();
    void LeaderboardDownloadStatsUpdate(const enetstateevent, const uint32_t, const void *);
    void LeaderboardUploadStatsInit();
    void LeaderboardUploadStatsUpdate(const enetstateevent, const uint32_t, const void *);
    void ScoreSummaryInit();
    void ScoreSummaryUpdate(const enetstateevent, const uint32_t, const void *);
    void KickPlayerConfirmInit();
    void KickPlayerConfirmUpdate(const enetstateevent, const uint32_t, const void *);
    void InGameSavingInit();
    void InGameSavingUpdate(const enetstateevent, const uint32_t, const void *);
    void ShellLoadInit();
    void ShellLoadUpdate(const enetstateevent, const uint32_t, const void *);
    void DownloadedLevelVerifyInit();
    void DownloadedLevelVerifyUpdate(const enetstateevent, const uint32_t, const void *);
    void DownloadableLevelWarningInit();
    void DownloadableLevelWarningUpdate(const enetstateevent, const uint32_t, const void *);
    void SaveCheckInit();
    void SaveCheckUpdate(const enetstateevent, const uint32_t, const void *);
    void RestartCheckInit();
    void RestartCheckUpdate(const enetstateevent, const uint32_t, const void *);
    void EnterLobbyInit();
    void EnterLobbyUpdate(const enetstateevent, const uint32_t, const void *);
    void Init();
    bool CheckLostHost();
    CNetState &operator=(const CNetState &) = default;

    fastdelegate::FastDelegate0<void> _fnInit[NETSTATE_NUM];
    fastdelegate::FastDelegate3<enetstateevent const ,uint32_t const ,void const *,void> _fnUpdate[NETSTATE_NUM];
    CRC _crcMenu[NETSTATE_NUM];
    using Flow = FrontEndFlow;
    inline static local_players::PerShell<Flow> _Flow;
    wchar _wszGameName[32];
    uint32_t _uNumPlayers;
    uint32_t _uNumGamesPlayed;
    CRC _crcLevel;
    CRC _crcOptiMatchLevel;
    bool _bManualSlotSelection : 1;
    bool _bAllowSpectators : 1;
    bool _bAutoRecycleGames : 1;
    bool _bVersusQuickMatch : 1;
    bool _bLAN;
    bool _bNetworking;
    bool _bAppearOffline : 1;
    bool _bVoiceThroughSpeakers : 1;
    bool _bHasFriendRequest : 1;
    bool _bHasNewGameInvite : 1;
    bool _bJoinOptimatchGame : 1;
    bool _bVerify : 1;
    bool _bKicked : 1;
    bool _bSaveUnusable = false;  // the port's own: this guest left because the host's save doesn't fit here
    bool _bDiffered = false;  // the port's own: the session ended because the games no longer agreed
    bool _bPlayerTalking[8];
    bool _bAnyPlayerTalking;
    bool _bContinue;  // not in the original: the game that is made now goes on from the save of the campaign played together
    CNetGameSearchResult _GameSearchResult;
    CNetGame _GameCopy;
};

}  // namespace fswth
