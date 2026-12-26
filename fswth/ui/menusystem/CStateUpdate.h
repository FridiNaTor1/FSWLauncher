#pragma once
#include "fswth/fwd.h"
#include "fswth/network/CNetState.h"
#include "fswth/runtime/xbox_types.h"
#include "fswth/ui/menusystem/CMenuSystem.h"

namespace fswth {

enum TLegendType : int {
    eNoLegend, eProceed, eProceedAndBack, eAccept, eSelect, eSelectAndBack, eAcceptAndBack, eBack, eYXAB, eYAB, eYA,
    eYXB, eXB, eYXA, eYB, eRecordBack, eFactionLobbyLegends, eFactionLobbyLegendsWithSlots, eSlotLobbyLegends,
    eObjectivesLegends, eReportingLegends, eYFilterInfoB, eProceedBackMessage, eFriendsLegends, eRecentPlayersLegends,
    eRadarMap, eSpawnMap, eLobbyPlayerHostLegends, eLobbyPlayerClientLegends, eAcceptRefreshBack, eFriends,
    ePCActionAndBack,
    eXAB,  // the port's
};

class CStateUpdate {
public:
    typedef fastdelegate::FastDelegate0<void> tfncallback;

    static CStateUpdate &Get();
    void Update(CUIMenu *pCurrentMenu);
    TLegendType GetLegendState();
    void SetLegendState(TLegendType ltype);
    CStateUpdate(const CStateUpdate &) = default;
    CStateUpdate();
    ~CStateUpdate();
    void EnterInGameInterrupt(const enetstate, CMenuSystem::RequestType);
    void ExitInGameInterrupt();
    virtual bool XBControllerLost() = 0;
    virtual bool XBNetworkCableLost() = 0;
    virtual bool XBDuplicateSignIn() = 0;
    virtual void IdleUpdate();
    virtual void NotImplementedUpdate();
    virtual void MoveNext();
    virtual void MoveNextAndBack();
    virtual void MoveNextBackLeftRight();
    virtual void MoveBack();
    virtual void Move();
    virtual void MoveNextBackFriends();
    virtual void MoveBackFriends();
    virtual void CheckForFriends();
    virtual void MenuUpdate();
    void MovieUpdate();
    void TestUpdate();
    void StartUpdate();
    void GlobalSettingsCorruptUpdate();
    void ProfileCorruptUpdate();
    void ProfileSelectionUpdate();
    void ProfileUnreadUpdate();
    void ProfileCreateUpdate();
    void ProfileConfirmDeleteUpdate();
    void ProfileChangeWarningUpdate();
    void CampaignSelectionUpdate();
    void MPCampaignSelectionUpdate();
    void MPDifficultyUpdate();
    void MainMenuUpdate();
    void BonusUpdate();
    void CreditsUpdate();
    void BattleDrillsUpdate();
    void BonusMoviesUpdate();
    void PlayMenuUpdate();
    void DifficultyUpdate();
    void SaveSpaceCheckUpdate();
    void SaveSpaceWarningUpdate();
    void LevelLoadingUpdate();
    void RestartUpdate();
    void RestartOverwriteUpdate();
    void ReplaySelectionUpdate();
    void ReplayDeleteUpdate();
    void MultiplayerUIUpdate();
    void InGameMovieUpdate();
    void InGameLoopUpdate();
    bool StopUpdate();
    bool PagesUpdate();
    void ReplayUpdate();
    void SinglePlayerPauseMenuUpdate();
    void SinglePlayerPauseMenuExitUpdate();
    void ReplayQuitConfirmUpdate();
    void InGameReplaySelectionUpdate();
    void ReplayOverwriteConfirmUpdate();
    void ReplaySavingUpdate();
    void SaveSavingUpdate();
    void HintUpdate();
    void ReportingUpdate();
    void ObjectivesUpdate();
    void RadarMapUpdate();
    void SpawnMapUpdate();
    void InGameSavingUpdate();
    void GameFailedMsgUpdate();
    void GameFailedMovieUpdate();
    void ScoreUpdate();
    void ShellLoadingUpdate();
    void LoginFailedUpdate();
    void SignOutConfirmUpdate();
    void MPInGameLobbyUpdate();
    void MPQuitConfirmUpdate();
    void FactionSelectionUpdate();
    void SlotSelectionUpdate();
    void SettingsUpdate();
    void BriefingUpdate();
    void PlayersUpdate();
    void PrioritySelectionUpdate();
    void KickPlayerConfirmationUpdate();
    void GameLobbyUpdate();
    void MPMatchExitConfirmationUpdate();
    void SplitScreenUpdate();
    void LANMenuUpdate();
    void OptiMatchUpdate();
    void MPMainMenuUpdate();
    void MPOptionsUpdate();
    void MPCreateMatchSettingsUpdate();
    void MPOptimatchSettingsUpdate();
    void RecentPlayerListUpdate();
    void RecentPlayerActionUpdate();
    void LBCampaignSelectionUpdate();
    void LBDisplayUpdate();
    void LBFilterUpdate();
    void NetworkErrorUpdate();
    void DownloadedCamFileCorruptCheckUpdate();
    CStateUpdate &operator=(const CStateUpdate &) = default;

    fastdelegate::FastDelegate0<void> _fnUpdate[NETSTATE_NUM];
    TLegendType _legends[NETSTATE_NUM];
    void *_pData;
    enetstateevent _event;
    int _branchID;
    CUIMenu *_pCurrentMenu;
};

}  // namespace fswth
