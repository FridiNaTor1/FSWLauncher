#include "fswth/network/CNetState.h"

#include "engine/once.h"
#include "fswth/ai/CAIActor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CProfile.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/network/CNetError.h"
#include "fswth/network/CNetPlayer.h"
#include "fswth/network/ad_hoc.h"
#include "fswth/network/CNetService.h"
#include "fswth/network/live_service.h"
#include "fswth/network/CNetStateXbox.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/strings.h"
#include "fswth/runtime/xbox_types.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/runtime/trace.h"
#include "fswth/ui/menueffects/CBackGroundUI.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/ui/menusystem/CloudMenu.h"
#include "fswth/ui/menusystem/DiscordMenu.h"
#include "fswth/ui/menusystem/CShellHandler.h"
#include "fswth/ui/menusystem/PortMenus.h"
#include "fswth/ui/menusystem/SplitScreenMenu.h"
#include "fswth/ui/menusystem/UIGlobals.h"

namespace fswth {

CNetState &CNetState::Get() {
    return fsw::Once([]() -> auto & {
        static CNetStateXbox Singleton;
        return Singleton;
    });
}

// The state functions by state; a menu of the name opens with the state.
static const CNetState::StateEntry s_States[] = {
    {NETSTATE_IDLE, &CNetState::IdleInit, &CNetState::IdleUpdate, nullptr},
    {NETSTATE_START, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, nullptr},
    {NETSTATE_TEST, &CNetState::WarningInit, &CNetState::WarningUpdate, "TestUI"},
    {NETSTATE_THQLOGO, &CNetState::WarningInit, &CNetState::WarningUpdate, "THQLogoUI"},
    {NETSTATE_PANDEMICLOGO, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "PandemicLogoUI"},
    {NETSTATE_GLOBALSETTINGSCORRUPT, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "GlobalSettingsCorruptUI"},
    {NETSTATE_PROFILESELECTION, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ProfileSelectionUI"},
    {NETSTATE_PROFILEALREADYEXISTS, &CNetState::WarningInit, &CNetState::WarningUpdate, "ProfileAlreadyExistsUI"},
    {NETSTATE_PROFILEMAXREACHED, &CNetState::WarningInit, &CNetState::WarningUpdate, "ProfileMaxReachedUI"},
    {NETSTATE_PROFILEDELETECONFIRM, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ProfileDeleteConfirmUI"},
    {NETSTATE_PROFILECREATE, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ProfileCreationUI"},
    {NETSTATE_PROFILECORRUPT, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ProfileCorruptUI"},
    {NETSTATE_PROFILEEXCESSWARNING, &CNetState::WarningInit, &CNetState::WarningUpdate, "ProfileExcessWarningUI"},
    {NETSTATE_PROFILECHANGEWARNING, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ProfileChangeWarningUI"},
    {NETSTATE_PROFILEDISKSPACEWARNING, &CNetState::WarningInit,
            &CNetState::WarningUpdate, "ProfileDiskSpaceWarningUI"},
    {NETSTATE_CAMPAIGNSELECTION, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "CampaignSelectionUI"},
    {NETSTATE_MAINMENU, &CNetState::MainMenuInit, &CNetState::MainMenuUpdate, "MainMenuUI"},
    {NETSTATE_OPTIONS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "OptionsUI"},
    {NETSTATE_AUDIOOPTIONS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "AudioOptionsUI"},
    {NETSTATE_VIDEOOPTIONS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "VideoOptionsUI"},
    {NETSTATE_VIDEOOPTIONSADVANCED, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "VideoOptionsAdvancedUI"},
    {NETSTATE_VIDEOOPTIONSRESOLUTION, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "VideoOptionsResolutionUI"},
    {NETSTATE_RENDERINGOPTIONS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "RenderingOptionsUI"},
    {NETSTATE_DETAILOPTIONS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "DetailOptionsUI"},
    {NETSTATE_CONTROLLEROPTIONS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ControllerOptionsUI"},
    {NETSTATE_CONTROLLERSELECT, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ControllerSetUpUI"},
    {NETSTATE_CONTROLLERSETUP, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ButtonMappingUI"},
    {NETSTATE_KEYMAPPINGBASIC, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "KeyMappingUI"},
    {NETSTATE_BONUS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "BonusUI"},
    {NETSTATE_CONCEPTART, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MovieUI"},
    {NETSTATE_CREDITS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "CreditsUI"},
    {NETSTATE_BIOS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "BiosUI"},
    {NETSTATE_CHEATS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "CheatsUI"},
    {NETSTATE_CHEATCONFIRMATION, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "CheatConfirmationUI"},
    {NETSTATE_BATTLEDRILLS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "BattleDrillsUI"},
    {NETSTATE_BATTLEDRILLMOVIEPLAYER, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MovieUI"},
    {NETSTATE_BONUSMOVIES, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "BonusMoviesUI"},
    {NETSTATE_BONUSMOVIEPLAYER, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MovieUI"},
    {NETSTATE_PLAYMENU, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "PlayMenuUI"},
    {NETSTATE_MEDALS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MedalsUI"},
    {NETSTATE_DIFFICULTY, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "DifficultyUI"},
    {NETSTATE_SAVECHECK, &CNetState::SaveCheckInit, &CNetState::SaveCheckUpdate, nullptr},
    {NETSTATE_RESTARTCHECK, &CNetState::RestartCheckInit, &CNetState::RestartCheckUpdate, nullptr},
    {NETSTATE_SAVESPACECHECK, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, nullptr},
    {NETSTATE_SAVESPACEWARNING, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "SaveSpaceWarningUI"},
    {NETSTATE_SAVECORRUPTMSG, &CNetState::WarningInit, &CNetState::WarningUpdate, "SaveCorruptMsgUI"},
    {NETSTATE_RESTART, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "RestartUI"},
    {NETSTATE_RESTARTOVERWRITEMSG, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "RestartOverwriteMsgUI"},
    {NETSTATE_REPLAYSELECTION, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ReplaySelectionUI"},
    {NETSTATE_REPLAYOVERWRITEMSG, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ReplayOverwriteMsgUI"},
    {NETSTATE_REPLAYCORRUPTMSG, &CNetState::WarningInit, &CNetState::WarningUpdate, "ReplayCorruptMsgUI"},
    {NETSTATE_REPLAYDELETECONFIRM, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ReplayDeleteConfirmUI"},
    {NETSTATE_CAMPAIGNMISSINGMSG, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "CampaignMissingMsgUI"},
    {NETSTATE_MULTIPLAYERUI, &CNetState::MultiplayerMainMenuInit,
            &CNetState::MultiplayerMainMenuUpdate, "MultiplayerUI"},
    {NETSTATE_LEVELLOADING, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "LevelLoadingUI"},
    {NETSTATE_INTROMOVIE, &CNetState::WarningInit, &CNetState::WarningUpdate, "MovieUI"},
    {NETSTATE_OUTROMOVIE, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MovieUI"},
    {NETSTATE_SINGLEPLAYERLOOP, &CNetState::SinglePlayerLoopInit, &CNetState::SinglePlayerLoopUpdate, nullptr},
    {NETSTATE_SINGLEPLAYERPAUSEMENU, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "PauseMenuUI"},
    {NETSTATE_SINGLEPLAYERPAUSEMENUEXIT, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "PauseMenuUI"},
    {NETSTATE_REPLAYQUITCONFIRM, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ReplayQuitConfirmation"},
    {NETSTATE_REPLAYDISKSPACEWARNING, &CNetState::WarningInit, &CNetState::WarningUpdate, "ReplayDiskSpaceWarningUI"},
    {NETSTATE_REPLAYMAXREACHED, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ReplayMaxReachedUI"},
    {NETSTATE_INGAMEREPLAYSELECTION, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ReplaySelectionUI"},
    {NETSTATE_REPLAYNAMESELECTION, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ReplayNameSelectionUI"},
    {NETSTATE_REPLAYOVERWRITECONFIRM, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ReplayOverwriteConfirmUI"},
    {NETSTATE_REPLAYSAVING, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ReplaySavingUI"},
    {NETSTATE_REPLAYSAVINGFAILED, &CNetState::WarningInit, &CNetState::WarningUpdate, "ReplaySavingFailedUI"},
    {NETSTATE_REPLAYSAVED, &CNetState::WarningInit, &CNetState::WarningUpdate, "ReplaySavedUI"},
    {NETSTATE_SAVEDISKSPACEWARNING, &CNetState::WarningInit, &CNetState::WarningUpdate, "SaveDiskSpaceWarningUI"},
    {NETSTATE_SAVESAVING, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "SaveSavedUI"},
    {NETSTATE_SAVESAVINGFAILED, &CNetState::WarningInit, &CNetState::WarningUpdate, "SaveSavedUI"},
    {NETSTATE_SAVESAVED, &CNetState::WarningInit, &CNetState::WarningUpdate, "SaveSavedUI"},
    {NETSTATE_HINT, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "HintUI"},
    {NETSTATE_REPORTING, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ReportingUI"},
    {NETSTATE_OBJECTIVES, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ObjectivesUI"},
    {NETSTATE_SCOREOVERVIEW, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ScoreOverviewUI"},
    {NETSTATE_SCOREPERFORMANCE, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ScorePerformanceUI"},
    {NETSTATE_SCOREMEDALS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ScoreMedalsUI"},
    {NETSTATE_SHELLLOADFADEOUT, &CNetState::WarningInit, &CNetState::WarningUpdate, "ShellLoadFadeOutUI"},
    {NETSTATE_SHELLLOAD, &CNetState::ShellLoadInit, &CNetState::ShellLoadUpdate, "LevelLoadingUI"},
    {NETSTATE_RADARMAP, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "RadarMapUI"},
    {NETSTATE_SPAWNMAP, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "SpawnMapUI"},
    {NETSTATE_INGAMESAVING, &CNetState::InGameSavingInit, &CNetState::InGameSavingUpdate, nullptr},
    {NETSTATE_GAMEFAILEDMSG, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "GameFailedMsgUI"},
    {NETSTATE_GAMEFAILEDMOVIE, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MovieUI"},
    {NETSTATE_LOGIN, &CNetState::LoginInit, &CNetState::LoginUpdate, "MPLoggingInUI"},
    {NETSTATE_LOGINFAILED, &CNetState::WarningInit, &CNetState::WarningUpdate, "MPLoggingInFailedUI"},
    {NETSTATE_SIGNOUT, &CNetState::SignOutInit, &CNetState::SignOutUpdate, nullptr},
    {NETSTATE_SIGNOUTCONFIRM, &CNetState::ConfirmInit, &CNetState::ConfirmUpdate, "MPSignOutConfirmUI"},
    {NETSTATE_MPMAINMENU, &CNetState::MultiplayerMainMenuInit, &CNetState::MultiplayerMainMenuUpdate, "MPMainMenuUI"},
    {NETSTATE_MPOPTIONS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MPOptionsUI"},
    {NETSTATE_GAMENAMECREATE, &CNetState::WarningInit, &CNetState::WarningUpdate, "MPGameNameCreateUI"},
    {NETSTATE_OPTIMATCHSETTINGS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MPOptimatchSettingsUI"},
    {NETSTATE_CREATEMATCHSETTINGS, &CNetState::CreateMatchSettingsInit,
            &CNetState::CreateMatchSettingsUpdate, "MPCreateMatchSettingsUI"},
    {NETSTATE_SPLITSCREEN, &CNetState::SplitScreenInit, &CNetState::ChoiceUpdate, "SplitScreenUI"},
    {NETSTATE_ADHOC, &CNetState::AdHocInit, &CNetState::AdHocUpdate, "AdHocUI"},
    {NETSTATE_ADHOCFAILED, &CNetState::WarningInit, &CNetState::WarningUpdate, "AdHocFailedUI"},
    {NETSTATE_DISCORD, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "DiscordUI"},
    {NETSTATE_CLOUDSAVE, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "CloudSaveUI"},
    {NETSTATE_PROFILEUNREAD, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ProfileUnreadUI"},
    {NETSTATE_OPTIONSUNSAVED, &CNetState::WarningInit, &CNetState::WarningUpdate, "OptionsUnsavedUI"},
    {NETSTATE_LANMENU, &CNetState::LANMenuInit, &CNetState::LANMenuUpdate, "MPLANGameUI"},
    {NETSTATE_MULTIPLAYER, &CNetState::MultiplayerInit, &CNetState::MultiplayerUpdate, nullptr},
    {NETSTATE_MULTIPLAYERLOOP, &CNetState::MultiplayerLoopInit, &CNetState::MultiplayerLoopUpdate, nullptr},
    {NETSTATE_GAMESEARCH, &CNetState::GameSearchInit, &CNetState::GameSearchUpdate, "MPMatchJoiningUI"},
    {NETSTATE_QUICKMATCH, &CNetState::QuickMatchInit, &CNetState::QuickMatchUpdate, "MPQuickMatchSearchingUI"},
    {NETSTATE_OPTIMATCH, &CNetState::OptiMatchInit, &CNetState::OptiMatchUpdate, "MPOptimatchSelectionUI"},
    {NETSTATE_OPTIMATCHSEARCH, &CNetState::OptiMatchSearchInit,
            &CNetState::OptiMatchSearchUpdate, "MPOptiMatchSearchingUI"},
    {NETSTATE_JOINDENIED, &CNetState::WarningInit, &CNetState::WarningUpdate, "MPJoinDeniedUI"},
    {NETSTATE_CREATINGMATCH, &CNetState::CreatingMatchInit, &CNetState::CreatingMatchUpdate, "MPCreatingMatchUI"},
    {NETSTATE_CREATEMATCHCONFIRM, &CNetState::ConfirmInit, &CNetState::ConfirmUpdate, "MPQuickMatchSearchFailedUI"},
    {NETSTATE_MPCAMPAIGNSELECTION, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MPLevelSelectionUI"},
    {NETSTATE_MPDIFFICULTYSELECTION, &CNetState::ConfirmInit, &CNetState::ConfirmUpdate, "DifficultyUI"},
    {NETSTATE_MPOPTIMATCHLEVELSELECTION, &CNetState::ConfirmInit,
            &CNetState::ConfirmUpdate, "MPOptimatchLevelSelectionUI"},
    {NETSTATE_FACTIONSELECTION, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MPGameLobbyFactionUI"},
    {NETSTATE_SLOTSELECTION, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MPGameLobbySlotUI"},
    {NETSTATE_BRIEFING, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MPGameLobbyBriefingUI"},
    {NETSTATE_SETTINGS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MPGameLobbySettingsUI"},
    {NETSTATE_PLAYERS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MPGameLobbyPlayersUI"},
    {NETSTATE_HOSTOPTIONS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MPGameLobbyHostOptionsUI"},
    {NETSTATE_KICKPLAYERCONFIRMATION, &CNetState::KickPlayerConfirmInit,
            &CNetState::KickPlayerConfirmUpdate, "MPKickPlayerConfirmationUI"},
    {NETSTATE_PRIORITYSELECTION, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MPGameLobbyPrioritySelectionUI"},
    {NETSTATE_GAMELOBBY, &CNetState::GameLobbyInit, &CNetState::GameLobbyUpdate, "MPGameLobbyUI"},
    {NETSTATE_ENTERLOBBY, &CNetState::EnterLobbyInit, &CNetState::EnterLobbyUpdate, nullptr},
    {NETSTATE_LEADERBOARDDOWNLOADSTATS, &CNetState::LeaderboardDownloadStatsInit,
            &CNetState::LeaderboardDownloadStatsUpdate, "LeaderBoardsAccessUI"},
    {NETSTATE_LEADERBOARDUPLOADSTATS, &CNetState::LeaderboardUploadStatsInit,
            &CNetState::LeaderboardUploadStatsUpdate, nullptr},
    {NETSTATE_MPSCORESUMMARY, &CNetState::ScoreSummaryInit, &CNetState::ScoreSummaryUpdate, "ScoreOverviewUI"},
    {NETSTATE_MPPERFORMANCE, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ScorePerformanceUI"},
    {NETSTATE_MPMEDALS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "ScoreMedalsUI"},
    {NETSTATE_LEAVEGAME, &CNetState::LeaveGameInit, &CNetState::LeaveGameUpdate, "MPMatchExitConfirmationUI"},
    {NETSTATE_ENDGAME, &CNetState::EndGameInit, &CNetState::EndGameUpdate, "MPMatchExitConfirmationUI"},
    {NETSTATE_MPINGAMELOBBYMENU, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MPInGameLobbyUI"},
    {NETSTATE_MATCHSETTINGS, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MatchSettingsUI"},
    {NETSTATE_QUITCONFIRMMENU, &CNetState::LeaveGameInit, &CNetState::LeaveGameUpdate, "QuitConfirmUI"},
    {NETSTATE_PLAYERSLIST, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "MPPlayersListUI"},
    {NETSTATE_MPLOSTHOST, &CNetState::WarningInit, &CNetState::WarningUpdate, "MPLostHostUI"},
    {NETSTATE_FRIENDSLIST, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "FriendsListUI"},
    {NETSTATE_FRIENDSACTION, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "FriendsActionUI"},
    {NETSTATE_FRIENDSREMOVECONFIRM, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "FriendsRemoveConfirmUI"},
    {NETSTATE_FRIENDSBLOCKREQUEST, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "FriendsBlockConfirmUI"},
    {NETSTATE_RECENTPLAYERLIST, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "RecentPlayersListUI"},
    {NETSTATE_RECENTPLAYERACTION, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "RecentPlayersActionUI"},
    {NETSTATE_DOWNLOADEDLEVELCORRUPT, &CNetState::DownloadableLevelWarningInit,
            &CNetState::DownloadableLevelWarningUpdate, "DownloadedLevelCorruptUI"},
    {NETSTATE_DOWNLOADEDLEVELMISSING, &CNetState::DownloadableLevelWarningInit,
            &CNetState::DownloadableLevelWarningUpdate, "DownloadedLevelMissingUI"},
    {NETSTATE_DOWNLOADEDLEVELVERIFY, &CNetState::DownloadedLevelVerifyInit,
            &CNetState::DownloadedLevelVerifyUpdate, "DownloadedLevelVerifyingUI"},
    {NETSTATE_DOWNLOADEDCAMFILECORRUPTCHECK, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, nullptr},
    {NETSTATE_DOWNLOADEDCAMFILECORRUPTMSG, &CNetState::WarningInit,
            &CNetState::WarningUpdate, "DownloadedCamFileCorruptUI"},
    {NETSTATE_STORAGEACCESS, &CNetState::WarningInit, &CNetState::WarningUpdate, "NOUI"},
    {NETSTATE_LEADERBOARDCAMPAIGNSELECTION, &CNetState::ChoiceInit,
            &CNetState::ChoiceUpdate, "LeaderBoardsCampaignSelectionUI"},
    {NETSTATE_LEADERBOARDDISPLAY, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "LeaderBoardsDisplayListUI"},
    {NETSTATE_LEADERBOARDPLAYERINFO, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "LeaderBoardsPlayerInfoUI"},
    {NETSTATE_LEADERBOARDFILTER, &CNetState::ChoiceInit, &CNetState::ChoiceUpdate, "LeaderBoardsFilterUI"},
};

CNetState::CNetState()
    : _wszGameName{}, _uNumPlayers(2), _uNumGamesPlayed(0), _bManualSlotSelection(false),
      _bAllowSpectators(false), _bAutoRecycleGames(false), _bVersusQuickMatch(false), _bLAN(false), _bNetworking(false),
      _bAppearOffline(false), _bVoiceThroughSpeakers(false),
      _bHasFriendRequest(false), _bHasNewGameInvite(false), _bJoinOptimatchGame(false), _bVerify(false), _bKicked(false),
      _bPlayerTalking{}, _bAnyPlayerTalking(false), _bContinue(false) {
    for (int i = 0; i < NETSTATE_NUM; i++) {
        _fnInit[i] = {this, &CNetState::NotImplementedInit};
        _fnUpdate[i] = {this, &CNetState::NotImplementedUpdate};
    }
    for (const StateEntry &entry : s_States)
        SetEntry(entry);
    CNetManager::Get().Init();
}

void CNetState::SetEntry(const StateEntry &entry) {
    _fnInit[entry.state] = {this, entry.init};
    _fnUpdate[entry.state] = {this, entry.update};
    _crcMenu[entry.state] = entry.menu ? CRC(entry.menu) : CRC();
}

CNetState::~CNetState() = default;

void CNetState::SetState(const enetstate State, const uint32_t msecs) {
    trace::Call("CNetState::SetState", "State", State);
    _Flow->_State = State;
    discord_menu::SetShown(State == NETSTATE_DISCORD);
    cloud_menu::SetShown(State == NETSTATE_CLOUDSAVE);
    _Flow->_pData = nullptr;
    _Flow->_Delay = 1;
    _Flow->_fProgress = 0.0f;
    SetTimeOut(msecs);
    Init();
}

enetstate CNetState::GetState() const {
    return _Flow->_State;
}

bool CNetState::GetInit() const {
    return _Flow->_bInit;
}

const void *CNetState::GetStateData() const {
    return _Flow->_pData;
}

float CNetState::GetStateProgress() const {
    return _Flow->_bTimeOut ? _Flow->_TimeOut.GetProgress() : _Flow->_fProgress;
}

HRESULT CNetState::GetLastError() const {
    return CNetError::GetLastError();
}

void CNetState::SetFriendRequest(const bool bFriendRequest) {
    _bHasFriendRequest = bFriendRequest;
}

bool CNetState::HasFriendRequest() const {
    return _bHasFriendRequest;
}

bool CNetState::HasNewGameInvite() const {
    return _bHasNewGameInvite;
}

bool CNetState::IsLoggedIn() const {
    return CNetService::Get().IsLoggedIn();
}

bool CNetState::IsEveryoneReady() const {
    return CNetManager::Get()._isHost && CNetManager::Get()._game.IsEveryoneReady();
}

bool CNetState::IsLobbyChanged() const {
    return CNetManager::Get()._bLobbyChanged;
}

bool CNetState::IsMatchCreated() const {
    return CNetManager::Get()._bLAN || CNetService::Get().IsMatchCreated();
}

bool CNetState::IsGameRunning() const {
    return !g_pShellHandler._bShellRunning;
}

bool CNetState::IsMultiplayer() const {
    const MULTIPLAYER_GAME_STATE state = CNetManager::Get()._state;
    return state == MULTIPLAYER_GAME_STATE_IN_LOBBY || state == MULTIPLAYER_GAME_STATE_NET_TIME_SYNC
            || state == MULTIPLAYER_GAME_STATE_IN_GAME;
}

bool CNetState::IsSession() const {
    return IsMultiplayer() || CReplayManager::Get().IsSession();
}

// With players at other machines: the game does not wait for one of them
bool CNetState::IsShared() const {
    return IsMultiplayer() && _bNetworking;
}

bool CNetState::IsSessionRunning() const {
    return IsMultiplayer() && !_bLAN && _bNetworking;
}

bool CNetState::IsHost() const {
    return CNetManager::Get()._isHost;
}

// Every tenth step of 33 ms: the commands of the players take effect together.
bool CNetState::IsNetworkTurn() const {
    return ZeroTime::GetSimTime()._lCurrentTime / 33 % 10 == 0;
}

bool CNetState::IsNetworkCableConnected() {
    return CNetManager::Get()._bLinkStatus;
}

bool CNetState::IsManualSlotSelection() const {
    return CNetManager::Get()._game._bManualSlotSelection;
}

bool CNetState::IsAllowSpectators() const {
    return CNetManager::Get()._game._bAllowSpectators;
}

bool CNetState::IsAutoRecycleGames() const {
    return CNetManager::Get()._game._bAutoRecycleGames;
}

bool CNetState::IsAnyPlayerTalking() const {
    return _bAnyPlayerTalking;
}

bool CNetState::IsPlayerTalking(const uint32_t index) const {
    return _bPlayerTalking[index];
}

bool CNetState::WasIKicked() const {
    return _bKicked;
}

uint32_t CNetState::GetDifficulty() const {
    return CNetManager::Get()._game._Difficulty;
}

uint32_t CNetState::GetMaxPlayers() const {
    return CNetManager::Get()._game._MaxPlayers;
}

CNetUserID CNetState::GetFriendUserID(const uint32_t index) const {
    return CNetService::Get().GetFriendUserID(index);
}

uint32_t CNetState::GetFriendIndex(const CNetUserID &UserID) const {
    return CNetService::Get().GetFriendIndex(UserID);
}

uint32_t CNetState::GetFriendsCount() const {
    return CNetService::Get().GetFriendsCount();
}

bool CNetState::IsFriendOnline(const uint32_t index) const {
    return CNetService::Get().IsFriendOnline(index);
}

bool CNetState::IsAlreadyFriend(const CNetUserID &UserID) const {
    return CNetService::Get().IsAlreadyFriend(UserID);
}

bool CNetState::AddFriend(const CNetUserID &UserID) {
    return CNetService::Get().AddFriend(UserID);
}

bool CNetState::RemoveFriend(const uint32_t index) {
    return CNetService::Get().RemoveFriend(index);
}

bool CNetState::AcceptRequest(const uint32_t index) {
    return CNetService::Get().AcceptRequest(index);
}

bool CNetState::RejectRequest(const uint32_t index, const bool bBlock) {
    return CNetService::Get().RejectRequest(index, bBlock);
}

bool CNetState::WithdrawRequest(const CNetUserID &userID) {
    return CNetService::Get().WithdrawRequest(userID);
}

bool CNetState::WithdrawRequest(const uint32_t index) {
    return CNetService::Get().WithdrawRequest(index);
}

bool CNetState::SendGameInvite(const uint32_t index) {
    return CNetService::Get().SendGameInvite(index);
}

bool CNetState::IsAppearOffline() const {
    return _bAppearOffline;
}

void CNetState::SetAppearOffline(const bool bAppearOffline) {
    _bAppearOffline = bAppearOffline;
    CLiveManager::Get().SetStateFlag(1, !Get()._bAppearOffline);
}

bool CNetState::IsVoiceThroughSpeakers(const CNetUserID *pUserID) const {
    if (!pUserID)
        return _bVoiceThroughSpeakers;
    const CNetPlayer *pPlayer = CNetManager::Get()._game.GetPlayerByUserID(*pUserID);
    return pPlayer && !pPlayer->IsVoiceBanned() && pPlayer->_bVoiceThroughSpeakers;
}

void CNetState::SetVoiceThroughSpeakers(const bool bVoiceThroughSpeakers) {
    _bVoiceThroughSpeakers = bVoiceThroughSpeakers;
    CNetManager::Get()._voice.UpdateWhereVoiceIsHeard();
}

bool CNetState::IsVoiceOn(const CNetUserID &rUserID) const {
    const CNetPlayer *pPlayer = CNetManager::Get()._game.GetPlayerByUserID(rUserID);
    return pPlayer && !Get().IsMuted(rUserID) && !pPlayer->IsVoiceBanned() && pPlayer->_bVoicePuckIn;
}

void CNetState::Init() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
    _fnInit[_Flow->_State]();
    if (_Flow->_Status != NETSTATESTATUS_FAILED)
        CMenuSystem::Get().LaunchMenu(_crcMenu[_Flow->_State]);
    _Flow->_bInit = true;
}

void CNetState::SetLevel(const CRC crcLevel) {
    _crcLevel = crcLevel;
    CNetManager::Get()._game._crcLevel = crcLevel;
}

void CNetState::SetGameName(const wchar *pwszGameName) {
    str::Copy(_wszGameName, pwszGameName, 32);
}

void CNetState::SetGameName(const char *pszGameName) {
    str::Copy(_wszGameName, pszGameName, 32);
}

bool CNetState::IsLAN() const {
    return _bLAN;
}

bool CNetState::SendChatMessage(const char *pszMessage) {
    if (!_bNetworking)
        return false;
    const MULTIPLAYER_GAME_STATE state = CNetManager::Get()._state;
    return (state == MULTIPLAYER_GAME_STATE_IN_GAME || state == MULTIPLAYER_GAME_STATE_IN_LOBBY)
            && CNetManager::Get().SendChatMessage(pszMessage);
}

void CNetState::NotImplementedUpdate(const enetstateevent, const uint32_t, const void *) {}

void CNetState::IdleInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::IdleUpdate(const enetstateevent Event, const uint32_t, const void *) {
    ChoiceUpdate(Event, 0, nullptr);
}

void CNetState::ConfirmInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::ConfirmUpdate(const enetstateevent Event, const uint32_t, const void *) {
    ChoiceUpdate(Event, 0, nullptr);
}

void CNetState::WarningInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::WarningUpdate(const enetstateevent Event, const uint32_t, const void *) {
    if (Event == NETSTATEEVENT_OK)
        _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::ChoiceInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

// OK with the branch the player chose; the way back is FAILED.
void CNetState::ChoiceUpdate(const enetstateevent Event, const uint32_t Branch, const void *) {
    if (Event == NETSTATEEVENT_OK)
        _Flow->_Status = static_cast<enetstatestatus>(NETSTATESTATUS_SUCCESS + Branch);
    else if (Event == NETSTATEEVENT_CANCEL)
        _Flow->_Status = NETSTATESTATUS_FAILED;
}

void CNetState::MultiplayerInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::MultiplayerUpdate(const enetstateevent, const uint32_t, const void *) {
    _Flow->_Status = _bNetworking ? NETSTATESTATUS_SUCCESS : NETSTATESTATUS_FAILED;
}

void CNetState::MultiplayerLoopInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::MultiplayerLoopUpdate(const enetstateevent Event, const uint32_t Branch, const void *) {
    if (Event == NETSTATEEVENT_CANCEL)
        _Flow->_Status = NETSTATESTATUS_SUCCESS;
    else
        ChoiceUpdate(Event, Branch, nullptr);
}

void CNetState::SinglePlayerLoopInit() {
    _bNetworking = false;
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::SinglePlayerLoopUpdate(const enetstateevent Event, const uint32_t Branch, const void *) {
    if (Event == NETSTATEEVENT_OK)
        ChoiceUpdate(Event, Branch, nullptr);
}

// Joins the game found, or asks for the downloaded campaign it needs.
static enetstatestatus JoinResult(CNetState &state, const CNetGameSearchResult &result) {
    state._GameSearchResult = result;
    const CRC level = state._GameSearchResult._crcLevel;
    CCampaignManager &campaigns = CCampaignManager::Get();
    if (campaigns.CampaignExistsFromLevel(level)) {
        const CRC campaign = campaigns.GetCampaignFromLevel(level);
        if (!campaigns.GetCampaign(campaign)._DLPath) {
            state.SetGameName(state._GameSearchResult._wszGameName);
            CNetManager::Get().JoinGame(state._GameSearchResult);
            return NETSTATESTATUS_SUCCESS;
        }
        if (campaigns.CampaignExists(campaign)) {
            state._bJoinOptimatchGame = true;
            state._crcLevel = level;
            return NETSTATESTATUS_SUCCESS3;
        }
    }
    return NETSTATESTATUS_SUCCESS4;
}

static void CancelSearch() {
    CNetManager &manager = CNetManager::Get();
    if (!manager._bLAN)
        CNetService::Get().OptiMatchCancel();
    manager.Reset();
    manager.Init();
}

void CNetState::QuickMatchInit() {
    SetTimeOut(30000);
    _bJoinOptimatchGame = false;
    _bKicked = _bDiffered = _bSaveUnusable = false;
    _bNetworking = true;
    _Flow->_Delay = 4;
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::QuickMatchUpdate(const enetstateevent Event, const uint32_t, const void *) {
    if (_Flow->_Delay == 1)
        CNetManager::Get().QuickMatch(CRC(), _bLAN);
    if (_Flow->_Delay != 0)
        return;
    CNetManager &manager = CNetManager::Get();
    manager.QuickMatchUpdate();
    if (manager._GameSearch._Count != 0)
        _Flow->_Status = JoinResult(*this, manager._GameSearch._Result[0]);
    // GAMESEARCH goes on to the page that says why
    if (manager._state == MULTIPLAYER_GAME_STATE_REQUEST_JOIN || manager._denied != CNetHandshakeDenyJoin::NO_ANSWER)
        _Flow->_Status = NETSTATESTATUS_SUCCESS;
    if (Event == NETSTATEEVENT_CANCEL && _Flow->_Status == NETSTATESTATUS_UPDATE) {
        manager.QuickMatchCancel();
        _Flow->_Status = NETSTATESTATUS_SUCCESS1;
    }
}

void CNetState::OptiMatchSearchInit() {
    QuickMatchInit();
}

void CNetState::OptiMatchSearchUpdate(const enetstateevent Event, const uint32_t, const void *) {
    if (_Flow->_Delay == 1) {
        SetLevel(_crcOptiMatchLevel);
        CNetManager::Get().OptiMatch(_crcLevel, _bLAN);
    } else if (_Flow->_Delay == 0) {
        CNetManager::Get().OptiMatchUpdate();
        if (CNetManager::Get()._GameSearch._Count != 0)
            _Flow->_Status = NETSTATESTATUS_SUCCESS;
    }
    if (Event == NETSTATEEVENT_CANCEL && _Flow->_Status == NETSTATESTATUS_UPDATE) {
        CancelSearch();
        _Flow->_Status = NETSTATESTATUS_FAILED;
    }
}

void CNetState::OptiMatchInit() {
    if (_bLAN) {
        _bJoinOptimatchGame = false;
        _bKicked = _bDiffered = _bSaveUnusable = false;
        _bNetworking = true;
        _Flow->_Delay = 4;
    }
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

// The upper half of the branch is the game chosen from the list, from 1.
void CNetState::OptiMatchUpdate(const enetstateevent Event, const uint32_t Branch, const void *) {
    if (_bLAN) {
        if (_Flow->_Delay == 1) {
            SetLevel(_crcOptiMatchLevel);
            CNetManager::Get().OptiMatch(_crcLevel, _bLAN);
        }
        if (_Flow->_Delay != 0)
            return;
    }
    CNetManager &manager = CNetManager::Get();
    manager.OptiMatchUpdate();
    _Flow->_pData = &manager._GameSearch;
    if (Event == NETSTATEEVENT_OK) {
        const uint32_t index = Branch >> 16;
        if (index >= 1 && index <= 16)
            _Flow->_Status = JoinResult(*this, manager._GameSearch._Result[index - 1]);
        else
            _Flow->_Status = static_cast<enetstatestatus>((Branch + NETSTATESTATUS_SUCCESS1) & 0xf);
    } else if (Event == NETSTATEEVENT_CANCEL && _Flow->_Status == NETSTATESTATUS_UPDATE) {
        CancelSearch();
        _Flow->_Status = NETSTATESTATUS_FAILED;
    }
}

const CNetGameSearch *CNetState::GameSearchGetData() const {
    return static_cast<const CNetGameSearch *>(_Flow->_pData);
}

void CNetState::GameSearchInit() {
    _bKicked = _bDiffered = _bSaveUnusable = false;
    _uNumGamesPlayed = 0;
    SetTimeOut(15000);
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::GameSearchUpdate(const enetstateevent, const uint32_t, const void *) {
    CNetManager &manager = CNetManager::Get();
    if (manager._bWaitForWay)
        SetTimeOut(15000);  // the service has a time limit of its own for that part
    if (manager._state != MULTIPLAYER_GAME_STATE_IN_GAME) {
        if (manager._state != MULTIPLAYER_GAME_STATE_NONE && !IsTimedOut()) {
            manager.UpdateHandshake();
            return;
        }
        _Flow->_Status = NETSTATESTATUS_FAILED;
        manager.Reset();
        manager.Init();
        return;
    }
    if (_bVerify) {
        _bVerify = false;
        const CRC level = manager._game._crcLevel;
        CCampaignManager &campaigns = CCampaignManager::Get();
        const bool exists = campaigns.CampaignExistsFromLevel(level);
        const CRC campaign = exists ? campaigns.GetCampaignFromLevel(level) : CRC();
        if (!exists || campaigns.GetCampaign(campaign)._DLPath) {
            if (exists && campaigns.CampaignExists(campaign)) {
                _crcLevel = level;
                _Flow->_Status = NETSTATESTATUS_SUCCESS3;
                return;
            }
            _Flow->_Status = NETSTATESTATUS_SUCCESS4;
            manager.LeaveGame();
            return;
        }
    }
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::CreateMatchSettingsInit() {
    _bJoinOptimatchGame = false;
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::CreateMatchSettingsUpdate(const enetstateevent Event, const uint32_t Branch, const void *) {
    ChoiceUpdate(Event, Branch, nullptr);
    if (_Flow->_Status != NETSTATESTATUS_SUCCESS)
        return;
    CCampaignManager &campaigns = CCampaignManager::Get();
    if (!campaigns.CampaignExistsFromLevel(_crcLevel)) {
        _Flow->_Status = NETSTATESTATUS_SUCCESS4;
        return;
    }
    const CRC campaign = campaigns.GetCampaignFromLevel(_crcLevel);
    if (campaigns.GetCampaign(campaign)._DLPath)
        _Flow->_Status = campaigns.CampaignExists(campaign) ? NETSTATESTATUS_SUCCESS3 : NETSTATESTATUS_SUCCESS4;
}

void CNetState::CreatingMatchInit() {
    _bKicked = _bDiffered = _bSaveUnusable = false;
    _bNetworking = true;
    CNetManager &manager = CNetManager::Get();
    manager._game._crcLevel = _crcLevel;
    const CGameSettings &settings = CUIGameSettings::Get()._gameSettings;
    // With spectators there is room for all eight, else for one player per squad.
    int slots = 8;
    if (!settings._allowSpectators) {
        CCampaignManager &campaigns = CCampaignManager::Get();
        const CCampaign &campaign = campaigns.GetCampaign(campaigns.GetCampaignFromLevel(_crcLevel));
        const CamLevel &level = campaign.GetLevel(_crcLevel);
        slots = 0;
        for (int i = 0; i < level.count; i++)
            slots += level.factions[i].count;
        slots = std::min(slots, 8);
    }
    manager._game._MaxPlayers = static_cast<uint32_t>(slots) & 0xf;
    manager._game._bManualSlotSelection = settings._allowManualSlotSelection;
    manager._game._bAllowSpectators = settings._allowSpectators;
    manager._game._bAutoRecycleGames = settings._automaticallyRecycle;
    manager._game._Difficulty = static_cast<uint32_t>(settings._mpDifficulty) & 3;
    manager._bLAN = _bLAN;
    if (!_bLAN)
        CNetService::Get().CreateMatch(_crcLevel, 0, 0, 0, true);
    _uNumGamesPlayed = 0;
    _Flow->_Timer.Start(1000);
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::CreatingMatchUpdate(const enetstateevent Event, const uint32_t, const void *) {
    CNetManager &manager = CNetManager::Get();
    if (Event == NETSTATEEVENT_CANCEL) {
        if (!manager._bLAN)
            CNetService::Get().CloseMatch();
        manager.Reset();
        manager.Init();
        _Flow->_Status = NETSTATESTATUS_INTERRUPTED;
    } else if (!manager.CreateMatchUpdate()) {
        _Flow->_Status = NETSTATESTATUS_FAILED;
        if (!_bLAN && live_service::WasOutdated()) {
            manager._denied = CNetHandshakeDenyJoin::OUTDATED;
            _Flow->_Status = NETSTATESTATUS_SUCCESS1;
        }
    } else if ((manager._state == MULTIPLAYER_GAME_STATE_IN_LOBBY || manager._state == MULTIPLAYER_GAME_STATE_IN_GAME)
            && _Flow->_Timer.IsFinished()) {
        _Flow->_Status = NETSTATESTATUS_SUCCESS;
    }
}

void CNetState::GameLobbyInit() {
    CNetManager &manager = CNetManager::Get();
    manager._bBeginGame = false;
    // After a round all come here past the page of the sides, which alone opened the game again: nobody could join any more.
    manager._game._bLocked = false;
    if (!_bLAN)
        CLiveManager::Get().SetJoinableStateFlag(true);
    // The host named another mission while this machine was on its way here by itself: nobody is ready for that one yet
    manager._bAllowCancelReady = CUIGameSettings::Get()._bNewGame;
    if (!manager._bAllowCancelReady)
        manager.SendLobby(true, false, false, false, nullptr);
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::GameLobbyUpdate(const enetstateevent Event, const uint32_t Branch, const void *) {
    CNetManager &manager = CNetManager::Get();
    _uNumPlayers = manager._game._NumPlayers;
    if (manager._isHost && manager._game.IsEveryoneReady() && Event == NETSTATEEVENT_OK) {
        ChoiceUpdate(Event, Branch, nullptr);
        manager.SendLobby(false, false, false, true, nullptr);
    } else if (Event == NETSTATEEVENT_CANCEL) {
        if (manager._isHost)
            _Flow->_Status = NETSTATESTATUS_FAILED;
        manager.SendLobby(false, !manager._isHost, false, false, nullptr);
    }
    // The host's save has to be here before the mission is loaded.
    if (manager._bBeginGame && !manager.ReceiveSave())
        return;
    if (manager._bBeginGame) {
        _Flow->_Status = NETSTATESTATUS_SUCCESS;
        _GameCopy = manager._game;
        CGameWorld::_bGoreOption = manager._game.IsGore();
        manager._bProcessLobby = false;
        manager._game.ClearReady();
        manager._game._bLocked = true;
        CLiveManager::Get().SetJoinableStateFlag(false);
    } else if (manager._bAllowCancelReady) {
        _Flow->_Status = NETSTATESTATUS_FAILED;
    }
    manager._bBeginGame = false;
    manager._bAllowCancelReady = false;
}

void CNetState::SplitScreenInit() {
    _bLAN = false;
    _bNetworking = false;
    split_screen_menu::Open();
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

// The list of LAN games follows, with the consoles near by instead
void CNetState::AdHocInit() {
    ad_hoc::Connect();
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::AdHocUpdate(const enetstateevent, const uint32_t, const void *) {
    const ad_hoc::State state = ad_hoc::GetState();
    if (state != ad_hoc::State::CONNECTING)
        _Flow->_Status = state == ad_hoc::State::ON ? NETSTATESTATUS_SUCCESS : NETSTATESTATUS_FAILED;
}

void CNetState::MainMenuInit() {
    split_screen_menu::Close();
    ad_hoc::Disconnect();
    _bLAN = false;
    _bNetworking = false;
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::MainMenuUpdate(const enetstateevent Event, const uint32_t Branch, const void *) {
    ChoiceUpdate(Event, Branch, nullptr);
}

void CNetState::LANMenuInit() {
    _bLAN = true;
    OptiMatchInit();
}

void CNetState::LANMenuUpdate(const enetstateevent Event, const uint32_t Branch, const void *pData) {
    OptiMatchUpdate(Event, Branch, pData);
}

void CNetState::MultiplayerMainMenuInit() {
    ad_hoc::Disconnect();
    _bLAN = false;
    _bNetworking = true;
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::MultiplayerMainMenuUpdate(const enetstateevent Event, const uint32_t Branch, const void *) {
    ChoiceUpdate(Event, Branch, nullptr);
}

void CNetState::LeaveGameInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::LeaveGameUpdate(const enetstateevent Event, const uint32_t, const void *) {
    if (Event == NETSTATEEVENT_OK) {
        if (_bNetworking)
            CNetManager::Get().LeaveGame();
        _bLAN = false;
        _uNumPlayers = 0;
    }
    ChoiceUpdate(Event, 0, nullptr);
}

void CNetState::EndGameInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::EndGameUpdate(const enetstateevent Event, const uint32_t Branch, const void *pData) {
    if (Event == NETSTATEEVENT_OK && CNetManager::Get()._isHost) {
        CNetCommands::Get().SendMPSetup(6);
        _Flow->_Status = NETSTATESTATUS_SUCCESS1;
    } else {
        LeaveGameUpdate(Event, Branch, pData);
    }
}

void CNetState::LoginInit() {
    SetTimeOut(30000);
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::LoginUpdate(const enetstateevent Event, const uint32_t, const void *) {
    if (Event == NETSTATEEVENT_CANCEL) {
        CNetService::Get().SignOut();
        _Flow->_Status = NETSTATESTATUS_INTERRUPTED;
    } else if (CNetService::Get().IsLoggedIn()) {
        _Flow->_Status = NETSTATESTATUS_SUCCESS;
        CBackGroundUI::SetShowSilentLoginFailedMsg(false);
    } else {
        CNetService::Get().Update();
        if (CNetService::Get().IsLoginFailed())
            _Flow->_Status = NETSTATESTATUS_FAILED;
    }
}

void CNetState::SignOutInit() {
    CNetService::Get().SignOut();
    live_service::SignOut();
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::SignOutUpdate(const enetstateevent, const uint32_t, const void *) {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::LeaderboardDownloadStatsInit() {
    CNetService::Get().DownloadStats();
    _Flow->_Timer.Start(1000);
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::LeaderboardDownloadStatsUpdate(const enetstateevent Event, const uint32_t, const void *) {
    if (Event == NETSTATEEVENT_CANCEL)
        _Flow->_Status = NETSTATESTATUS_FAILED;
    else if (!CNetService::Get().DownloadStatsUpdate() && _Flow->_Timer.IsFinished())
        _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

// The original waited a second or longer for Xbox Live. Here the result is kept at once and goes out beside the game.
void CNetState::LeaderboardUploadStatsInit() {
    if (IsSessionRunning())
        CNetService::Get().UploadStats();
    _Flow->_Status = NETSTATESTATUS_FAILED;  // on to the scores
}

void CNetState::LeaderboardUploadStatsUpdate(const enetstateevent, const uint32_t, const void *) {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::ScoreSummaryInit() {
    CNetManager::Get()._bProcessLobby = true;
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::ScoreSummaryUpdate(const enetstateevent Event, const uint32_t Branch, const void *) {
    ChoiceUpdate(Event, Branch, nullptr);
}

void CNetState::KickPlayerConfirmInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::KickPlayerConfirmUpdate(const enetstateevent Event, const uint32_t, const void *pData) {
    if (Event == NETSTATEEVENT_OK)
        CNetManager::Get().KickPeer(*static_cast<const CNetUserID *>(pData));
    ChoiceUpdate(Event, 0, nullptr);
}

void CNetState::ShellLoadInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
    if (g_pShellHandler._bShellRunning)
        _Flow->_Status = NETSTATESTATUS_FAILED;
    else
        CSettings::Get().SetLevel("shell.pak");
}

void CNetState::ShellLoadUpdate(const enetstateevent Event, const uint32_t Branch, const void *) {
    ChoiceUpdate(Event, Branch, nullptr);
}

void CNetState::DownloadedLevelVerifyInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::DownloadedLevelVerifyUpdate(const enetstateevent Event, const uint32_t Branch, const void *) {
    ChoiceUpdate(Event, Branch, nullptr);
    if (_bJoinOptimatchGame && _Flow->_Status == NETSTATESTATUS_SUCCESS) {
        SetGameName(_GameSearchResult._wszGameName);
        CNetManager::Get().JoinGame(_GameSearchResult);
        _bJoinOptimatchGame = false;
    }
}

void CNetState::DownloadableLevelWarningInit() {
    CNetManager::Get().LeaveGame();
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::DownloadableLevelWarningUpdate(const enetstateevent Event, const uint32_t Branch, const void *pData) {
    WarningUpdate(Event, Branch, pData);
}

void CNetState::SaveCheckUpdate(const enetstateevent, const uint32_t, const void *) {
    if (globals._bSaveOverwrite)
        return;
    bool corrupt = false;
    if (!CProfileManager::Get().HasSave(CSettings::Get()._currentCampaign, corrupt))
        _Flow->_Status = NETSTATESTATUS_SUCCESS;
    else if (!CSettings::Get().LoadSave(true))
        _Flow->_Status = NETSTATESTATUS_FAILED;
}

// A chapter chosen from the list without any save to overwrite starts at once.
void CNetState::RestartCheckInit() {
    CSettings &settings = CSettings::Get();
    const CRC level = globals._SelectedlevelName;
    const CRC campaign = CCampaignManager::Get().GetCampaignFromLevel(level);
    bool corrupt = false;
    if (CProfileManager::Get().HasSave(campaign, corrupt)
            || CProfileManager::Get().HasSave(settings._currentCampaign, corrupt))
        return;
    globals._bSaveOverwrite = true;
    settings.SetCurrentCampaign(campaign);
    globals._SelectedlevelName = level;
    settings._currentLevel = level;
    _Flow->_Status = NETSTATESTATUS_FAILED;
}

void CNetState::RestartCheckUpdate(const enetstateevent, const uint32_t, const void *) {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::EnterLobbyInit() {
    CNetManager &manager = CNetManager::Get();
    manager._bProcessLobby = true;
    // Another mission than the last one needs a new choice of the squads.
    if (_uNumGamesPlayed != 0 && manager._game._bAutoRecycleGames && manager._game._NumPlayers > 1
            && !CUIGameSettings::Get()._bNewGame) {
        _Flow->_Status = NETSTATESTATUS_FAILED;
    } else if (_uNumGamesPlayed != 0 && !manager._isHost) {
        // The host names the next mission as soon as he is through with the results. Who came to the end later than that
        // did not listen yet: he says which one he knows, and the host answers if it is another.
        manager.SendLobby(false, false, false, false, nullptr);
    }
    CCampaignManager &campaigns = CCampaignManager::Get();
    CCampaign &campaign = campaigns.GetCampaign(campaigns.GetCampaignFromLevel(_crcLevel));
    campaigns.InitLevelAnimations(nullptr, 0, false);
    campaigns.InitLevelAnimations(&campaign, campaign.GetLevelIndex(_crcLevel), true);
    _uNumGamesPlayed++;
}

void CNetState::EnterLobbyUpdate(const enetstateevent, const uint32_t, const void *) {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::InGameSavingInit() {
    _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

void CNetState::InGameSavingUpdate(const enetstateevent Event, const uint32_t, const void *) {
    if (Event == NETSTATEEVENT_OK)
        _Flow->_Timer.Start(1000);
    else if (_Flow->_Timer.IsFinished())
        _Flow->_Status = NETSTATESTATUS_SUCCESS;
}

static bool IsRadarOpen() {
    return g_HUDStateMachine->_pState == &g_HUDStateMachine->_HUDStateTeamRadar
            || g_HUDStateMachine->_pState == &g_HUDStateMachine->_HUDStateVehicleRadar;
}

static void CloseRadar() {
    if (!IsRadarOpen())
        return;
    const CCore *pCore = CHUDCmd::Get()._pViewedCore;
    if (pCore && pCore->_pActor && pCore->_pActor->GetVehiclePtr())
        g_HUDStateMachine->SetDefaultVehicleState();
    else
        g_HUDStateMachine->SetDefaultTeamState();
}

void CNetState::NetworkReset() {
    _Flow->_Interrupted = _bLAN ? 1 : 2;
    CNetManager::Get().LeaveGame();
    _bLAN = false;
    _uNumPlayers = 0;
    local_players::ForEach(CloseRadar);
}

bool CNetState::IsRecycledGame() const {
    return _uNumGamesPlayed > 1;
}

void CNetState::SetTimeOut(const uint32_t msecs) {
    _Flow->_bTimeOut = msecs != 0;
    if (_Flow->_bTimeOut)
        _Flow->_TimeOut.Start(msecs);
}

bool CNetState::IsTimedOut() const {
    return _Flow->_bTimeOut && _Flow->_TimeOut.IsFinished();
}

bool CNetState::CheckLostHost() {
    if (CNetManager::Get()._game.GetHostPlayer())
        return false;
    _Flow->_Interrupted = _bLAN ? 1 : 2;
    local_players::ForEach([] {
        if (IsRadarOpen())
            g_HUDStateMachine->SetDefaultState();
    });
    return true;
}

void CNetState::InGameUpdate(const enetstateevent Event, const uint32_t, const void *) {
    CNetManager &manager = CNetManager::Get();
    CNetGame &game = manager._game;
    _bAnyPlayerTalking = false;
    if (manager._wasIKicked) {
        CheckLostHost();
        _bKicked = true;
    }
    if (_bNetworking
            && (manager._state == MULTIPLAYER_GAME_STATE_IN_GAME || manager._state == MULTIPLAYER_GAME_STATE_IN_LOBBY)) {
        for (uint32_t i = 0; i < game._NumPlayers; i++) {
            const CNetPlayer *pPlayer = game.GetPlayerByIndex(i);
            if (!pPlayer->_bLocal && XNetGetConnectStatus(pPlayer->_inAddr) == XNET_CONNECT_STATUS_LOST)
                manager.RemoveRemotePlayer(i);
        }
        const bool voice = manager._voice._xhv._isInit && game._NumPlayers > 1;
        for (uint32_t i = 0; i < 8; i++) {
            const CNetPlayer *pPlayer = voice ? game.GetPlayerByIndex(i) : nullptr;
            _bPlayerTalking[i] = pPlayer && !pPlayer->_bLocal && manager._voice.IsPeerTalking(i);
            _bAnyPlayerTalking |= _bPlayerTalking[i];
        }
        if (!game.GetHostPlayer()) {
            _Flow->_Interrupted = _bLAN ? 1 : 2;
            local_players::ForEach(CloseRadar);
        }
    }
    if (_Flow->_Interrupted != 0)
        return;
    // A choice in the lobby goes out before anything that has arrived is read: the host's word from before it would take
    // it back (the original read first).
    const bool bLobby = manager._state == MULTIPLAYER_GAME_STATE_IN_LOBBY;
    if (Event == NETSTATEEVENT_UPDATE && (bLobby || (_bNetworking && manager._bProcessLobby)))
        manager.SendLobby(game.GetLocalPlayer()->_bReady, false, false, false, nullptr);
    if (bLobby) {
        manager.UpdateHandshake();
        return;
    }
    if (_bNetworking)
        manager.UpdateInLobby();
    if (_bNetworking || IsMultiplayer() || !g_pShellHandler._bShellRunning)
        manager.Update();
}

// States where a lost connection is reported only later
static bool IsErrorDelayed(const enetstate state) {
    switch (state) {
    case NETSTATE_XBCONTROLLERLOST:
    case NETSTATE_LEVELLOADING:
    case NETSTATE_SHELLLOAD:
    case NETSTATE_SHELLLOADFADEOUT:
    case NETSTATE_INTROMOVIE:
    case NETSTATE_OUTROMOVIE:
    case NETSTATE_GAMEFAILEDMOVIE:
    case NETSTATE_THQLOGO:
    case NETSTATE_PANDEMICLOGO:
    case NETSTATE_BATTLEDRILLMOVIEPLAYER:
    case NETSTATE_BONUSMOVIEPLAYER:
    case NETSTATE_CONCEPTART:
    case NETSTATE_DOWNLOADEDLEVELVERIFY:
        return true;
    default:
        return false;
    }
}

// A window's own front end: the part of Update that is not the machine's
void CNetState::UpdateWindow(const enetstateevent Event, const uint32_t Branch, const void *pData) {
    _Flow->_Status = NETSTATESTATUS_UPDATE;
    _fnUpdate[_Flow->_State](Event, Branch, pData);
    _Flow->_bInit = false;
    ProcessStates(false, 0);
    if (_Flow->_bInit && _Flow->_Status == NETSTATESTATUS_FAILED)
        ProcessStates(false, 0);
}

void CNetState::Update(const enetstateevent Event, const uint32_t Branch, const void *pData) {
    if (Event == NETSTATEEVENT_INTERMEZZO) {
        ProcessStates(true, Branch);
        if (_Flow->_bInit && _Flow->_Status == NETSTATESTATUS_FAILED)
            ProcessStates(false, 0);
        return;
    }
    static bool bOnce = true;
    if (!bOnce)
        _Flow->_Status = NETSTATESTATUS_UPDATE;
    bOnce = false;
    if (_bLAN || CNetService::Get().IsLoggedIn()) {
        CNetManager::Get()._voice.Update();
        CNetManager::Get().UpdateLinkStatus();
        if (CNetError::HasErrorOccured() && _Flow->_State != NETSTATE_NETWORKERROR)
            static_cast<CNetStateXbox &>(Get()).NetworkErrorPreInit();
    }
    if (CNetService::Get().IsLoggedIn())
        CNetService::Get().Update();
    InGameUpdate(Event, Branch, pData);
    if (_Flow->_Interrupted == 0 || _Flow->_State == NETSTATE_LEVELLOADING || _Flow->_State == NETSTATE_SHELLLOAD
            || _Flow->_State == NETSTATE_DOWNLOADEDLEVELVERIFY) {
        _fnUpdate[_Flow->_State](Event, Branch, pData);
        _Flow->_bInit = false;
        if (_Flow->_Status == NETSTATESTATUS_UPDATE && IsTimedOut())
            _Flow->_Status = NETSTATESTATUS_TIMEOUT;
        if (_Flow->_Delay != 0)
            _Flow->_Delay--;
    }
    ProcessStates(false, 0);
    if (_Flow->_bInit && _Flow->_Status == NETSTATESTATUS_FAILED)
        ProcessStates(false, 0);
    if (!CNetError::HasErrorOccured() || _Flow->_State == NETSTATE_NETWORKERROR) {
        if (CMenuSystem::Get()._bShellActive && _crcMenu[_Flow->_State].GetCRC() && !IsErrorDelayed(_Flow->_State)
                && !IsIntermezzo() && IsUnsavedNews())
            ProcessStates(true, 6);
        return;
    }
    static_cast<CNetStateXbox &>(Get()).NetworkErrorPreInit();
    if (IsErrorDelayed(_Flow->_State))
        return;
    if (_Flow->_State == NETSTATE_HINT || _Flow->_State == NETSTATE_REPORTING || _Flow->_State == NETSTATE_RADARMAP
            || _Flow->_State == NETSTATE_SPAWNMAP || _Flow->_State == NETSTATE_OBJECTIVES) {
        g_HUDStateMachine->SetDefaultState();
        CMenuSystem::Get().ActivateInGameShell(false, false);
        _Flow->_Status = NETSTATESTATUS_SUCCESS;
        ProcessStates(false, 0);
    }
    Update(NETSTATEEVENT_INTERMEZZO, 2, nullptr);
}

CNetGame &CNetState::GetGameCopy() const {
    return const_cast<CNetGame &>(_GameCopy);
}

void CNetState::ClearGameCopy() {
    _GameCopy.Clear();
}

void CNetState::SetNetworking(const bool value) {
    _bNetworking = value;  // inlined
}

bool CNetState::IsNetworking() const {
    return _bNetworking;  // inlined
}

void CNetState::SetVersusQuickMatch(const bool value) {
    _bVersusQuickMatch = value;  // inlined
}

bool CNetState::IsVersusQuickMatch() const {
    return _bVersusQuickMatch;  // inlined
}

void CNetState::SetNumPlayers(const uint32_t value) {
    _uNumPlayers = value;  // inlined
}

uint32_t CNetState::GetNumPlayers() const {
    return _uNumPlayers;  // inlined
}

void CNetState::SetOptiMatchLevel(const CRC value) {
    _crcOptiMatchLevel = value;  // inlined
}

CRC CNetState::GetOptiMatchLevel() const {
    return _crcOptiMatchLevel;  // inlined
}

CRC CNetState::GetLevel() const {
    return _crcLevel;  // inlined
}

const wchar *CNetState::GetGameName() const {
    return _wszGameName;
}

bool CNetState::IsIntermezzo() const {
    return _Flow->_Intermezzo != 0;
}

void CNetState::NotImplementedInit() {}

void CNetState::SaveCheckInit() {}

}  // namespace fswth
