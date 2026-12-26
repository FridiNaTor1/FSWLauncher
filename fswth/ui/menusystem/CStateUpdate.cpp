#include "fswth/ui/menusystem/CStateUpdate.h"

#include <algorithm>

#include "fswth/ai/actors/CAITeam.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/HUDRadar.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/hud/hud_misc/ReplayDisplay.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/input/InputSysPort.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CDiskSpaceManager.h"
#include "fswth/loadsave/CProfile.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/loadsave/CReplaySaveManager.h"
#include "fswth/loadsave/coop_save.h"
#include "fswth/main/CApplicationManager.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/Constants.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CCreditsManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/CacheManager.h"
#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetPlayer.h"
#include "fswth/network/ad_hoc.h"
#include "fswth/network/CNetService.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/live/Match.h"
#include "fswth/network/local_session.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/strings.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivatePopup.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CBattleDrillsManager.h"
#include "fswth/ui/manager/CBonusManager.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/manager/CUILeaderBoardManager.h"
#include "fswth/ui/manager/CUIRecentPlayerManager.h"
#include "fswth/ui/menueffects/CBackGroundUI.h"
#include "fswth/ui/menusystem/CShellHandler.h"
#include "fswth/ui/menusystem/CStateUpdateXbox.h"
#include "fswth/ui/menusystem/CloudMenu.h"
#include "fswth/ui/menusystem/HostGameMenu.h"
#include "fswth/ui/menusystem/MenuKeyboard.h"
#include "fswth/ui/menusystem/SplitScreenMenu.h"
#include "fswth/ui/menusystem/PortMenus.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/ui/menusystem/UpdateFunctionRepository_Xbox.h"
#include "fswth/ui/video/Decoder.h"
#include "fswth/utility/OS.h"

namespace fswth {

namespace {

struct UpdateEntry {
    enetstate state;
    void (CStateUpdate::*update)();
    TLegendType legend;
};

const UpdateEntry s_Updates[] = {
    {NETSTATE_IDLE, &CStateUpdate::IdleUpdate, eNoLegend},
    {NETSTATE_ERROR, &CStateUpdate::MoveNextAndBack, eNoLegend},
    {NETSTATE_NETWORKERROR, &CStateUpdate::NetworkErrorUpdate, eAcceptAndBack},
    {NETSTATE_WARNING, &CStateUpdate::MoveNext, eAcceptAndBack},
    {NETSTATE_START, &CStateUpdate::StartUpdate, eNoLegend},
    {NETSTATE_TEST, &CStateUpdate::TestUpdate, eNoLegend},
    {NETSTATE_GLOBALSETTINGSCORRUPT, &CStateUpdate::GlobalSettingsCorruptUpdate, eAccept},
    {NETSTATE_PROFILESELECTION, &CStateUpdate::ProfileSelectionUpdate, eYXA},
    {NETSTATE_PROFILEALREADYEXISTS, &CStateUpdate::MoveNext, eProceed},
    {NETSTATE_PROFILEMAXREACHED, &CStateUpdate::MoveNext, eProceed},
    {NETSTATE_PROFILEDELETECONFIRM, &CStateUpdate::ProfileConfirmDeleteUpdate, eAcceptAndBack},
    {NETSTATE_PROFILECORRUPT, &CStateUpdate::ProfileCorruptUpdate, eAccept},
    {NETSTATE_PROFILEUNREAD, &CStateUpdate::ProfileUnreadUpdate, eAcceptAndBack},
    {NETSTATE_OPTIONSUNSAVED, &CStateUpdate::Move, eProceed},
    {NETSTATE_PROFILEEXCESSWARNING, &CStateUpdate::MoveNext, eAccept},
    {NETSTATE_PROFILECHANGEWARNING, &CStateUpdate::ProfileChangeWarningUpdate, eAcceptAndBack},
    {NETSTATE_PROFILEDISKSPACEWARNING, &CStateUpdate::MoveNext, eAccept},
    {NETSTATE_CAMPAIGNSELECTION, &CStateUpdate::CampaignSelectionUpdate, eYA},
    {NETSTATE_MAINMENU, &CStateUpdate::MainMenuUpdate, eYAB},
    {NETSTATE_OPTIONS, &CStateUpdate::MenuUpdate, eYAB},
    {NETSTATE_BONUS, &CStateUpdate::BonusUpdate, eYAB},
    {NETSTATE_CONCEPTART, &CStateUpdate::MovieUpdate, eBack},
    {NETSTATE_CREDITS, &CStateUpdate::CreditsUpdate, eBack},
    {NETSTATE_BIOS, &CStateUpdate::MoveBack, eBack},
    {NETSTATE_CHEATCONFIRMATION, &CStateUpdate::MoveNext, eProceed},
    {NETSTATE_BATTLEDRILLS, &CStateUpdate::BattleDrillsUpdate, eYAB},
    {NETSTATE_BATTLEDRILLMOVIEPLAYER, &CStateUpdate::MovieUpdate, eProceedAndBack},
    {NETSTATE_BONUSMOVIES, &CStateUpdate::BonusMoviesUpdate, eYAB},
    {NETSTATE_BONUSMOVIEPLAYER, &CStateUpdate::MovieUpdate, eProceedAndBack},
    {NETSTATE_PLAYMENU, &CStateUpdate::PlayMenuUpdate, eYAB},
    {NETSTATE_MEDALS, &CStateUpdate::MoveBack, eBack},
    {NETSTATE_DIFFICULTY, &CStateUpdate::DifficultyUpdate, eYAB},
    {NETSTATE_SAVECHECK, &CStateUpdate::IdleUpdate, eNoLegend},
    {NETSTATE_RESTARTCHECK, &CStateUpdate::IdleUpdate, eNoLegend},
    {NETSTATE_SAVESPACECHECK, &CStateUpdate::SaveSpaceCheckUpdate, eNoLegend},
    {NETSTATE_SAVESPACEWARNING, &CStateUpdate::SaveSpaceWarningUpdate, eAccept},
    {NETSTATE_SAVECORRUPTMSG, &CStateUpdate::Move, eProceedAndBack},
    {NETSTATE_RESTART, &CStateUpdate::RestartUpdate, eYAB},
    {NETSTATE_RESTARTOVERWRITEMSG, &CStateUpdate::RestartOverwriteUpdate, eYAB},
    {NETSTATE_REPLAYSELECTION, &CStateUpdate::ReplaySelectionUpdate, eYXAB},
    {NETSTATE_REPLAYOVERWRITEMSG, &CStateUpdate::MoveNextAndBack, eProceedAndBack},
    {NETSTATE_REPLAYCORRUPTMSG, &CStateUpdate::Move, eProceedAndBack},
    {NETSTATE_REPLAYDELETECONFIRM, &CStateUpdate::ReplayDeleteUpdate, eProceedAndBack},
    {NETSTATE_CAMPAIGNMISSINGMSG, &CStateUpdate::Move, eProceedAndBack},
    {NETSTATE_MULTIPLAYERUI, &CStateUpdate::MultiplayerUIUpdate, eYAB},
    {NETSTATE_LEVELLOADING, &CStateUpdate::LevelLoadingUpdate, eNoLegend},
    {NETSTATE_INTROMOVIE, &CStateUpdate::InGameMovieUpdate, eProceedAndBack},
    {NETSTATE_OUTROMOVIE, &CStateUpdate::InGameMovieUpdate, eProceedAndBack},
    {NETSTATE_SINGLEPLAYERLOOP, &CStateUpdate::InGameLoopUpdate, eNoLegend},
    {NETSTATE_SINGLEPLAYERPAUSEMENU, &CStateUpdate::SinglePlayerPauseMenuUpdate, eYAB},
    {NETSTATE_SINGLEPLAYERPAUSEMENUEXIT, &CStateUpdate::SinglePlayerPauseMenuExitUpdate, eYAB},
    {NETSTATE_REPLAYQUITCONFIRM, &CStateUpdate::ReplayQuitConfirmUpdate, eAcceptAndBack},
    {NETSTATE_REPLAYDISKSPACEWARNING, &CStateUpdate::MoveNext, eAccept},
    {NETSTATE_REPLAYMAXREACHED, &CStateUpdate::MoveNextAndBack, eAcceptAndBack},
    {NETSTATE_INGAMEREPLAYSELECTION, &CStateUpdate::InGameReplaySelectionUpdate, eYAB},
    {NETSTATE_REPLAYOVERWRITECONFIRM, &CStateUpdate::ReplayOverwriteConfirmUpdate, eYAB},
    {NETSTATE_REPLAYSAVING, &CStateUpdate::ReplaySavingUpdate, eNoLegend},
    {NETSTATE_REPLAYSAVINGFAILED, &CStateUpdate::MoveNext, eAccept},
    {NETSTATE_REPLAYSAVED, &CStateUpdate::Move, eProceedAndBack},
    {NETSTATE_SAVEDISKSPACEWARNING, &CStateUpdate::MoveNext, eAccept},
    {NETSTATE_SAVESAVING, &CStateUpdate::SaveSavingUpdate, eNoLegend},
    {NETSTATE_SAVESAVINGFAILED, &CStateUpdate::MoveNext, eNoLegend},
    {NETSTATE_SAVESAVED, &CStateUpdate::MoveNextAndBack, eNoLegend},
    {NETSTATE_HINT, &CStateUpdate::HintUpdate, eNoLegend},
    {NETSTATE_REPORTING, &CStateUpdate::ReportingUpdate, eReportingLegends},
    {NETSTATE_OBJECTIVES, &CStateUpdate::ObjectivesUpdate, eObjectivesLegends},
    {NETSTATE_SCOREOVERVIEW, &CStateUpdate::ScoreUpdate, eYA},
    {NETSTATE_SCOREPERFORMANCE, &CStateUpdate::ScoreUpdate, eYA},
    {NETSTATE_SCOREMEDALS, &CStateUpdate::ScoreUpdate, eYA},
    {NETSTATE_SHELLLOADFADEOUT, &CStateUpdate::IdleUpdate, eNoLegend},
    {NETSTATE_SHELLLOAD, &CStateUpdate::ShellLoadingUpdate, eNoLegend},
    {NETSTATE_RADARMAP, &CStateUpdate::RadarMapUpdate, eRadarMap},
    {NETSTATE_SPAWNMAP, &CStateUpdate::SpawnMapUpdate, eSpawnMap},
    {NETSTATE_INGAMESAVING, &CStateUpdate::InGameSavingUpdate, eNoLegend},
    {NETSTATE_GAMEFAILEDMSG, &CStateUpdate::GameFailedMsgUpdate, eYA},
    {NETSTATE_GAMEFAILEDMOVIE, &CStateUpdate::GameFailedMovieUpdate, eNoLegend},
    {NETSTATE_LOGIN, &CStateUpdate::IdleUpdate, eNoLegend},
    {NETSTATE_LOGINFAILED, &CStateUpdate::LoginFailedUpdate, eAccept},
    {NETSTATE_SIGNOUT, &CStateUpdate::IdleUpdate, eNoLegend},
    {NETSTATE_SIGNOUTCONFIRM, &CStateUpdate::SignOutConfirmUpdate, eYAB},
    {NETSTATE_MPMAINMENU, &CStateUpdate::MPMainMenuUpdate, eYAB},
    {NETSTATE_MPOPTIONS, &CStateUpdate::MPOptionsUpdate, eYAB},
    {NETSTATE_OPTIMATCHSETTINGS, &CStateUpdate::MPOptimatchSettingsUpdate, eYAB},
    {NETSTATE_CREATEMATCHSETTINGS, &CStateUpdate::MPCreateMatchSettingsUpdate, eYAB},
    {NETSTATE_SPLITSCREEN, &CStateUpdate::SplitScreenUpdate, eYAB},
    {NETSTATE_ADHOC, &CStateUpdate::IdleUpdate, eNoLegend},
    {NETSTATE_ADHOCFAILED, &CStateUpdate::Move, eAccept},
    {NETSTATE_LANMENU, &CStateUpdate::LANMenuUpdate, eAcceptRefreshBack},
    {NETSTATE_MULTIPLAYERLOOP, &CStateUpdate::InGameLoopUpdate, eNoLegend},
    {NETSTATE_GAMESEARCH, &CStateUpdate::IdleUpdate, eNoLegend},
    {NETSTATE_QUICKMATCH, &CStateUpdate::MoveBack, eBack},
    {NETSTATE_OPTIMATCH, &CStateUpdate::OptiMatchUpdate, eAcceptRefreshBack},
    {NETSTATE_OPTIMATCHSEARCH, &CStateUpdate::MoveBack, eBack},
    {NETSTATE_JOINDENIED, &CStateUpdate::Move, eAcceptAndBack},
    {NETSTATE_CREATINGMATCH, &CStateUpdate::IdleUpdate, eNoLegend},
    {NETSTATE_CREATINGMATCHFAILED, &CStateUpdate::MoveBack, eBack},
    {NETSTATE_CREATEMATCHCONFIRM, &CStateUpdate::MoveNextAndBack, eAcceptAndBack},
    {NETSTATE_MPCAMPAIGNSELECTION, &CStateUpdate::MPCampaignSelectionUpdate, eYAB},
    {NETSTATE_MPDIFFICULTYSELECTION, &CStateUpdate::MPDifficultyUpdate, eYAB},
    {NETSTATE_MPOPTIMATCHLEVELSELECTION, &CStateUpdate::MPCampaignSelectionUpdate, eYAB},
    {NETSTATE_FACTIONSELECTION, &CStateUpdate::FactionSelectionUpdate, eFactionLobbyLegends},
    {NETSTATE_SLOTSELECTION, &CStateUpdate::SlotSelectionUpdate, eSlotLobbyLegends},
    {NETSTATE_BRIEFING, &CStateUpdate::BriefingUpdate, eFriends},
    {NETSTATE_SETTINGS, &CStateUpdate::SettingsUpdate, eFriends},
    {NETSTATE_PLAYERS, &CStateUpdate::PlayersUpdate, eLobbyPlayerClientLegends},
    {NETSTATE_HOSTOPTIONS, &CStateUpdate::MenuUpdate, eYAB},
    {NETSTATE_KICKPLAYERCONFIRMATION, &CStateUpdate::KickPlayerConfirmationUpdate, eYAB},
    {NETSTATE_PRIORITYSELECTION, &CStateUpdate::PrioritySelectionUpdate, eBack},
    {NETSTATE_GAMELOBBY, &CStateUpdate::GameLobbyUpdate, eYB},
    {NETSTATE_ENTERLOBBY, &CStateUpdate::IdleUpdate, eNoLegend},
    {NETSTATE_LEADERBOARDDOWNLOADSTATS, &CStateUpdate::MoveBack, eBack},  // the original's could only wait
    {NETSTATE_LEADERBOARDUPLOADSTATS, &CStateUpdate::IdleUpdate, eNoLegend},
    {NETSTATE_MPSCORESUMMARY, &CStateUpdate::ScoreUpdate, eYA},
    {NETSTATE_MPPERFORMANCE, &CStateUpdate::ScoreUpdate, eYA},
    {NETSTATE_MPMEDALS, &CStateUpdate::ScoreUpdate, eYA},
    {NETSTATE_LEAVEGAME, &CStateUpdate::MPMatchExitConfirmationUpdate, eYAB},
    {NETSTATE_ENDGAME, &CStateUpdate::MPMatchExitConfirmationUpdate, eYAB},
    {NETSTATE_MPINGAMELOBBYMENU, &CStateUpdate::MPInGameLobbyUpdate, eYAB},
    {NETSTATE_MATCHSETTINGS, &CStateUpdate::MoveBackFriends, eYB},
    {NETSTATE_QUITCONFIRMMENU, &CStateUpdate::MPQuitConfirmUpdate, eAccept},
    {NETSTATE_MPLOSTHOST, &CStateUpdate::Move, eAccept},
    {NETSTATE_FRIENDSLEAVEGAME, &CStateUpdate::MPMatchExitConfirmationUpdate, eYAB},
    {NETSTATE_RECENTPLAYERLIST, &CStateUpdate::RecentPlayerListUpdate, eRecentPlayersLegends},
    {NETSTATE_RECENTPLAYERACTION, &CStateUpdate::RecentPlayerActionUpdate, eProceedAndBack},
    {NETSTATE_DOWNLOADEDLEVELCORRUPT, &CStateUpdate::MoveNext, eAccept},
    {NETSTATE_DOWNLOADEDLEVELMISSING, &CStateUpdate::MoveNext, eAccept},
    {NETSTATE_DOWNLOADEDLEVELVERIFY, &CStateUpdate::IdleUpdate, eNoLegend},
    {NETSTATE_DOWNLOADEDCAMFILECORRUPTCHECK, &CStateUpdate::DownloadedCamFileCorruptCheckUpdate, eNoLegend},
    {NETSTATE_DOWNLOADEDCAMFILECORRUPTMSG, &CStateUpdate::MoveNext, eAccept},
    {NETSTATE_STORAGEACCESS, &CStateUpdate::Move, eAcceptAndBack},
    {NETSTATE_LEADERBOARDCAMPAIGNSELECTION, &CStateUpdate::LBCampaignSelectionUpdate, eYAB},
    {NETSTATE_LEADERBOARDDISPLAY, &CStateUpdate::LBDisplayUpdate, eYFilterInfoB},
    {NETSTATE_LEADERBOARDPLAYERINFO, &CStateUpdate::MoveBackFriends, eYB},
    {NETSTATE_LEADERBOARDFILTER, &CStateUpdate::LBFilterUpdate, eYAB},
};

bool Query(CUIInputSystem::TEvents type) {
    return CMenuSystem::Get().QueryAndClearEvent(type, CMenuSystem::eNone);
}

// A or Start
bool Accept() {
    return Query(CUIInputSystem::eAction) || Query(CUIInputSystem::eStart);
}

// Back or B
bool Back() {
    return Query(CUIInputSystem::eBack) || Query(CUIInputSystem::eBButton);
}

void SetMovie(const char *name) {
    ZeroStrT<64> path;
    path = g_DataPath;
    path.Append("Video\\");
    path.Append(name);
    path.Append(".bik");
    globals._szMovieName = path;
}

void GoToShell() {
    CSettings::Get().SetLevel("shell.pak");
}

void EndVideo(uint32_t frame) {
    globals._video.Cleanup();
    globals._bVideoDone = true;
    globals._videoFrameCount = frame;
}

// The menus are over the shell, not over a level.
bool IsOverLevel() {
    const enetstate state = CNetState::Get()._Flow->_State;
    return (!CSettings::Get()._bIsInShell && !g_pShellHandler._bShellRunning) || state == NETSTATE_SHELLLOAD
            || state == NETSTATE_SHELLLOADFADEOUT;
}

CCampaign &CurrentCampaign() {
    return CCampaignManager::Get().GetCampaign(CSettings::Get()._currentCampaign);
}

const CamLevel &CurrentLevel() {
    return CurrentCampaign().GetLevel(CSettings::Get()._currentLevel);
}

CUIPlayer &LocalPlayer() {
    return CUIPlayerManager::Get().GetLocalPlayer();
}

// The data the HUD keeps for the team in view
HUDTeamData *ViewedTeamData() {
    const CCore *pCore = CHUDCmd::Get()._pViewedCore;
    if (!pCore || !pCore->_pActor)
        return nullptr;
    CAITeam *pTeam = pCore->_pActor->GetTeam();
    CAITeam *pRoot = pTeam ? pTeam->GetRoot() : nullptr;
    return pRoot ? pRoot->_pHUDTeamData : nullptr;
}

float LogicalAnalog(int id) {
    return static_cast<float>(g_InputSysManager->_LogicalAnalog._pData[id]._Value) * (1.0f / 32767.0f);
}

void ControlMap() {
    HUDTeamData *pData = ViewedTeamData();
    if (!pData)
        return;
    float x = LogicalAnalog(4), y = LogicalAnalog(5), zoom = LogicalAnalog(6);
    menu_keyboard::ControlMap(x, y, zoom);
    pData->_GPS.PanControl(x, y);
    if (pData->_GPS._bGPSInitialized)
        pData->_GPS._DesiredZoomLevel = zoom * 0.4f;
}

// Closing the objectives or the reports gives the HUD back to the team or the vehicle in view.
void ReturnToHUD() {
    CMenuSystem::Get().ActivateInGameShell(false, true);
    const CCore *pCore = CHUDCmd::Get()._pViewedCore;
    if (pCore && pCore->_pActor && pCore->_pActor->GetVehiclePtr())
        g_HUDStateMachine->SetDefaultVehicleState();
    else
        g_HUDStateMachine->SetDefaultTeamState();
}

void OpenMap(CMenuSystem::RequestType request) {
    CMenuSystem::Get()._MenuRequest = request;
    CMenuSystem::Get().ActivateInGameShell(true, true);
    if (!g_HUDStateMachine->_bSystemLocked)
        g_HUDStateMachine->SetState(&g_HUDStateMachine->_HUDStateGPS, true);
}

bool IsGameOverOrCinematic() {
    return (CHUDCmd::Get()._Flags & CHUDCmd::CINERACTIVE_MODE) || CScriptManager::Get()._bGameOver;
}

// The menu of a page whose data a state keeps, one entry for each game that was found
bool HasSearchResult() {
    const auto *pSearch = static_cast<const CNetGameSearch *>(CNetState::Get()._Flow->_pData);
    return pSearch && pSearch->GetCount() != 0;
}

}  // namespace

CStateUpdate &CStateUpdate::Get() {
    static CStateUpdateXbox Singleton;
    return Singleton;
}

CStateUpdate::CStateUpdate() {
    for (int i = 0; i < NETSTATE_NUM; i++) {
        _fnUpdate[i] = {this, &CStateUpdate::NotImplementedUpdate};
        _legends[i] = eNoLegend;
    }
    for (const UpdateEntry &entry : s_Updates) {
        _fnUpdate[entry.state] = {this, entry.update};
        _legends[entry.state] = entry.legend;
    }
}

CStateUpdate::~CStateUpdate() = default;

void CStateUpdate::Update(CUIMenu *pCurrentMenu) {
    _pData = nullptr;
    _event = NETSTATEEVENT_NONE;
    _branchID = 0;
    _pCurrentMenu = pCurrentMenu;
    CUIInputSystem::Get()._lockForKeys = false;
    const enetstate state = CNetState::Get()._Flow->_State;
    if (local_players::CurrentShell() || (!XBControllerLost() && !XBNetworkCableLost() && !XBDuplicateSignIn()))
        _fnUpdate[state]();
    CNetState::Get().Update(_event, _branchID, _pData);
}

TLegendType CStateUpdate::GetLegendState() {
    return _legends[CNetState::Get()._Flow->_State];
}

void CStateUpdate::SetLegendState(TLegendType ltype) {
    _legends[CNetState::Get()._Flow->_State] = ltype;
}

void CStateUpdate::EnterInGameInterrupt(const enetstate State, CMenuSystem::RequestType requestType) {
    if (!IsOverLevel())
        return;
    CMenuSystem &menus = CMenuSystem::Get();
    g_HUDStateMachine->SetDefaultState();
    if (State == NETSTATE_HINT || State == NETSTATE_RADARMAP || State == NETSTATE_SPAWNMAP
            || State == NETSTATE_REPORTING || State == NETSTATE_OBJECTIVES) {
        menus.ActivateInGameShell(false, false);
        CNetState::Get().Update(NETSTATEEVENT_OK, 0, _pData);
    }
    if (!globals._bVideoDone)
        EndVideo(globals._video._pdecoder ? globals._video._pdecoder->GetCurrFrame() : 0);
    menus._bBkgdWasActiveBefore =
            menus._bShellActive && !(State == NETSTATE_NETWORKERROR && !menus._bIsInGameShell);
    menus._MenuRequest = requestType;
    menus.ActivateInGameShell(true, true);
    menus._MenuRequest = requestType;
}

void CStateUpdate::ExitInGameInterrupt() {
    if (IsOverLevel() && !CMenuSystem::Get()._bBkgdWasActiveBefore)
        CMenuSystem::Get().ActivateInGameShell(false, true);
}

void CStateUpdate::IdleUpdate() {}

void CStateUpdate::NotImplementedUpdate() {}

void CStateUpdate::ProfileCreateUpdate() {
    UNPORTED("CStateUpdate::ProfileCreateUpdate");  // inlined
}

void CStateUpdate::TestUpdate() {
    if (Query(CUIInputSystem::eBlack))
        _event = NETSTATEEVENT_OK;
}

void CStateUpdate::MoveNext() {
    const bool accept = Accept();
    if (_pCurrentMenu->GetMenuItemList() && _pCurrentMenu->GetSelectedControlIndex() != 0)
        return;
    if (accept)
        _event = NETSTATEEVENT_OK;
}

void CStateUpdate::MoveBack() {
    if (Back())
        _event = NETSTATEEVENT_CANCEL;
}

void CStateUpdate::MoveNextAndBack() {
    const bool accept = Accept(), back = Back();
    if (!accept && !back)
        return;
    if (!_pCurrentMenu->GetMenuItemList())
        _event = accept ? NETSTATEEVENT_OK : NETSTATEEVENT_CANCEL;
    else if (accept && _pCurrentMenu->GetSelectedControlIndex() == 0)
        _event = NETSTATEEVENT_OK;
    else if (accept && _pCurrentMenu->GetSelectedControlIndex() == 1)
        _event = NETSTATEEVENT_CANCEL;
}

// The pages of the lobby: the triggers turn them.
void CStateUpdate::MoveNextBackLeftRight() {
    const enetstate state = CNetState::Get()._Flow->_State;
    const bool back = state != NETSTATE_BRIEFING && state != NETSTATE_SETTINGS && state != NETSTATE_PLAYERS && Back();
    const bool left = Query(CUIInputSystem::eLeftTrigger), right = Query(CUIInputSystem::eRightTrigger);
    int leftBranch = 0, rightBranch = 0;
    switch (state) {
    case NETSTATE_FACTIONSELECTION:
    case NETSTATE_SLOTSELECTION:
        leftBranch = 6;
        rightBranch = 4;
        break;
    case NETSTATE_BRIEFING:
        leftBranch = 3;
        rightBranch = CurrentCampaign()._bMultiplayer ? 5 : 6;
        break;
    case NETSTATE_SETTINGS:
        leftBranch = 4;
        rightBranch = 6;
        break;
    case NETSTATE_PLAYERS:
        leftBranch = CurrentCampaign()._bMultiplayer ? 5 : 4;
        rightBranch = 3;
        break;
    default:
        break;
    }
    if (back) {
        _event = NETSTATEEVENT_CANCEL;
    } else if (left) {
        _branchID = leftBranch;
        _event = NETSTATEEVENT_OK;
    } else if (right) {
        _branchID = rightBranch;
        _event = NETSTATEEVENT_OK;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::Move() {
    if (Back() || Accept())
        _event = NETSTATEEVENT_OK;
}

void CStateUpdate::MoveNextBackFriends() {
    CheckForFriends();
    MoveNextAndBack();
}

void CStateUpdate::MoveBackFriends() {
    CheckForFriends();
    MoveBack();
}

void CStateUpdate::CheckForFriends() {
    if (CNetService::Get().IsLoggedIn() && Query(CUIInputSystem::eYButton)) {
        _branchID = 4;
        _event = NETSTATEEVENT_INTERMEZZO;
    }
}

void CStateUpdate::MenuUpdate() {
    if (Accept()) {
        _branchID = _pCurrentMenu->GetSelectedControlIndex();
        _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::MovieUpdate() {
    if (!globals._bVideoDone && !Accept() && !Back())
        return;
    EndVideo(0);
    _event = NETSTATEEVENT_OK;
}

void CStateUpdate::StartUpdate() {
    CSettings &settings = CSettings::Get();
    if (!str::CompareNoCase(settings._commandLevel.GetString(), g_NotCommandLine.GetString())) {
        _branchID = 0;
    } else {
        _branchID = 2;
        g_InputSysPort->SetPrimaryPort(0);
        g_pShellHandler.InitShell();
        CProfileManager &profiles = CProfileManager::Get();
        ZeroWideStrT<17> name;
        name = profiles.GetProfileName(profiles.GetSelectedProfileIndex());
        profiles.SetSelectedProfile(name.GetString());
        if (profiles._bCurrentProfileUnread)
            profiles.PlayWithoutSaving();
        CBackGroundUI::SetBackGroundActive(true, false);
        globals._bLoadingDone = false;
        settings.SetLevel(settings._commandLevel.GetString());
    }
    globals._bCrossGameInviteAccept = false;
    _event = NETSTATEEVENT_OK;
}

void CStateUpdate::GlobalSettingsCorruptUpdate() {
    if (!Accept())
        return;
    CProfileManager &profiles = CProfileManager::Get();
    profiles.DeleteGlobalSettings();
    profiles.CreateGlobalSettings();
    profiles.SetUp(true);
    _branchID = 0;
    _event = NETSTATEEVENT_OK;
}

// Ours: also the page about files that were left out, after which the profile is there
void CStateUpdate::ProfileCorruptUpdate() {
    CProfileManager &profiles = CProfileManager::Get();
    MoveNext();
    if (_event != NETSTATEEVENT_OK || profiles._bCurrentProfileCorrupt)
        return;
    CProfileManager::ForgetLeftOut();
    _branchID = profiles.InitialProfileSame() ? 1 : 2;
    profiles._bJustCreated = false;
}

// The way on from the list, and from the page of one that can't be read now
static int AfterChoice() {
    CProfileManager &profiles = CProfileManager::Get();
    if (profiles._bCurrentProfileUnread)
        return 10;
    if (profiles._bCurrentProfileCorrupt || !CProfileManager::GetLeftOut().empty())
        return 4;
    profiles._bJustCreated = false;
    if (CNetService::Get().IsLoggedIn() && globals._bCrossGameInviteAccept) {
        globals._bCrossGameInviteAccept = false;
        return 5;
    }
    return profiles.InitialProfileSame() ? 3 : 6;
}

void CStateUpdate::ProfileSelectionUpdate() {
    CProfileManager &profiles = CProfileManager::Get();
    TLegendType &legend = _legends[NETSTATE_PROFILESELECTION];
    if (Back()) {
        if (legend == eYXAB || legend == eYAB) {
            _branchID = 3;
            _event = NETSTATEEVENT_OK;
        }
    } else if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        if (selected == 0) {
            uint32_t shortby;
            if (profiles._profileCount >= 17)
                _branchID = 1;
            else
                _branchID = CDiskSpaceManager::Get().HasSpaceForProfile(shortby) ? 0 : 7;
        } else {
            profiles.SetSelectedProfile(static_cast<unsigned int>(selected - 1));
            _branchID = AfterChoice();
        }
        _event = NETSTATEEVENT_OK;
    } else if (Query(CUIInputSystem::eDelete)) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        if (selected > 0) {
            ZeroWideStrT<17> name;
            name = profiles.GetProfileName(selected - 1);
            profiles.SetProfileToBeDeleted(name);
            _branchID = 2;
            _event = NETSTATEEVENT_OK;
        }
    } else if (const bool bUpload = _pCurrentMenu->GetSelectedControlIndex() > 0 && Query(CUIInputSystem::eLeftTrigger);
            bUpload || Query(CUIInputSystem::eRightTrigger)) {  // ours: WarriorSpy's cloud save
        const wchar *const pName = bUpload ? profiles.GetProfileName(_pCurrentMenu->GetSelectedControlIndex() - 1) : nullptr;
        _branchID = cloud_menu::Choose(pName) ? 8 : 9;
        _event = NETSTATEEVENT_OK;
    } else {
        CheckForFriends();
    }
    // Only a profile can be deleted, not the entry for a new one.
    if (_pCurrentMenu->GetSelectedControlIndex() == 0) {
        if (legend == eYXAB)
            legend = eYAB;
        if (legend == eYXA)
            legend = eYA;
    } else {
        if (legend == eYAB)
            legend = eYXAB;
        if (legend == eYA)
            legend = eYXA;
    }
}

// Ours: once more, or a new one in memory alone
void CStateUpdate::ProfileUnreadUpdate() {
    if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else if (Accept()) {
        CProfileManager &profiles = CProfileManager::Get();
        if (_pCurrentMenu->GetSelectedControlIndex() == 0) {
            profiles.SetSelectedProfile(profiles._unreadProfile.GetString());
            _branchID = AfterChoice();
        } else {
            profiles.PlayWithoutSaving();
            _branchID = 3;
        }
        _event = NETSTATEEVENT_OK;
    }
}

void CStateUpdate::ProfileConfirmDeleteUpdate() {
    if (Accept()) {
        CProfileManager &profiles = CProfileManager::Get();
        if (_pCurrentMenu->GetSelectedControlIndex() == 1)
            profiles.DeleteProfile(profiles._profileToBeDeleted);
        _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        _event = NETSTATEEVENT_OK;
    }
}

void CStateUpdate::ProfileChangeWarningUpdate() {
    if (Accept()) {
        _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        CProfileManager &profiles = CProfileManager::Get();
        profiles.SetSelectedProfile(profiles._intialProfile.GetString());
        _event = NETSTATEEVENT_OK;
    }
}

void CStateUpdate::CampaignSelectionUpdate() {
    CCampaignManager &campaigns = CCampaignManager::Get();
    if (!campaigns._bCampaignLoadingFlag) {
        CheckForFriends();
        return;
    }
    campaigns._bLevelLoadingFlag = false;
    CProfileManager &profiles = CProfileManager::Get();
    _branchID = !profiles._bJustCreated && !profiles.InitialProfileSame();
    profiles._bJustCreated = false;
    _event = NETSTATEEVENT_OK;
}

void CStateUpdate::MPCampaignSelectionUpdate() {
    if (CCampaignManager::Get()._bCampaignLoadingFlag) {
        _branchID = CNetState::Get()._Flow->_State == NETSTATE_MPCAMPAIGNSELECTION && !CurrentCampaign()._bMultiplayer;
        _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::MPDifficultyUpdate() {
    if (Accept()) {
        const auto difficulty = static_cast<TProfileDifficulty>(_pCurrentMenu->GetSelectedControlIndex());
        CUIGameSettings::Get()._gameSettings._mpDifficulty = difficulty;
        CProfileManager::Get().SetMPDifficulty(difficulty);
        _branchID = 0;
        _event = NETSTATEEVENT_CANCEL;
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::MainMenuUpdate() {
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        _event = NETSTATEEVENT_OK;
        switch (selected) {
        case 0: {
            globals._bSaveOverwrite = false;
            // Starting a game while much of the disc is not on the hard disk yet waits for the copy, once.
            static bool once = false;
            const CCacheManager &cache = CCacheManager::Get();
            if (!once && cache.GetSizeTotal() - cache.GetSizeDone() > 0x1900000) {
                once = true;
                g_bCacheOnce = true;
                g_bShowLogo = false;
                _branchID = 6;
                break;
            }
            _branchID = 0;
            break;
        }
        case 4:
            _legends[NETSTATE_PROFILESELECTION] = eYXAB;
            _branchID = 4;
            break;
        case 1:
        case 2:
        case 3:
            _branchID = selected;
            break;
        case 5:  // 6 in the menu's data, PortMenus.cpp; the battle drills' branch 5 is the bonus material's here
            CApplicationManager::Get()._bAppQuit = true;
            break;
        default:
            break;
        }
    } else if (Back()) {
        _branchID = 4;
        _event = NETSTATEEVENT_OK;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::BonusUpdate() {
    if (_pCurrentMenu->GetSelectedControlIndex() == 1 && Accept()) {
        SetMovie("ConceptArt");
        _branchID = 1;
        _event = NETSTATEEVENT_OK;
        return;
    }
    MenuUpdate();
}

void CStateUpdate::CreditsUpdate() {
    CCreditsManager &credits = CCreditsManager::Get();
    if (!Back() && !credits.IsFinished())
        return;
    credits.Start(false);
    if (!g_pShellHandler._bShellRunning) {
        GoToShell();
        _event = NETSTATEEVENT_OK;
        return;
    }
    _event = NETSTATEEVENT_CANCEL;
}

void CStateUpdate::BattleDrillsUpdate() {
    if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else if (Accept()) {
        const uint32_t selected = _pCurrentMenu->GetSelectedControlIndex();
        SetMovie(CBattleDrillsManager::Get().GetDrill(selected)._movieName);
        _event = NETSTATEEVENT_OK;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::BonusMoviesUpdate() {
    CBonusManager &bonuses = CBonusManager::Get();
    if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else if (bonuses.GetNumUnlockedBonuses() >= 1 && Accept()) {
        SetMovie(bonuses.GetUnlockedBonus(_pCurrentMenu->GetSelectedControlIndex())._movieName);
        _event = NETSTATEEVENT_OK;
    } else {
        CheckForFriends();
    }
    _legends[NETSTATE_BONUSMOVIES] = bonuses.GetNumUnlockedBonuses() < 1 ? eYB : eYAB;
}

void CStateUpdate::PlayMenuUpdate() {
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        if (selected < 0 || selected > 3)
            return;
        _event = NETSTATEEVENT_OK;
        if (selected != 0) {
            _branchID = selected + 2;
            return;
        }
        CSettings &settings = CSettings::Get();
        const CRC level = settings._currentLevel;
        if (CurrentCampaign()._DLPath && QuickVerifyDLLevel(level) != 1) {
            CNetState::Get().SetLevel(level);
            _branchID = QuickVerifyDLLevel(level) ? 7 : 6;
        } else if (globals._bSaveOverwrite) {
            _branchID = 0;
        } else if (CProfileManager::Get().HasSave()) {
            _branchID = !settings.LoadSave(true);
        } else {
            _branchID = 2;
        }
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
        CCampaignManager::Get().InitLevelAnimations(0, -1, false);
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::DifficultyUpdate() {
    CProfileManager &profiles = CProfileManager::Get();
    if (Accept()) {
        profiles.SetCurrentDifficulty(static_cast<TProfileDifficulty>(_pCurrentMenu->GetSelectedControlIndex()));
        profiles._bChangedDifficultyFlag = true;
    }
    if (profiles._bChangedDifficultyFlag) {
        profiles._bChangedDifficultyFlag = false;
        _branchID = 0;
        _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::SaveSpaceCheckUpdate() {
    uint32_t shortby;
    if (CDiskSpaceManager::Get().HasSpaceForSave(shortby)) {
        _branchID = 0;
    } else {
        globals.SetDiskSpaceMessage(shortby);
        _branchID = 1;
    }
    _event = NETSTATEEVENT_OK;
}

void CStateUpdate::SaveSpaceWarningUpdate() {
    if (!Accept())
        return;
    _branchID = 0;
    _event = NETSTATEEVENT_OK;
}

// After a level the menus are there again, with their background and music
static void ShowShell() {
    if (g_InputSysPort->_bPrimaryPortValid)
        g_InputSysManager->_PrimaryCaptureQueue.ReleaseFocus(&CMenuSystem::Get()._AttractModeCapture);
    CBackGroundUI::SetBackGroundActive(true, false);
    g_pShellHandler.StartMusic();
}

void CStateUpdate::LevelLoadingUpdate() {
    CMenuSystem &menus = CMenuSystem::Get();
    if (globals._bLevelLoadingFailed) {
        // The original went to the play menu or the lobby without a word, and a network game went on there
        globals._bLevelLoadingFailed = false;
        ShowShell();
        CSettings::Get()._currentLevel = globals._SelectedlevelName;
        _branchID = 3;
        _event = NETSTATEEVENT_OK;
    } else if (globals._bLoadingDone) {
        _branchID = 0;
        const char *intro = CurrentLevel().intro;
        if (*intro && !CSettings::Get()._bLoadingSave) {
            _branchID = 1;
            SetMovie(intro);
            menus._MenuRequest = CMenuSystem::REQUEST_INGAME_VIDEO_MENU;
            menus.ActivateInGameShell(true, true);
            menus._MenuRequest = CMenuSystem::REQUEST_NONE;
            CProfileManager::Get().UnlockBonus(CBonusManager::Get().GetBonusIdx(intro));
        }
        _event = NETSTATEEVENT_OK;
    }
}

void CStateUpdate::RestartUpdate() {
    CCampaignManager &campaigns = CCampaignManager::Get();
    CSettings &settings = CSettings::Get();
    if (campaigns._bLevelLoadingFlag) {
        campaigns._bLevelLoadingFlag = false;
        const CRC level = globals._SelectedlevelName;
        const CRC campaign = campaigns.GetCampaignFromLevel(level);
        _event = NETSTATEEVENT_OK;
        if (campaigns.GetCampaign(campaign)._DLPath && QuickVerifyDLLevel(level) != 1) {
            CNetState::Get().SetLevel(level);
            CNetManager::Get()._game._crcLevel = level;
            _branchID = QuickVerifyDLLevel(level) ? 3 : 1;
            return;
        }
        // A save of either campaign would be lost: ask first.
        bool coop;
        CProfileManager &profiles = CProfileManager::Get();
        if (profiles.HasSave(campaign, coop) || profiles.HasSave(settings._currentCampaign, coop)) {
            _branchID = 0;
            return;
        }
        globals._bSaveOverwrite = true;
        settings.SetCurrentCampaign(campaign);
        globals._SelectedlevelName = level;
        settings._currentLevel = level;
        _branchID = 2;
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::RestartOverwriteUpdate() {
    if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else if (Accept()) {
        if (_pCurrentMenu->GetSelectedControlIndex() == 1 && split_screen_menu::IsOpen()) {
            split_screen_menu::Overwrite();
            _event = NETSTATEEVENT_OK;
        } else if (_pCurrentMenu->GetSelectedControlIndex() == 1 && host_game_menu::IsAsking()) {
            host_game_menu::Overwrite();
            _event = NETSTATEEVENT_OK;
        } else if (_pCurrentMenu->GetSelectedControlIndex() == 1) {
            CSettings &settings = CSettings::Get();
            const CRC level = globals._SelectedlevelName;
            globals._bSaveOverwrite = true;
            settings.SetCurrentCampaign(CCampaignManager::Get().GetCampaignFromLevel(level));
            globals._SelectedlevelName = level;
            settings._currentLevel = level;
            CProfileManager::Get().DeleteSavedGame();
            _event = NETSTATEEVENT_OK;
        } else {
            _event = NETSTATEEVENT_CANCEL;
        }
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::ReplaySelectionUpdate() {
    CProfile &profile = CProfileManager::Get()._currentProfile;
    _legends[NETSTATE_REPLAYSELECTION] = profile._ReplayCount < 1 ? eYAB : eYXAB;
    if (Back()) {
        globals._bSaveOverwrite = false;
        _event = NETSTATEEVENT_CANCEL;
    } else if (Accept()) {
        if (profile._ReplayCount < 1) {
            _event = NETSTATEEVENT_CANCEL;
            return;
        }
        ZeroWideStrT<64> name;
        name = profile._replays[_pCurrentMenu->GetSelectedControlIndex()]._name;
        const CRC level = profile.GetLevelNameFromReplayName(name.GetString());
        CCampaignManager &campaigns = CCampaignManager::Get();
        _event = NETSTATEEVENT_OK;
        if (!campaigns.CampaignExistsFromLevel(level)) {
            _branchID = 2;
            return;
        }
        if (!CSettings::Get().LoadReplay(name)) {
            _branchID = 1;  // the page that says so
            return;
        }
        CNetState::Get().SetLevel(level);
        if (campaigns.GetCampaign(campaigns.GetCampaignFromLevel(level))._DLPath && QuickVerifyDLLevel(level) != 1)
            _branchID = QuickVerifyDLLevel(level) == -1 ? 6 : 5;
        else
            _branchID = 4;
    } else if (Query(CUIInputSystem::eDelete)) {
        if (profile._ReplayCount < 1)
            return;
        CReplaySaveManager::Get()._replayTobeDeleted = _pCurrentMenu->GetSelectedControlIndex();
        _branchID = 0;
        _event = NETSTATEEVENT_OK;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::ReplayDeleteUpdate() {
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        if (selected != 0) {
            if (selected != 1)
                return;
            CReplaySaveManager::Get().RemoveReplay(CReplaySaveManager::Get()._replayTobeDeleted);
        }
        _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        _event = NETSTATEEVENT_OK;
    }
}

void CStateUpdate::MultiplayerUIUpdate() {
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        if (selected == 0)
            _branchID = CNetService::Get().IsLoggedIn();
        else
            _branchID = selected + 1 + (selected == 2 && ad_hoc::IsAvailable());
        _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        // The campaign of the single player comes back.
        CSettings &settings = CSettings::Get();
        settings.SetCurrentCampaign(CProfileManager::Get().GetLastSPCampaign());
        globals._SelectedlevelName = CProfileManager::Get().GetLastSPLevel();
        settings._currentLevel = globals._SelectedlevelName;
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

// The entries: level, side, windows, start, continue
void CStateUpdate::SplitScreenUpdate() {
    split_screen_menu::Update();
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        if (selected == 0) {
            _branchID = 2;
            _event = NETSTATEEVENT_OK;
        } else if (selected == 3 && split_screen_menu::IsSaveInTheWay()) {
            _branchID = 3;
            _event = NETSTATEEVENT_OK;
        } else if (selected == 3 ? split_screen_menu::Begin() : selected == 4 && split_screen_menu::Continue()) {
            _branchID = split_screen_menu::IsCoop();
            _event = NETSTATEEVENT_OK;
        }
    } else if (split_screen_menu::TakeStart() && split_screen_menu::Begin()) {
        _branchID = split_screen_menu::IsCoop();
        _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        split_screen_menu::Close();
        _event = NETSTATEEVENT_CANCEL;
    }
}

void CStateUpdate::InGameMovieUpdate() {
    CNetManager &manager = CNetManager::Get();
    CMenuSystem &menus = CMenuSystem::Get();
    if (Accept())
        manager.SendSkipCinematic();
    if (!globals._bVideoDone) {
        if (!manager._skipCinematic)
            return;
        manager._skipCinematic = false;
    }
    EndVideo(0);
    _event = NETSTATEEVENT_OK;
    const enetstate state = CNetState::Get()._Flow->_State;
    if (state == NETSTATE_INTROMOVIE) {
        menus.ActivateInGameShell(false, true);
        return;
    }
    if (state != NETSTATE_OUTROMOVIE)
        return;
    if (CScoreManager::Get()._bWantDisplay) {
        menus._MenuRequest = CMenuSystem::REQUEST_SCORE_MENU;
        CScoreManager::Get()._bWantDisplay = false;
        menus.ActivateInGameShell(true, true);
        menus._MenuRequest = CMenuSystem::REQUEST_NONE;
        _branchID = 1;
        return;
    }
    CSettings &settings = CSettings::Get();
    if (!CNetState::Get().IsMultiplayer() && settings._currentCampaign == CRC_DEFAULT_SPCAMPAIGN) {
        CProfileManager &profiles = CProfileManager::Get();
        profiles.SetChapterDone(settings._currentLevel);
        CCampaign &campaign = CCampaignManager::Get().GetCampaign(CRC_DEFAULT_SPCAMPAIGN);
        const int next = campaign.GetLevelIndex(settings._currentLevel) + 1;
        if (next == campaign._LevelCount - 1) {
            profiles.SetLastSPLevel(campaign._Levels[next].displayName, true);
            settings._bGotoPlayMenu = true;
        }
    }
    GoToShell();
    globals._bLoadingDone = false;
}

// With split screen the machine's front end asks for what stops or ends the game, the windows' for their own pages
void CStateUpdate::InGameLoopUpdate() {
    const bool bMachine = !local_players::CurrentShell();
    if (bMachine && StopUpdate())
        return;
    if ((!bMachine || local_players::Count() == 1) && PagesUpdate())
        return;
    if (bMachine)
        ReplayUpdate();
}

bool CStateUpdate::StopUpdate() {
    CMenuSystem &menus = CMenuSystem::Get();
    CScoreManager &scores = CScoreManager::Get();
    if (menus._MenuRequest == CMenuSystem::REQUEST_PAUSE_MENU) {
        menus.ActivateInGameShell(true, true);
        menus._MenuRequest = CMenuSystem::REQUEST_NONE;
        _event = NETSTATEEVENT_OK;
        return true;
    }
    if (scores._bWantDisplay) {
        const CRC keep("UI-Mem");
        CSoundEngine::Get().FreeAllWaveBanks(&keep, 1);
        const char *outro = CurrentLevel().outro;
        _event = NETSTATEEVENT_OK;
        if (*outro && scores._cWinningFaction == LocalPlayer()._factionName) {
            SetMovie(outro);
            menus._MenuRequest = CMenuSystem::REQUEST_INGAME_VIDEO_MENU;
            menus.ActivateInGameShell(true, true);
            menus._MenuRequest = CMenuSystem::REQUEST_NONE;
            if (CNetState::Get().IsMultiplayer())
                CProfileManager::Get().UnlockBonus(CBonusManager::Get().GetBonusIdx(outro));
            else
                CProfileManager::Get().UnlockAllBonus();
            _branchID = 11;
            return true;
        }
        menus._MenuRequest = CMenuSystem::REQUEST_SCORE_MENU;
        scores._bWantDisplay = false;
        menus.ActivateInGameShell(true, true);
        _branchID = CNetState::Get().IsMultiplayer() && scores._bGameAborted ? 12 : 2;
        menus._MenuRequest = CMenuSystem::REQUEST_NONE;
        return true;
    }
    return false;
}

bool CStateUpdate::PagesUpdate() {
    CMenuSystem &menus = CMenuSystem::Get();
    const bool playback = CReplayManager::Get()._pPlaybackData != nullptr;
    if (CReportingManager::_View->_bSeen || menus._MenuRequest == CMenuSystem::REQUEST_REPORTING_MENU) {
        if (!playback && !IsGameOverOrCinematic()) {
            OpenMap(CMenuSystem::REQUEST_REPORTING_MENU);
            _branchID = 1;
            _event = NETSTATEEVENT_OK;
        }
        menus._MenuRequest = CMenuSystem::REQUEST_NONE;
        return true;
    }
    if (CObjectiveManager::_View->_bSeen || menus._MenuRequest == CMenuSystem::REQUEST_OBJECTIVES_MENU) {
        if (!playback && !IsGameOverOrCinematic()) {
            OpenMap(CMenuSystem::REQUEST_OBJECTIVES_MENU);
            _branchID = 7;
            _event = NETSTATEEVENT_OK;
        }
        menus._MenuRequest = CMenuSystem::REQUEST_NONE;
        return true;
    }
    if (CActivatePopup::Show()) {
        menus._MenuRequest = CMenuSystem::REQUEST_HINT_MENU;
        menus.ActivateInGameShell(true, false);
        _branchID = 3;
        _event = NETSTATEEVENT_OK;
        menus._MenuRequest = CMenuSystem::REQUEST_NONE;
        return true;
    }
    switch (menus._MenuRequest) {
    case CMenuSystem::REQUEST_RADAR_MENU:
        menus.ActivateInGameShell(true, false);
        _branchID = 4;
        _event = NETSTATEEVENT_OK;
        menus._MenuRequest = CMenuSystem::REQUEST_NONE;
        return true;
    case CMenuSystem::REQUEST_SAVING_MENU:
        return true;
    case CMenuSystem::REQUEST_SPAWN_MENU:
        menus.ActivateInGameShell(true, false);
        _branchID = 6;
        _event = NETSTATEEVENT_OK;
        menus._MenuRequest = CMenuSystem::REQUEST_NONE;
        return true;
    default:
        break;
    }
    return false;
}

void CStateUpdate::ReplayUpdate() {
    CMenuSystem &menus = CMenuSystem::Get();
    CReplayDisplay &replay = CReplayDisplay::Get();
    if (replay._bWantQuitToShell) {
        _event = NETSTATEEVENT_OK;
        if (!replay._bUserQuit) {
            _branchID = 12;
            GoToShell();
            return;
        }
        replay._bUserQuit = false;
        _branchID = 9;
        menus._MenuRequest = CMenuSystem::REQUEST_REPLAYQUIT;
        menus.ActivateInGameShell(true, true);
        menus._MenuRequest = CMenuSystem::REQUEST_NONE;
        replay.ReplayPlayPause(true);
        return;
    }
    if (!replay._bWantRestart)
        return;
    globals._bLoadingDone = false;
    if (CProfileManager::Get().HasSave()) {
        CReplayManager::Get().Cleanup();
        CSettings::Get().LoadReplay(CSettings::Get()._replayName);
        CReplayManager::Get().StartPlayback();
    }
    _branchID = 10;
    _event = NETSTATEEVENT_OK;
}

void CStateUpdate::SinglePlayerPauseMenuUpdate() {
    CProfileManager &profiles = CProfileManager::Get();
    int selected = 0;
    if (!Query(CUIInputSystem::eStart) && !Query(CUIInputSystem::eBButton)) {
        if (!Query(CUIInputSystem::eAction)) {
            CheckForFriends();
            return;
        }
        selected = _pCurrentMenu->GetSelectedControlIndex();
    }
    uint32_t shortby;
    switch (selected) {
    case 0:
        _branchID = 0;
        break;
    case 1:
        if (!CDiskSpaceManager::Get().HasSpaceForReplay(shortby))
            _branchID = 6;
        else
            _branchID = profiles._currentProfile._ReplayCount < 8 ? 3 : 2;
        break;
    case 2:
        _branchID = 5;
        break;
    case 3:
        _branchID = 1;
        break;
    case 4:
        profiles._bSavedSuccessfully = false;
        profiles._bSavingDone = false;
        CSettings::Get().Save(false, false);
        _branchID = 4;
        break;
    default:
        return;
    }
    _event = NETSTATEEVENT_OK;
}

void CStateUpdate::SinglePlayerPauseMenuExitUpdate() {
    if (g_CameraManager->_bPaused) {
        g_CameraManager->Pause(false);
        g_CameraManager->BeginPauseRestore();
        return;
    }
    if (!g_CameraManager->IsPauseRestoreDone())
        return;
    g_CameraManager->EndPauseRestore();
    CMenuSystem::Get().ActivateInGameShell(false, true);
    _branchID = 0;
    _event = NETSTATEEVENT_OK;
    CMenuSystem::Get()._bIsInGameShell = false;
}

void CStateUpdate::ReplayQuitConfirmUpdate() {
    if (Accept()) {
        if (_pCurrentMenu->GetSelectedControlIndex() == 1) {
            GoToShell();
            _event = NETSTATEEVENT_OK;
            return;
        }
    } else if (!Back()) {
        return;
    }
    CReplayDisplay &replay = CReplayDisplay::Get();
    replay.ReplayPlayPause(false);
    replay._bWantQuitToShell = false;
    replay._bHideDisplay = false;
    replay._bUserQuit = false;
    CMenuSystem::Get().ActivateInGameShell(false, true);
    CMenuSystem::Get()._bIsInGameShell = false;
    _event = NETSTATEEVENT_CANCEL;
}

void CStateUpdate::InGameReplaySelectionUpdate() {
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        CReplaySaveManager &replays = CReplaySaveManager::Get();
        replays.SetNewReplayName(CProfileManager::Get()._currentProfile._replays[selected]._name);
        replays._bReplaySavingFlag = false;
        _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::ReplayOverwriteConfirmUpdate() {
    if (Accept())
        _event = NETSTATEEVENT_OK;
    else if (Back())
        _event = NETSTATEEVENT_CANCEL;
    else
        CheckForFriends();
}

void CStateUpdate::ReplaySavingUpdate() {
    if (!CProfileManager::Get()._bSavingDone)
        return;
    _branchID = !CProfileManager::Get()._bSavedSuccessfully;
    _event = NETSTATEEVENT_OK;
}

void CStateUpdate::SaveSavingUpdate() {
    if (!CProfileManager::Get()._bSavingDone)
        return;
    _branchID = !CProfileManager::Get()._bSavedSuccessfully;
    _event = NETSTATEEVENT_OK;
}

void CStateUpdate::HintUpdate() {
    CMenuSystem &menus = CMenuSystem::Get();
    if (!CActivatePopup::Show()) {
        menus.ActivateInGameShell(false, false);
        _event = NETSTATEEVENT_OK;
        return;
    }
    if (CReportingManager::_View->_bSeen || menus._MenuRequest == CMenuSystem::REQUEST_REPORTING_MENU) {
        if (!IsGameOverOrCinematic()) {
            OpenMap(CMenuSystem::REQUEST_REPORTING_MENU);
            _branchID = 1;
            _event = NETSTATEEVENT_OK;
        }
    } else if (CObjectiveManager::_View->_bSeen || menus._MenuRequest == CMenuSystem::REQUEST_OBJECTIVES_MENU) {
        if (!IsGameOverOrCinematic()) {
            OpenMap(CMenuSystem::REQUEST_OBJECTIVES_MENU);
            _branchID = 7;
            _event = NETSTATEEVENT_OK;
        }
    } else if (menus._MenuRequest == CMenuSystem::REQUEST_PAUSE_MENU) {
        menus.ActivateInGameShell(false, false);
        menus.ActivateInGameShell(true, true);
        _branchID = 2;
        _event = NETSTATEEVENT_OK;
    } else if (menus._MenuRequest == CMenuSystem::REQUEST_RADAR_MENU) {
        menus.ActivateInGameShell(false, false);
        menus.ActivateInGameShell(true, false);
        _branchID = 3;
        _event = NETSTATEEVENT_OK;
    } else if (menus._MenuRequest == CMenuSystem::REQUEST_SPAWN_MENU) {
        menus.ActivateInGameShell(true, false);
        _branchID = 5;
        _event = NETSTATEEVENT_OK;
    } else {
        return;
    }
    menus._MenuRequest = CMenuSystem::REQUEST_NONE;
}

void CStateUpdate::ReportingUpdate() {
    CReportingManager &reports = CReportingManager::Get();
    CObjectiveManager &objectives = CObjectiveManager::Get();
    ControlMap();
    const bool playback = CReplayManager::Get()._pPlaybackData != nullptr;
    reports._View->_bSeenRequest = false;
    reports._View->_bReportingMode = false;
    const bool leave = Back() || CReportingManager::_View->_bReportingDone || !reports._View->_bSeen
            || CScoreManager::Get()._bWantDisplay || IsGameOverOrCinematic();
    if (!leave) {
        if (Query(CUIInputSystem::eDelete)) {
            if (!playback) {
                objectives._View->_bSeenRequest = true;
                objectives._View->_bSeen = true;
            }
            _branchID = 1;
            _event = NETSTATEEVENT_OK;
            return;
        }
        if (!playback && g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_NONE)
            reports._View->_bSeenRequest = true;
        reports._View->_bReportingMode = true;
        return;
    }
    CReportingManager::_View->_bReportingDone = true;
    ReturnToHUD();
    _event = NETSTATEEVENT_OK;
}

void CStateUpdate::ObjectivesUpdate() {
    CReportingManager &reports = CReportingManager::Get();
    CObjectiveManager &objectives = CObjectiveManager::Get();
    ControlMap();
    const bool playback = CReplayManager::Get()._pPlaybackData != nullptr;
    if (!playback)
        objectives._View->_bSeenRequest = false;
    objectives._View->_bObjectiveMode = false;
    objectives.RefreshStrings();
    const bool leave = Back() || CObjectiveManager::_View->_bObjectiveDone || !objectives._View->_bSeen
            || CScoreManager::Get()._bWantDisplay || IsGameOverOrCinematic();
    if (!leave) {
        if (Query(CUIInputSystem::eDelete)) {
            if (!playback && g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_NONE) {
                reports._View->_bSeenRequest = true;
                reports._View->_bSeen = true;
            }
            _branchID = 1;
            _event = NETSTATEEVENT_OK;
            return;
        }
        if (!playback)
            objectives._View->_bSeenRequest = true;
        objectives._View->_bObjectiveMode = true;
        return;
    }
    CObjectiveManager::_View->_bObjectiveDone = false;
    ReturnToHUD();
    _event = NETSTATEEVENT_OK;
}

void CStateUpdate::RadarMapUpdate() {
    if (!g_HUDRadar->_bEnabled)
        _event = NETSTATEEVENT_OK;
    else if (g_HUDRadar->_Mode == HUD_RADAR_MODE_SPAWN_POINTS)
        _event = NETSTATEEVENT_CANCEL;
}

void CStateUpdate::SpawnMapUpdate() {
    if (!g_HUDRadar->_bEnabled)
        _event = NETSTATEEVENT_OK;
    else if (g_HUDRadar->_Mode == HUD_RADAR_MODE_TEAM_SWITCH)
        _event = NETSTATEEVENT_CANCEL;
}

void CStateUpdate::InGameSavingUpdate() {
    if (!CProfileManager::Get()._bSavingDone)
        return;
    CMenuSystem::Get().ActivateInGameShell(false, true);
    _event = NETSTATEEVENT_OK;
}

void CStateUpdate::GameFailedMsgUpdate() {
    if (!Accept()) {
        CheckForFriends();
        return;
    }
    CMenuSystem &menus = CMenuSystem::Get();
    const int selected = _pCurrentMenu->GetSelectedControlIndex();
    if (selected == 0) {
        globals._bLoadingDone = false;
        bool coop;
        if (CProfileManager::Get().HasSave(CSettings::Get()._currentCampaign, coop))
            CSettings::Get().LoadSave(true);
    } else if (selected == 1) {
        globals._bLoadingDone = false;
    } else if (selected == 2) {
        menus._MenuRequest = CMenuSystem::REQUEST_INGAME_VIDEO_MENU;
        menus.ActivateInGameShell(true, true);
        menus._MenuRequest = CMenuSystem::REQUEST_NONE;
    } else {
        return;
    }
    _branchID = selected;
    _event = NETSTATEEVENT_OK;
}

void CStateUpdate::GameFailedMovieUpdate() {
    if (!globals._bVideoDone && !Accept() && !Back())
        return;
    EndVideo(0);
    globals._bLoadingDone = false;
    bool coop;
    if (CProfileManager::Get().HasSave(CSettings::Get()._currentCampaign, coop))
        CSettings::Get().LoadSave(true);
    _event = NETSTATEEVENT_OK;
}

// The missions played together one after the other
static CRC NextTogether(const CCampaign &campaign, CRC level) {
    const CamLevel *const pEnd = campaign._Levels + campaign._LevelCount;
    const CamLevel *const pNext = std::find_if<const CamLevel *>(campaign._Levels + campaign.GetLevelIndex(level) + 1, pEnd,
            [](const CamLevel &l) { return l.IsCoopPlayable(); });
    return pNext == pEnd ? CRC() : pNext->displayName;
}

// Over the network all come back to the lobby, as in the original; there the mission is the next one now, or after a
// defeat or a game that was ended the same one from its last save.
static void GoOnTogether(bool bWon) {
    const CRC campaign = CSettings::Get()._currentCampaign;
    CRC level = CSettings::Get()._currentLevel;
    if (AsOriginal())
        return;
    if (bWon) {
        if (coop_save::IsWriter() || coop_save::HasKept())
            coop_save::Delete(campaign);
        if (const CRC next = NextTogether(CurrentCampaign(), level); next != CRC()) {
            level = next;
            CProfileManager::Get().SetLastMPCampaign(campaign, false);
        }
        CProfileManager::Get().SetLastMPLevel(level, true);
    }
    CNetManager::Get().Redeploy(level, !bWon && coop_save::GetLevel(campaign) == level);
}

void CStateUpdate::ScoreUpdate() {
    CScoreManager &scores = CScoreManager::Get();
    if (scores._bGameAborted) {
        if (!Accept()) {
            CheckForFriends();
            return;
        }
        if (coop_save::IsActive() && !local_session::IsRunning()) {
            GoOnTogether(false);
            CUIGameSettings::Get()._bNewGame = true;  // the host ended it: no new round by itself, the lobby is open
        }
        GoToShell();
        globals._bLoadingDone = false;
        _event = NETSTATEEVENT_OK;
        return;
    }
    int left = 4, right = 5;
    switch (CNetState::Get()._Flow->_State) {
    case NETSTATE_SCOREOVERVIEW:
    case NETSTATE_MPSCORESUMMARY:
        left = 5;
        right = 4;
        break;
    case NETSTATE_SCOREPERFORMANCE:
    case NETSTATE_MPPERFORMANCE:
        left = 3;
        right = 5;
        break;
    case NETSTATE_SCOREMEDALS:
    case NETSTATE_MPMEDALS:
        left = 4;
        right = 3;
        break;
    default:
        break;
    }
    if (!Accept()) {
        if (Query(CUIInputSystem::eLeftTrigger)) {
            _branchID = left;
            _event = NETSTATEEVENT_OK;
        } else if (Query(CUIInputSystem::eRightTrigger)) {
            _branchID = right;
            _event = NETSTATEEVENT_OK;
        } else {
            CheckForFriends();
        }
        return;
    }
    _event = NETSTATEEVENT_OK;
    const bool won = scores._cWinningFaction == LocalPlayer()._factionName;
    CProfileManager &profiles = CProfileManager::Get();
    CSettings &settings = CSettings::Get();
    const bool bCoop = coop_save::IsActive();
    // The missions for two open one after the other, whether they are won alone or together.
    if (bCoop && won)
        profiles.SetChapterDone(settings._currentLevel);
    // At one machine together it goes on as with one player.
    if (CNetState::Get().IsMultiplayer() && !(bCoop && local_session::IsRunning())) {
        if (bCoop)
            GoOnTogether(won);
        GoToShell();
        globals._bLoadingDone = false;
        _branchID = 0;
        return;
    }
    if (!won) {
        CMenuSystem::Get()._MenuRequest = CMenuSystem::REQUEST_GAMEFAILEDMSG_MENU;
        _branchID = 2;
        return;
    }
    if (bCoop)
        coop_save::Delete(settings._currentCampaign);
    else
        profiles.UpdateCurrentScores();
    const bool original = settings._currentCampaign == CRC_DEFAULT_SPCAMPAIGN;
    CCampaign &campaign = CurrentCampaign();
    const int next = campaign.GetLevelIndex(settings._currentLevel) + 1;
    if (original && next == campaign._LevelCount) {
        // The end of the campaign
        _branchID = 1;
        profiles.SaveSelectedProfile();
    } else {
        if (original) {
            profiles.SetChapterDone(settings._currentLevel);
            if (bCoop) {
                profiles.SetLastMPCampaign(CRC_DEFAULT_SPCAMPAIGN, false);
                if (const CRC level = NextTogether(campaign, settings._currentLevel); level != CRC())
                    profiles.SetLastMPLevel(level, true);
            } else if (next <= campaign._LevelCount - 1) {
                const CRC level = campaign._Levels[next].displayName;
                profiles.SetLastSPLevel(level, true);
                settings._bGotoPlayMenu = true;
                settings.SetCurrentCampaign(CRC_DEFAULT_SPCAMPAIGN);
                globals._SelectedlevelName = level;
                settings._currentLevel = level;
            }
        }
        _branchID = 0;
    }
    GoToShell();
    globals._bLoadingDone = false;
}

void CStateUpdate::ShellLoadingUpdate() {
    if (!globals._bLoadingDone)
        return;
    CUIPlayerManager &players = CUIPlayerManager::Get();
    if (players._levelName.crc) {
        players._playerCount = 0;
        players._levelName.crc = 0;
    }
    ShowShell();
    CSettings &settings = CSettings::Get();
    if (!CNetState::Get().IsMultiplayer()) {
        settings.SetCurrentCampaign(CProfileManager::Get().GetLastSPCampaign());
        globals._SelectedlevelName = CProfileManager::Get().GetLastSPLevel();
        settings._currentLevel = globals._SelectedlevelName;
    }
    if (settings._bGotoPlayMenu) {
        settings._bGotoPlayMenu = false;
        _branchID = 1;
    } else if (local_session::IsRunning() && coop_save::IsActive()) {
        _branchID = 2;  // where they came from
    }
    _event = NETSTATEEVENT_OK;
}

void CStateUpdate::LoginFailedUpdate() {
    CBackGroundUI::SetShowSilentLoginFailedMsg(false);
    MoveNext();
}

void CStateUpdate::SignOutConfirmUpdate() {
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        if (selected == 0)
            _event = NETSTATEEVENT_CANCEL;
        else if (selected == 1)
            _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

static void CloseGameLobby() {
    CMenuSystem::Get().ActivateInGameShell(false, true);
    CMenuSystem::Get()._bIsInGameShell = false;
    g_CameraManager->Pause(false);
    g_CameraManager->BeginPauseRestore();
    g_CameraManager->_bCheckPauseRestore = true;
}

void CStateUpdate::MPInGameLobbyUpdate() {
    if (!_pCurrentMenu) {
        _branchID = 0;
        _event = NETSTATEEVENT_OK;
        return;
    }
    int selected = 0;
    if (!Query(CUIInputSystem::eStart) && !Query(CUIInputSystem::eBButton)) {
        if (!Query(CUIInputSystem::eAction)) {
            CheckForFriends();
            return;
        }
        selected = _pCurrentMenu->GetSelectedControlIndex();
    }
    uint32_t shortby;
    _event = NETSTATEEVENT_OK;
    switch (selected) {
    case 0:
        CloseGameLobby();
        _branchID = 0;
        break;
    case 1:
        if (!CDiskSpaceManager::Get().HasSpaceForReplay(shortby))
            _branchID = 6;
        else
            _branchID = CProfileManager::Get()._currentProfile._ReplayCount < 8 ? 3 : 2;
        break;
    case 2:
        _branchID = 5;
        _event = NETSTATEEVENT_INTERMEZZO;
        break;
    case 3:
        _branchID = 1;
        break;
    case 4:
        _branchID = 4;
        break;
    case 5:
        _branchID = 5;
        break;
    default:
        _event = NETSTATEEVENT_NONE;
        break;
    }
}

void CStateUpdate::MPQuitConfirmUpdate() {
    if (!Query(CUIInputSystem::eAction))
        return;
    const int selected = _pCurrentMenu->GetSelectedControlIndex();
    if (selected == 0) {
        _event = NETSTATEEVENT_CANCEL;
    } else if (selected == 1) {
        GoToShell();
        _event = NETSTATEEVENT_OK;
    }
}

void CStateUpdate::FactionSelectionUpdate() {
    CUIPlayerManager &players = CUIPlayerManager::Get();
    const CamLevel &level = CurrentLevel();
    TLegendType &legend = _legends[NETSTATE_FACTIONSELECTION];
    const int selected = _pCurrentMenu->GetSelectedControlIndex();
    // The last entry leaves the page; the one before it, after the factions, is the spectators'.
    const int last = _pCurrentMenu->GetChild(1)->_ControlList.count - 1;
    const CRC mine = LocalPlayer()._factionName;
    if (selected == last)
        legend = eYAB;
    else if (mine != SPECTATOR_FACTION && mine != FACTION_CLEAR && level.GetFactionIndex(mine) == selected)
        legend = eFactionLobbyLegendsWithSlots;
    else
        legend = eFactionLobbyLegends;
    // The buttons are left for the list, which has its own use for them.
    if (CUIInputSystem::Get().QueryEvent(CUIInputSystem::eAction, false)
            || CUIInputSystem::Get().QueryEvent(CUIInputSystem::eStart, false)) {
        if (selected == last) {
            _branchID = 0;
            _event = NETSTATEEVENT_OK;
        } else if (selected >= level.count) {
            players.ToggleSpectatorSlot();
        } else if (const CRC faction = level.factions[selected].name; mine != faction) {
            players.SetMyFactionName(faction);
            const CRC name = LocalPlayer()._factionName;
            CUIGameSettings::Get().SetFactionPriority(CProfileManager::Get().GetFactionPriority(name), name);
            players.FreeAllMySlots();
            g_SlotManager.SetMyPriorities();
            players._bPrioritiesChanged = true;
        }
    } else if (Query(CUIInputSystem::eRight)) {
        if (mine == SPECTATOR_FACTION || selected >= level.count || mine == FACTION_CLEAR
                || mine != level.factions[selected].name)
            return;
        _branchID = 1;
        _event = NETSTATEEVENT_OK;
    } else if (Query(CUIInputSystem::eDelete)) {
        if (mine == SPECTATOR_FACTION || selected >= level.count)
            return;
        const CRC faction = level.factions[selected].name;
        CUIGameSettings::Get().SetFactionPriority(CProfileManager::Get().GetFactionPriority(faction), faction);
        _branchID = 2;
        _event = NETSTATEEVENT_OK;
    } else {
        MoveNextBackLeftRight();
    }
}

void CStateUpdate::SlotSelectionUpdate() {
    if (Accept()) {
        CUIPlayerManager &players = CUIPlayerManager::Get();
        const auto &faction = CurrentLevel().GetFaction(LocalPlayer()._factionName);
        const unsigned int selected = _pCurrentMenu->GetSelectedControlIndex() & 0xff;
        if (selected >= static_cast<unsigned int>(faction.count)) {
            _branchID = 0;
            _event = NETSTATEEVENT_OK;
            return;
        }
        if (!players._bManualSlotSelection && !faction.slots[selected].optional)
            return;
        const unsigned char slot = g_SlotManager.GetIndexFromCRC(faction.slots[selected].name);
        if (players.IsSlotTaken(slot) && !players.IsSlotTakenByMe(slot))
            return;
        if (players.IsSlotSelected(slot))
            players.RemoveFromMySlots(slot, false);
        else
            players.AddToMySlots(slot);
    } else if (Query(CUIInputSystem::eLeft)) {
        _branchID = 3;
        _event = NETSTATEEVENT_OK;
    } else {
        MoveNextBackLeftRight();
    }
}

void CStateUpdate::SettingsUpdate() {
    MoveNextBackLeftRight();
}

void CStateUpdate::BriefingUpdate() {
    auto *pItems = static_cast<CUIMenuItemList *>(_pCurrentMenu->GetChild(1));
    // Up on the last entry goes round to the first.
    if (_pCurrentMenu->GetSelectedControlIndex() == pItems->_ControlList.count - 1 && Query(CUIInputSystem::eUp)
            && pItems->_ControlList.count > 1)
        pItems->SetSelectedItem(0);
    MoveNextBackLeftRight();
}

void CStateUpdate::PlayersUpdate() {
    const bool host = CNetManager::Get()._isHost;
    CUIPlayerManager &players = CUIPlayerManager::Get();
    _legends[NETSTATE_PLAYERS] = host ? eLobbyPlayerHostLegends : eLobbyPlayerClientLegends;
    if (Query(CUIInputSystem::eDelete) && CNetService::Get().IsLoggedIn()) {
        // The figures of the player on the leaderboard
        const CUIPlayer &player = players.GetPlayer(_pCurrentMenu->GetSelectedControlIndex());
        const CCampaign &campaign = CurrentCampaign();
        CUILeaderBoardManager &board = CUILeaderBoardManager::Get();
        board._bIsInGameLobby = true;
        board._numEntries = 1;
        board._campaignName = campaign._DisplayName;
        board._selectedLeaderBoardID = campaign._Levels->leaderboard;
        CLiveManager::Get().LeaderboardSetNumEntries(1);
        CLiveManager::Get().LeaderboardSetPivotUser(&player._playerID);
        _branchID = 8;
        _event = NETSTATEEVENT_OK;
        return;
    }
    if (host && Accept()) {
        const CUIPlayer &player = players.GetPlayer(_pCurrentMenu->GetSelectedControlIndex());
        if (LocalPlayer()._playerID._UniqueID != player._playerID._UniqueID) {
            players._selectedPlayersUserID = player._playerID;
            _branchID = 7;
            _event = NETSTATEEVENT_OK;
        }
    }
    MoveNextBackLeftRight();
}

void CStateUpdate::PrioritySelectionUpdate() {
    if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
        return;
    }
    if (!Accept())
        return;
    if (_pCurrentMenu->GetSelectedControlIndex() != _pCurrentMenu->GetMenuItemList()->_ControlList.count - 1)
        return;
    const CFactionPriority &priority = CUIGameSettings::Get()._factionPriority;
    CProfileManager::Get().SetFactionPriority(priority);
    CProfileManager::Get().SaveCurrentPriorities();
    if (priority._factionName == LocalPlayer()._factionName)
        g_SlotManager.SetMyPriorities();
    _event = NETSTATEEVENT_CANCEL;
}

void CStateUpdate::KickPlayerConfirmationUpdate() {
    if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else if (Accept()) {
        if (_pCurrentMenu->GetSelectedControlIndex() == 0) {
            _event = NETSTATEEVENT_CANCEL;
            return;
        }
        _pData = &CUIPlayerManager::Get()._selectedPlayersUserID;
        _event = NETSTATEEVENT_OK;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::GameLobbyUpdate() {
    CNetManager &manager = CNetManager::Get();
    const auto canStart = [&] {
        return manager._isHost && manager._game.IsEveryoneReady() && CUIPlayerManager::Get().IsSelectionComplete();
    };
    if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else if (canStart() && (Query(CUIInputSystem::eStart) || Query(CUIInputSystem::eAction))) {
        CUIPlayerManager::Get().RemoveExtraPlayers();
        _event = NETSTATEEVENT_OK;
    }
    _legends[NETSTATE_GAMELOBBY] = canStart() ? eAcceptAndBack : eBack;
}

void CStateUpdate::MPMatchExitConfirmationUpdate() {
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        if (selected == 0) {
            _event = NETSTATEEVENT_CANCEL;
        } else if (selected == 1) {
            _event = NETSTATEEVENT_OK;
            if (CNetManager::Get()._isHost)
                _branchID = 1;
            // The end is a command of the game, which stands still while its players share one machine
            if (CNetManager::Get()._isHost && CNetState::Get()._Flow->_State == NETSTATE_ENDGAME && !CNetState::Get().IsShared())
                CloseGameLobby();
        }
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::LANMenuUpdate() {
    if (!_pCurrentMenu)
        return;
    if (HasSearchResult())
        globals._lastSelectedOptimatchIndex = _pCurrentMenu->GetSelectedControlIndex();
    if (Query(CUIInputSystem::eDelete)) {
        _branchID = 0;
        _event = NETSTATEEVENT_OK;
    } else if (Accept()) {
        if (HasSearchResult()) {
            _branchID = (_pCurrentMenu->GetSelectedControlIndex() + 1) * 0x10000;
            _event = NETSTATEEVENT_OK;
        }
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else if (Query(CUIInputSystem::eRefresh)) {
        _branchID = 1;
        _event = NETSTATEEVENT_OK;
    }
}

void CStateUpdate::OptiMatchUpdate() {
    if (!_pCurrentMenu)
        return;
    const bool found = HasSearchResult();
    if (found)
        globals._lastSelectedOptimatchIndex = _pCurrentMenu->GetSelectedControlIndex();
    if (Accept()) {
        if (found) {
            _branchID = (_pCurrentMenu->GetSelectedControlIndex() + 1) * 0x10000;
            _event = NETSTATEEVENT_OK;
        }
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else if (Query(CUIInputSystem::eRefresh)) {
        _branchID = 1;
        _event = NETSTATEEVENT_OK;
    }
}

void CStateUpdate::MPMainMenuUpdate() {
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        _event = NETSTATEEVENT_OK;
        switch (selected) {
        case 0:
        case 1:
            CNetState::Get()._bVersusQuickMatch = selected == 0;
            _branchID = 0;
            break;
        case 2:
        case 3:
        case 4:
            _branchID = selected - 1;
            break;
        case 5:
            _branchID = 5;
            break;
        case 6:
            _branchID = 4;
            break;
        case 7:
            _branchID = 6;
            break;
        default:
            break;
        }
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::MPOptionsUpdate() {
    CNetState &state = CNetState::Get();
    if (Accept()) {
        switch (_pCurrentMenu->GetSelectedControlIndex()) {
        case 0:
            CUIAudioSettings::Get().SaveUseSpeakersFlag();
            _branchID = 5;
            _event = NETSTATEEVENT_INTERMEZZO;
            break;
        case 1:
            CUIAudioSettings::Get().SaveUseSpeakersFlag();
            _branchID = 1;
            _event = NETSTATEEVENT_OK;
            break;
        case 2:
            state.SetAppearOffline(!state._bAppearOffline);
            break;
        case 3:
            SwitchVoice();  // the original's switch between headset and television
            break;
        case 4:  // the port's: another account
            CUIAudioSettings::Get().SaveUseSpeakersFlag();
            _branchID = 2;
            _event = NETSTATEEVENT_OK;
            break;
        default:
            break;
        }
    } else if (Back()) {
        CUIAudioSettings::Get().SaveUseSpeakersFlag();
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::MPCreateMatchSettingsUpdate() {
    if (globals._processState) {
        globals._processState = false;
        switch (_pCurrentMenu->GetSelectedControlIndex()) {
        case 4:
            _branchID = 1;
            _event = NETSTATEEVENT_OK;
            break;
        case 5:
            _branchID = 2;
            _event = NETSTATEEVENT_OK;
            break;
        case host_game_menu::kBegin:
            _branchID = host_game_menu::IsSaveInTheWay() ? 5 : 0;
            host_game_menu::Begin();
            CUIGameSettings::Get().SaveChanges();
            _event = NETSTATEEVENT_OK;
            break;
        case host_game_menu::kContinue:
            if (host_game_menu::Continue()) {
                _branchID = 0;
                CUIGameSettings::Get().SaveChanges();
                _event = NETSTATEEVENT_OK;
            }
            break;
        default:
            break;
        }
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::MPOptimatchSettingsUpdate() {
    if (Accept()) {
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        if (selected == 0) {
            _branchID = 1;
            _event = NETSTATEEVENT_OK;
        } else if (selected == _pCurrentMenu->GetMenuItemList()->_ControlList.count - 1) {
            CUIGameSettings::Get().SaveChanges();
            _branchID = 0;
            _event = NETSTATEEVENT_OK;
        }
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::RecentPlayerListUpdate() {
    CUIRecentPlayerManager &recent = CUIRecentPlayerManager::Get();
    if (Accept()) {
        if (recent._playerCount > 0) {
            recent._currentIndex = _pCurrentMenu->GetSelectedControlIndex();
            _event = NETSTATEEVENT_OK;
        } else {
            _event = NETSTATEEVENT_CANCEL;
        }
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else if (CNetState::Get()._Flow->_Intermezzo && Query(CUIInputSystem::eRightTrigger)) {
        _branchID = 2;
        _event = NETSTATEEVENT_OK;
    }
}

void CStateUpdate::RecentPlayerActionUpdate() {
    if (!_pCurrentMenu)
        return;
    if (Accept()) {
        CUIRecentPlayerManager &recent = CUIRecentPlayerManager::Get();
        const auto user = [&] { return recent._players[recent._currentIndex].GetUserID(); };
        switch (_pCurrentMenu->GetSelectedControlIndex()) {
        case 0:
            CNetService::Get().AddFriend(user());
            break;
        case 1:
            CNetService::Get().WithdrawRequest(user());
            break;
        case 2:
            CNetState::Get().SetMute(user(), !CNetState::Get().IsMuted(user()));
            break;
        case 3:
            _branchID = 1;
            _event = NETSTATEEVENT_OK;
            break;
        default:
            break;
        }
    } else if (Back()) {
        _event = NETSTATEEVENT_OK;
    }
}

void CStateUpdate::LBCampaignSelectionUpdate() {
    if (Accept()) {
        const CCampaignManager &campaigns = CCampaignManager::Get();
        const int selected = _pCurrentMenu->GetSelectedControlIndex();
        const CCampaign &campaign = campaigns._campaigns[selected < campaigns._campaignCount ? selected : 0];
        CUILeaderBoardManager &board = CUILeaderBoardManager::Get();
        board._campaignName = campaign._DisplayName;
        board._selectedLeaderBoardID = campaign._Levels->leaderboard;
        board.SetMyRank();
        CLiveManager::Get().LeaderboardSetRankStart(board._pivot + 1);
        CLiveManager::Get().LeaderboardSetNumEntries(16);
        _branchID = 0;
        _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::LBDisplayUpdate() {
    CUILeaderBoardManager &board = CUILeaderBoardManager::Get();
    // The mouse selects in the list itself, which only had a stick to follow.
    if (!board._bNeedsUpdate && board._playerCount)
        board._selectedPlayerIndex = board._pivot + static_cast<uint32_t>(_pCurrentMenu->GetSelectedControlIndex());
    if (board._bNeedsUpdate && board._leaderboardType == eLRanks) {
        board._bNeedsUpdate = false;
        CLiveManager::Get().LeaderboardSetRankStart(board._pivot + 1);
        _branchID = 2;
        _event = NETSTATEEVENT_OK;
    } else if (Accept()) {
        if (board._playerCount) {
            _branchID = 0;
            _event = NETSTATEEVENT_OK;
        }
    } else if (Query(CUIInputSystem::eDelete)) {
        _branchID = 1;
        _event = NETSTATEEVENT_OK;
    } else if (Back()) {
        _event = NETSTATEEVENT_CANCEL;
    } else {
        CheckForFriends();
    }
}

void CStateUpdate::LBFilterUpdate() {
    CUILeaderBoardManager &board = CUILeaderBoardManager::Get();
    // The buttons are left for the list, which has its own use for them.
    if (!CUIInputSystem::Get().QueryEvent(CUIInputSystem::eAction, false)
            && !CUIInputSystem::Get().QueryEvent(CUIInputSystem::eStart, false)) {
        if (Back())
            _event = NETSTATEEVENT_CANCEL;
        else
            CheckForFriends();
        return;
    }
    switch (_pCurrentMenu->GetSelectedControlIndex()) {
    case 0:
        board._leaderboardType = eLRanks;
        break;
    case 1:
        board._leaderboardType = eLFriends;
        break;
    case 2:
    case 3:
    case 7: {
        CLiveManager &service = CLiveManager::Get();
        board._selectedPlayerIndex = 0;
        board._bResetToPivot = true;
        board._pivot = 0;
        service.LeaderboardSetRankStart(1);
        service.LeaderboardFriends(board._leaderboardType == eLFriends);
        if (board._listType == eLNearest)
            service.LeaderboardSetPivotUser(nullptr);
        else if (board._listType == eLBottom)
            service.LeaderboardSetRankStart(0xffffffff);
        _event = NETSTATEEVENT_OK;
        break;
    }
    case 4:
        board._listType = eLTop;
        break;
    case 5:
        board._listType = eLNearest;
        break;
    case 6:
        board._listType = eLBottom;
        break;
    default:
        break;
    }
}

void CStateUpdate::NetworkErrorUpdate() {
    const bool accept = Accept();
    const bool back = GetLegendState() == eAcceptAndBack && Back();
    if (!accept && !back)
        return;
    if (!_pCurrentMenu->GetMenuItemList())
        _event = accept ? NETSTATEEVENT_OK : NETSTATEEVENT_CANCEL;
    else if (accept && _pCurrentMenu->GetSelectedControlIndex() == 0)
        _event = NETSTATEEVENT_OK;
    else if (accept && _pCurrentMenu->GetSelectedControlIndex() == 1)
        _event = NETSTATEEVENT_CANCEL;
}

void CStateUpdate::DownloadedCamFileCorruptCheckUpdate() {
    _branchID = CCampaignManager::Get().GetDLError() != nullptr;
    _event = NETSTATEEVENT_OK;
}

}  // namespace fswth
