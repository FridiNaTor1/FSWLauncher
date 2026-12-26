#include "fswth/ui/menusystem/VisibleFunctionRepository.h"

#include <algorithm>

#include "fswth/hud/hud_indicators/HUDRadar.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/menu/controls/CUIVariableTextControl.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/main/Constants.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CCheatCodeManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetService.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/CNetStateXbox.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/ui/manager/CBattleDrillsManager.h"
#include "fswth/ui/manager/CBonusManager.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/manager/CUILeaderBoardManager.h"
#include "fswth/ui/manager/CUIRecentPlayerManager.h"
#include "fswth/ui/menusystem/CShellHandler.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

static bool s_bHideMenuFirst;
CUIDataRegistryObj g_RegistryIsHost("IsHost", reinterpret_cast<void *>(IsHost), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryIsClient("IsClient", reinterpret_cast<void *>(IsClient), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryDemoScoreFootNoteVisible("DemoScoreFootNoteVisible", reinterpret_cast<void *>(IsDemo),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryCacheLoadingVisible("CacheLoadingVisible",
        reinterpret_cast<void *>(CacheLoadingVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryIsXboxLiveGame("IsXboxLiveGame", reinterpret_cast<void *>(IsXboxLiveGame),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryVersusVisible("VersusVisible", reinterpret_cast<void *>(VersusVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryCoopVisible("CoopVisible", reinterpret_cast<void *>(CoopVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryStartButtonVisible("StartButtonVisible", reinterpret_cast<void *>(StartButtonVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryProfileVisible("ProfileVisible", reinterpret_cast<void *>(ProfileVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryProfileScrollVisible("ProfileScrollVisible",
        reinterpret_cast<void *>(ProfileScrollVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryProfileUpArrowVisible("ProfileUpArrowVisible",
        reinterpret_cast<void *>(UpArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryProfileDownArrowVisible("ProfileDownArrowVisible",
        reinterpret_cast<void *>(ProfileDownArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryProfileMaxReachedMsgVisible("ProfileMaxReachedMsgVisible",
        reinterpret_cast<void *>(ProfileMaxReachedMsgVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryProfileSpaceMaxedVisible("ProfileSpaceMaxedVisible",
        reinterpret_cast<void *>(ProfileSpaceMaxedVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryCampaignVisible("CampaignVisible", reinterpret_cast<void *>(CampaignVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySPCampaignUpVisible("SPCampaignUpVisible", reinterpret_cast<void *>(UpArrowVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySPCampaignDownVisible("SPCampaignDownVisible",
        reinterpret_cast<void *>(CampaignDownArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLevelVisible("LevelVisible", reinterpret_cast<void *>(LevelVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRestartUpArrowVisible("RestartUpArrowVisible",
        reinterpret_cast<void *>(UpArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRestartDownArrowVisible("RestartDownArrowVisible",
        reinterpret_cast<void *>(LevelDownArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryReplayVisible("ReplayVisible", reinterpret_cast<void *>(ReplayVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryReplayUpArrowVisible("ReplayUpArrowVisible", reinterpret_cast<void *>(UpArrowVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryReplayDownArrowVisible("ReplayDownArrowVisible",
        reinterpret_cast<void *>(ReplayDownArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryPlayButtonVisible("PlayButtonVisible", reinterpret_cast<void *>(PlayButtonVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryResumeButtonVisible("ResumeButtonVisible",
        reinterpret_cast<void *>(ResumeButtonVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryBattleDrillsUpArrowVisible("BattleDrillsUpArrowVisible",
        reinterpret_cast<void *>(UpArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryBattleDrillsDownArrowVisible("BattleDrillsDownArrowVisible",
        reinterpret_cast<void *>(BattleDrillsDownArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryBattleDrillVisible("BattleDrillVisible", reinterpret_cast<void *>(BattleDrillVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryBonusMoviesUpArrowVisible("BonusMoviesUpArrowVisible",
        reinterpret_cast<void *>(UpArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryBonusMoviesDownArrowVisible("BonusMoviesDownArrowVisible",
        reinterpret_cast<void *>(BonusMoviesDownArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryBonusMovieVisible("BonusMovieVisible", reinterpret_cast<void *>(BonusMovieVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryReplayListVisible("ReplayListVisible", reinterpret_cast<void *>(ReplayListVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryReplayListNotVisible("ReplayListNotVisible",
        reinterpret_cast<void *>(ReplayListNotVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRadarMapReinforcementVisible("RadarMapReinforcementVisible",
        reinterpret_cast<void *>(RadarMapReinforcementVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryHasReports("HasReports", reinterpret_cast<void *>(HasReports), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryHasNoReports("HasNoReports", reinterpret_cast<void *>(HasNoReports),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryHasObjectives("HasObjectives", reinterpret_cast<void *>(HasObjectives),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryHasNoObjectives("HasNoObjectives", reinterpret_cast<void *>(HasNoObjectives),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryPlayMenuHeadingVisible("PlayMenuHeadingVisible",
        reinterpret_cast<void *>(PlayMenuHeadingVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLevelNameVisible("LevelNameVisible", reinterpret_cast<void *>(LevelNameVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySelectedSliderVisible("SelectedSliderVisible",
        reinterpret_cast<void *>(SelectedSliderVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryUnSelectedSliderVisible("UnSelectedSliderVisible",
        reinterpret_cast<void *>(UnSelectedSliderVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySelectedSoundVisible("SelectedSoundVisible",
        reinterpret_cast<void *>(SelectedSliderVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryUnSelectedSoundVisible("UnSelectedSoundVisible",
        reinterpret_cast<void *>(UnSelectedSliderVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryCheckBoxSelectedVisible("CheckBoxSelectedVisible",
        reinterpret_cast<void *>(CheckBoxSelectedVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryCheckBoxUnSelectedVisible("CheckBoxUnSelectedVisible",
        reinterpret_cast<void *>(CheckBoxUnSelectedVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySubTitleVisible("SubTitleVisible", reinterpret_cast<void *>(SubTitleVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryGoreVisible("GoreVisible", reinterpret_cast<void *>(GoreVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryProfanityVisible("ProfanityVisible", reinterpret_cast<void *>(ProfanityVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryVibrateVisible("VibrateVisible", reinterpret_cast<void *>(VibrateVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryToggleABVisible("ToggleABVisible", reinterpret_cast<void *>(ToggleABVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryCTSVisible("CTSVisible", reinterpret_cast<void *>(CTSVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryScoreOverViewVisible("ScoreOverViewVisible",
        reinterpret_cast<void *>(ScoreOverViewVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryScoreOverViewUpVisible("ScoreOverViewUpVisible",
        reinterpret_cast<void *>(UpArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryScoreOverViewDownVisible("ScoreOverViewDownVisible",
        reinterpret_cast<void *>(ScoreOverViewDownVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryScorePerformanceVisible("ScorePerformanceVisible",
        reinterpret_cast<void *>(ScoreOverViewVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryScorePerformanceUpVisible("ScorePerformanceUpVisible",
        reinterpret_cast<void *>(UpArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryScorePerformanceDownVisible("ScorePerformanceDownVisible",
        reinterpret_cast<void *>(ScoreOverViewDownVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryScoreMedalVisible("ScoreMedalVisible", reinterpret_cast<void *>(ScoreMedalVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryScoreMedalUpVisible("ScoreMedalUpVisible", reinterpret_cast<void *>(UpArrowVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryScoreMedalDownVisible("ScoreMedalDownVisible",
        reinterpret_cast<void *>(ScoreOverViewDownVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRibbonVisible("RibbonVisible", reinterpret_cast<void *>(RibbonVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryPCVisible("PCVisible", reinterpret_cast<void *>(PCVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryXboxVisible("XboxVisible", reinterpret_cast<void *>(XboxVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryMPLevelVisible("MPLevelVisible", reinterpret_cast<void *>(LevelVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryMPLevelUpArrowVisible("MPLevelUpArrowVisible",
        reinterpret_cast<void *>(UpArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryMPLevelDownArrowVisible("MPLevelDownArrowVisible",
        reinterpret_cast<void *>(MPLevelDownArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySpectatorCheckVisible("SpectatorCheckVisible",
        reinterpret_cast<void *>(SpectatorCheckVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryManualSlotSelectionVisible("ManualSlotSelectionVisible",
        reinterpret_cast<void *>(ManualSlotSelectionVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryManualSlotSelectionCheckVisible("ManualSlotSelectionCheckVisible",
        reinterpret_cast<void *>(ManualSlotSelectionCheckVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRecycleGameCheckVisible("RecycleGameCheckVisible",
        reinterpret_cast<void *>(RecycleGameCheckVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryMatchPrivateCheckVisible("MatchPrivateCheckVisible",
        reinterpret_cast<void *>(MatchPrivateCheckVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySpectatorDisableVisible("SpectatorDisableVisible",
        reinterpret_cast<void *>(MatchSettingsDisabled), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryManualSlotSelectionDisableVisible("ManualSlotSelectionDisableVisible",
        reinterpret_cast<void *>(MatchSettingsDisabled), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRecycleGameDisableVisible("RecycleGameDisableVisible",
        reinterpret_cast<void *>(MatchSettingsDisabled), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLobbyFactionVisible("LobbyFactionVisible",
        reinterpret_cast<void *>(LobbyFactionVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLobbySpectatorFactionVisible("LobbySpectatorFactionVisible",
        reinterpret_cast<void *>(LobbySpectatorFactionVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLobbySlotVisible("LobbySlotVisible", reinterpret_cast<void *>(LobbySlotVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySlotLobbySlotVisible("SlotLobbySlotVisible",
        reinterpret_cast<void *>(SlotLobbySlotVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLobbyPlayerVisible("LobbyPlayerVisible", reinterpret_cast<void *>(LobbyPlayerVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLobbySettingComboVisible("LobbySettingComboVisible",
        reinterpret_cast<void *>(LobbySettingComboVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLobbyBriefingLineVisible("LobbyBriefingLineVisible",
        reinterpret_cast<void *>(LobbyBriefingLineVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryMPGameLobbyBriefingUpArrowVisible("MPGameLobbyBriefingUpArrowVisible",
        reinterpret_cast<void *>(MPGameLobbyBriefingUpArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryMPGameLobbyBriefingDownArrowVisible("MPGameLobbyBriefingDownArrowVisible",
        reinterpret_cast<void *>(MPGameLobbyBriefingDownArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryMPGameLobbyBriefingVisible("MPGameLobbyBriefingVisible",
        reinterpret_cast<void *>(MPGameLobbyBriefingVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryMPGameLobbyBriefingNotVisible("MPGameLobbyBriefingNotVisible",
        reinterpret_cast<void *>(MPGameLobbyBriefingNotVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLBCampaignVisible("LBCampaignVisible", reinterpret_cast<void *>(LBCampaignVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLBCampaignSelectionUpArrowVisible("LBCampaignSelectionUpArrowVisible",
        reinterpret_cast<void *>(UpArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLBCampaignSelectionDownArrowVisible("LBCampaignSelectionDownArrowVisible",
        reinterpret_cast<void *>(LBCampaignSelectionDownArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLBDisplayListPlayerVisible("LBDisplayListPlayerVisible",
        reinterpret_cast<void *>(LBDisplayListPlayerVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLBDisplayListUpArrowVisible("LBDisplayListUpArrowVisible",
        reinterpret_cast<void *>(LBDisplayListUpArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLBDisplayListDownArrowVisible("LBDisplayListDownArrowVisible",
        reinterpret_cast<void *>(LBDisplayListDownArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLBPlayerInfoFeatVisible("LBPlayerInfoFeatVisible",
        reinterpret_cast<void *>(LBPlayerInfoFeatVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLBPlayerInfoFeatUpArrowVisible("LBPlayerInfoFeatUpArrowVisible",
        reinterpret_cast<void *>(UpArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLBPlayerInfoFeatDownArrowVisible("LBPlayerInfoFeatDownArrowVisible",
        reinterpret_cast<void *>(LBPlayerInfoFeatDownArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLBPlayerExists("LBPlayerExists", reinterpret_cast<void *>(LBPlayerExists),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryCheatGoodVisible("CheatGoodVisible", reinterpret_cast<void *>(CheatGoodVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryCheatBadVisible("CheatBadVisible", reinterpret_cast<void *>(CheatBadVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryIsDebug("IsDebug", reinterpret_cast<void *>(IsDebug), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryVisibleFalse("VisibleFalse", reinterpret_cast<void *>(VisibleFalse),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryOptiionalSlotsVisible("OptiionalSlotsVisible",
        reinterpret_cast<void *>(OptiionalSlotsVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLBPlayerExistsNot("LBPlayerExistsNot", reinterpret_cast<void *>(LBPlayerExistsNot),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLBFeatVisible("LBFeatVisible", reinterpret_cast<void *>(LBFeatVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLBListVisible("LBListVisible", reinterpret_cast<void *>(LBListVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLBListNotVisible("LBListNotVisible", reinterpret_cast<void *>(LBListNotVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryReplayMaxReachedMsgVisible("ReplayMaxReachedMsgVisible",
        reinterpret_cast<void *>(ReplayMaxReachedMsgVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryReplaySpaceMaxedVisible("ReplaySpaceMaxedVisible",
        reinterpret_cast<void *>(ReplaySpaceMaxedVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryGameLobbyFriendsVisible("GameLobbyFriendsVisible",
        reinterpret_cast<void *>(GameLobbyFriendsVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryMPCampaignVisible("MPCampaignVisible", reinterpret_cast<void *>(MPCampaignVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryMPCampaignSelectorVisible("MPCampaignSelectorVisible",
        reinterpret_cast<void *>(MPCampaignSelectorVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryXboxFactionVisible("XboxFactionVisible", reinterpret_cast<void *>(MPFactionVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFactionSelectorVisible("FactionSelectorVisible",
        reinterpret_cast<void *>(MPFactionSelectorVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySlotVisible("SlotVisible", reinterpret_cast<void *>(SlotVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySlotCheckVisible("SlotCheckVisible", reinterpret_cast<void *>(SlotCheckVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySlotDisableVisible("SlotDisableVisible", reinterpret_cast<void *>(SlotDisableVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryPlayerVisible("PlayerVisible", reinterpret_cast<void *>(PlayerVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryPlayerSlotVisible("PlayerSlotVisible", reinterpret_cast<void *>(PlayerSlotVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryPlayerReadyVisible("PlayerReadyVisible", reinterpret_cast<void *>(PlayerReadyVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryBeginLiveGameVisible("BeginLiveGameVisible",
        reinterpret_cast<void *>(BeginLiveGameVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryPlayerSessionInfoVisible("PlayerSessionInfoVisible",
        reinterpret_cast<void *>(PlayerSessionInfoVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySessionInfoHostVisible("SessionInfoHostVisible",
        reinterpret_cast<void *>(SessionInfoHostVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySessionInfoClientVisible("SessionInfoClientVisible",
        reinterpret_cast<void *>(SessionInfoClientVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryReadyButtonVisible("ReadyButtonVisible", reinterpret_cast<void *>(ReadyButtonVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryOptimatchVisible("OptimatchVisible", reinterpret_cast<void *>(OptimatchVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryOptimatchUpArrowVisible("OptimatchUpArrowVisible",
        reinterpret_cast<void *>(OptimatchUpArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryOptimatchDownArrowVisible("OptimatchDownArrowVisible",
        reinterpret_cast<void *>(OptimatchDownArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryWaitClientMsgVisible("WaitClientMsgVisible",
        reinterpret_cast<void *>(WaitClientMsgVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryWaitHostMsgVisible("WaitHostMsgVisible", reinterpret_cast<void *>(WaitHostMsgVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySlotsRequiredMsgVisible("SlotsRequiredMsgVisible",
        reinterpret_cast<void *>(SlotsRequiredMsgVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryMPFriendsVisible("MPFriendsVisible", reinterpret_cast<void *>(MPFriendsVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryMPRecentPlayersVisible("MPRecentPlayersVisible",
        reinterpret_cast<void *>(MPRecentPlayersVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryMPSignOutVisible("MPSignOutVisible", reinterpret_cast<void *>(MPSignOutVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryQuitVisible("QuitVisible", reinterpret_cast<void *>(QuitVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryHasRecentPlayers("HasRecentPlayers", reinterpret_cast<void *>(HasRecentPlayers),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryNoRecentPlayers("NoRecentPlayers", reinterpret_cast<void *>(NoRecentPlayers),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRecentPlayerVisible("RecentPlayerVisible",
        reinterpret_cast<void *>(RecentPlayerVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRPScrollVisible("RPScrollVisible", reinterpret_cast<void *>(RPScrollVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRPVoiceMuteVisible("RPVoiceMuteVisible", reinterpret_cast<void *>(RPVoiceMuteVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRPVoiceUnMuteVisible("RPVoiceUnMuteVisible",
        reinterpret_cast<void *>(RPVoiceUnMuteVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRPFriendInviteVisible("RPFriendInviteVisible",
        reinterpret_cast<void *>(RPFriendInviteVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRPFriendWithdrawInviteVisible("RPFriendWithdrawInviteVisible",
        reinterpret_cast<void *>(RPFriendWithdrawInviteVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryHasFriends("HasFriends", reinterpret_cast<void *>(HasFriends), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryNoFriends("NoFriends", reinterpret_cast<void *>(NoFriends), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendsVisible("FriendsVisible", reinterpret_cast<void *>(FriendButtonVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendVisible("FriendVisible", reinterpret_cast<void *>(FriendVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendScrollVisible("FriendScrollVisible",
        reinterpret_cast<void *>(FriendScrollVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendOnlineIconVisible("FriendOnlineIconVisible",
        reinterpret_cast<void *>(FriendOnlineIconVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendRequestSentIconVisible("FriendRequestSentIconVisible",
        reinterpret_cast<void *>(FriendRequestSentIconVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendRequestReceivedIconVisible("FriendRequestReceivedIconVisible",
        reinterpret_cast<void *>(FriendRequestReceivedIconVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendGameInviteSentVisible("FriendGameInviteSentVisible",
        reinterpret_cast<void *>(FriendGameInviteSentIconVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendGameInviteReceivedVisible("FriendGameInviteReceivedVisible",
        reinterpret_cast<void *>(FriendGameInviteReceivedIconVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendVoiceOnIconVisible("FriendVoiceOnIconVisible",
        reinterpret_cast<void *>(FriendVoiceOnIconVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendVoiceOffIconVisible("FriendVoiceOffIconVisible",
        reinterpret_cast<void *>(FriendVoiceOffIconVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendThruSpeakersIconVisible("FriendThruSpeakersIconVisible",
        reinterpret_cast<void *>(FriendVoiceThruSpeakersIconVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendsActionWithdrawRequestVisible("FriendsActionWithdrawRequestVisible",
        reinterpret_cast<void *>(FriendsActionWithdrawRequestVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendsActionAcceptRequestVisible("FriendsActionAcceptRequestVisible",
        reinterpret_cast<void *>(FriendsActionAcceptRequestVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendsActionDeclineRequestVisible("FriendsActionDeclineRequestVisible",
        reinterpret_cast<void *>(FriendsActionDeclineRequestVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendsActionBlockRequestVisible("FriendsActionBlockRequestVisible",
        reinterpret_cast<void *>(FriendsActionBlockRequestVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendsActionRemoveVisible("FriendsActionRemoveVisible",
        reinterpret_cast<void *>(FriendsActionRemoveVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendsActionJoinVisible("FriendsActionJoinVisible",
        reinterpret_cast<void *>(FriendsActionJoinVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendsActionAcceptGameInviteVisible("FriendsActionAcceptGameInviteVisible",
        reinterpret_cast<void *>(FriendsActionAcceptGameInviteVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendsActionDeclineGameInviteVisible("FriendsActionDeclineGameInviteVisible",
        reinterpret_cast<void *>(FriendsActionDeclineGameInviteVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendsActionWithdrawGameInviteVisible("FriendsActionWithdrawGameInviteVisible",
        reinterpret_cast<void *>(FriendsActionWithdrawGameInviteVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendsActionSendGameInviteVisible("FriendsActionSendGameInviteVisible",
        reinterpret_cast<void *>(FriendsActionSendGameInviteVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendsActionHasMessage("FriendsActionHasMessage",
        reinterpret_cast<void *>(FriendsActionHasMessage), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryAppearOfflineVisible("AppearOfflineVisible",
        reinterpret_cast<void *>(AppearOfflineVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryUseSpeakersVisible("UseSpeakersVisible", reinterpret_cast<void *>(UseSpeakersVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryPlayerSpeakingVisible("PlayerSpeakingVisible",
        reinterpret_cast<void *>(PlayerSpeakingVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryMuteUnMuteVisible("MuteUnMuteVisible", reinterpret_cast<void *>(MuteUnMuteVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRPOnlineIconVisible("RPOnlineIconVisible",
        reinterpret_cast<void *>(RPOnlineIconVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRPRequestSentIconVisible("RPRequestSentIconVisible",
        reinterpret_cast<void *>(RPRequestSentIconVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRPRequestReceivedIconVisible("RPRequestReceivedIconVisible",
        reinterpret_cast<void *>(RPRequestReceivedIconVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRPGameInviteSentVisible("RPGameInviteSentVisible",
        reinterpret_cast<void *>(RPGameInviteSentVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRPGameInviteReceivedIconVisible("RPGameInviteReceivedIconVisible",
        reinterpret_cast<void *>(RPGameInviteReceivedIconVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRPVoiceOnIconVisible("RPVoiceOnIconVisible",
        reinterpret_cast<void *>(RPVoiceOnIconVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRPVoiceOffIconVisible("RPVoiceOffIconVisible",
        reinterpret_cast<void *>(RPVoiceOffIconVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRPThruSpeakersIconVisible("RPThruSpeakersIconVisible",
        reinterpret_cast<void *>(RPThruSpeakersIconVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRecentPlayerSpeakingVisible("RecentPlayerSpeakingVisible",
        reinterpret_cast<void *>(RecentPlayerSpeakingVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendSpeakingVisible("FriendSpeakingVisible",
        reinterpret_cast<void *>(FriendSpeakingVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryBatteDrillsOptionVisible("BatteDrillsOptionVisible",
        reinterpret_cast<void *>(BatteDrillsOptionVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryPriorityVisible("PriorityVisible", reinterpret_cast<void *>(PriorityVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryMPLobbyReadyVisible("MPLobbyReadyVisible",
        reinterpret_cast<void *>(MPLobbyReadyVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryDefaultProfileVisible("DefaultProfileVisible",
        reinterpret_cast<void *>(DefaultProfileVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryNotDefaultProfileVisible("NotDefaultProfileVisible",
        reinterpret_cast<void *>(NotDefaultProfileVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryHasBonusVisible("HasBonusVisible", reinterpret_cast<void *>(HasBonusVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryGoreOptionVisible("GoreOptionVisible", reinterpret_cast<void *>(GoreOptionVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryProfanityOptionVisible("ProfanityOptionVisible",
        reinterpret_cast<void *>(ProfanityOptionVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryGameAbortVisible("GameAbortVisible", reinterpret_cast<void *>(GameAbortVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryGameEndVisible("GameEndVisible", reinterpret_cast<void *>(GameEndVisible),
        eRegVisibleFunction);

// The row of a menu the control belongs to; -1: none
static int ParentIndex(CUIControl *control) {
    CUIControl *list = control->_pParent->_pParent;
    return list ? list->GetIndexOfChild(control->_pParent) : -1;
}

static int SelectedIndex(CUIControl *list) {
    return static_cast<CUIMenuItemList *>(list)->GetSelectedItemIndex();
}

// A line of a list of which size + 1 fit on the screen
static bool ListLineVisible(CUIControl *line, unsigned int count, unsigned int size) {
    const unsigned int index = line->GetIndex();
    return index < count && ListItemVisible(index, SelectedIndex(line->_pParent), size);
}

// The menu of a scroll arrow
static CUIMenu *ArrowMenu(CUIControl *arrow) {
    for (int i = 0; arrow && i < 4; i++)
        arrow = arrow->_pParent;
    return static_cast<CUIMenu *>(arrow);
}

static bool ListDownArrowVisible(CUIControl *arrow, int size) {
    CUIMenu *menu = ArrowMenu(arrow);
    CUIMenuItemList *list = menu ? menu->GetMenuItemList() : nullptr;
    return list && DownArrowVisible(list->_ControlList.GetCount() - 1, arrow, size);
}

static CUIMenuItemList *LobbyList(CUIControl *slot) {
    if (!slot->_pParent || !slot->_pParent->_pParent || !slot->_pParent->_pParent->_pParent)
        return nullptr;
    return static_cast<CUIMenu *>(slot->_pParent->_pParent->_pParent)->GetMenuItemList();
}

static const CCampaign &CurrentCampaign() {
    return CCampaignManager::_pCampaignManager->GetCampaign(CSettings::Get()._currentCampaign);
}

static const CamLevel &CurrentLevel() {
    return CurrentCampaign().GetLevel(CSettings::Get()._currentLevel);
}

static bool MyFactionInLevel() {
    const CamLevel &level = CurrentLevel();
    const CRC mine = CUIPlayerManager::Get().GetLocalPlayer()._factionName;
    return std::any_of(level.factions, level.factions + level.count,
            [&](const CamFaction &faction) { return faction.name == mine; });
}

static const CLBPlayer &SelectedLeader() {
    const CUILeaderBoardManager &board = CUILeaderBoardManager::Get();
    return board.GetPlayer(board._bIsInGameLobby ? 0 : board._selectedPlayerIndex - board._pivot);
}

static CNetStateXbox &State() {
    return static_cast<CNetStateXbox &>(CNetState::Get());
}

static bool InNetGame() {
    const MULTIPLAYER_GAME_STATE state = CNetManager::Get()._state;
    return state == MULTIPLAYER_GAME_STATE_NET_TIME_SYNC || state == MULTIPLAYER_GAME_STATE_IN_GAME ||
            state == MULTIPLAYER_GAME_STATE_IN_LOBBY;
}

// Sent, but neither accepted nor rejected yet
static bool InvitePending(uint32_t friendIndex) {
    return State().IsInviteSentToFriend(friendIndex) && !State().IsInviteRejected(friendIndex) &&
            !State().IsInviteAccepted(friendIndex);
}

static uint32_t SelectedFriend() {
    return CNetService::Get().GetFriendIndex(globals._selectedFriendUserID);
}

static const CUIRecentPlayer &CurrentRecentPlayer() {
    const CUIRecentPlayerManager &recent = CUIRecentPlayerManager::Get();
    return recent._players[recent._currentIndex];
}

static const CUIRecentPlayer *ParentRecentPlayer(CUIControl *control) {
    const CUIRecentPlayerManager &recent = CUIRecentPlayerManager::Get();
    const int index = control ? ParentIndex(control) : recent._playerCount;
    return index >= 0 && index < recent._playerCount ? &recent._players[index] : nullptr;
}

static const CUIPlayer &ParentPlayer(CUIControl *control) {
    const CUIPlayerManager &players = CUIPlayerManager::Get();
    const unsigned int index = ParentIndex(control);
    return players._players[index < players._playerCount ? index : 0];
}

// 1: the first text of the control has something in it, 0: it is an empty list line, -1: there is no text
static int TextFilled(CUIControl *control) {
    if (!control)
        return -1;
    for (int i = 0; i < control->_ControlList.GetCount(); i++) {
        CUIControl *child = control->GetChild(i);
        if (child->_type != 6)
            continue;
        ZeroWideStrT<1024> text;
        static_cast<CUIVariableTextControl *>(child)->SetDataStringFromData(text);
        return str::Compare(text.GetString(), u" ---- ") != 0;
    }
    return -1;
}

bool VisibleFalse(unsigned int dt, CUIControl *pControl) {
    return false;
}

bool IsDemo(unsigned int dt, CUIControl *pControl) {
    return false;
}

bool IsClient(unsigned int dt, CUIControl *pControl) {
    return !InNetGame() || !CNetManager::Get()._isHost;
}

bool IsHost(unsigned int dt, CUIControl *pControl) {
    return !IsClient(dt, pControl);
}

bool IsDebug(unsigned int dt, CUIControl *pControl) {
    return false;
}

bool CacheLoadingVisible(unsigned int dt, CUIControl *pControl) {
    return CNetState::Get()._Flow->_State == NETSTATE_XBCACHING;
}

bool IsXboxLiveGame(unsigned int dt, CUIControl *pControl) {
    return !CNetState::Get()._bLAN;
}

bool VersusVisible(unsigned int dt, CUIControl *pControl) {
    return CurrentCampaign()._bMultiplayer;
}

bool CoopVisible(unsigned int dt, CUIControl *pControl) {
    return !VersusVisible(dt, pControl);
}

bool StartButtonVisible(unsigned int dt, CUIControl *pControl) {
    static unsigned int currentDT;
    static bool on;
    if (currentDT > 800) {
        currentDT = 0;
        on = !on;
    }
    currentDT += dt;
    return CNetState::Get()._Flow->_State != NETSTATE_XBCACHING && on;
}

bool ProfileVisible(unsigned int dt, CUIControl *pControl) {
    return ListLineVisible(pControl, CProfileManager::Get()._profileCount + 1, 7);
}

bool ProfileScrollVisible(unsigned int dt, CUIControl *pControl) {
    return CProfileManager::Get()._profileCount > 7;
}

bool UpArrowVisible(unsigned int dt, CUIControl *pControl) {
    CUIMenu *menu = ArrowMenu(pControl);
    if (!menu || !menu->GetChild(1)->_ControlList.GetCount())
        return false;
    CUIMenuItemList *list = menu->GetMenuItemList();
    return list && list->GetFirstVisibleIndex() != 0;
}

bool DownArrowVisible(uint32_t maxCount, CUIControl *pControl, uint32_t maxVisible) {
    CUIMenu *menu = ArrowMenu(pControl);
    CUIMenuItemList *list = menu ? menu->GetMenuItemList() : nullptr;
    if (!list)
        return false;
    const int first = list->GetFirstVisibleIndex();
    return first >= 0 && first + maxVisible < maxCount;
}

bool ProfileDownArrowVisible(unsigned int dt, CUIControl *pControl) {
    return DownArrowVisible(CProfileManager::Get()._profileCount, pControl, 7);
}

bool ProfileMaxReachedMsgVisible(unsigned int dt, CUIControl *pControl) {
    return CProfileManager::Get()._profileCount > 16;
}

bool ProfileSpaceMaxedVisible(unsigned int dt, CUIControl *pControl) {
    return CProfileManager::Get()._profileCount <= 16;
}

bool LevelVisible(unsigned int dt, CUIControl *pControl) {
    return ListLineVisible(pControl, pControl->_pParent->_ControlList.GetCount(), 7);
}

bool LevelDownArrowVisible(unsigned int dt, CUIControl *pControl) {
    return ListDownArrowVisible(pControl, 7);
}

bool CampaignVisible(unsigned int dt, CUIControl *pControl) {
    return ListLineVisible(pControl, pControl->_pParent->_ControlList.GetCount(), 7);
}

bool CampaignDownArrowVisible(unsigned int dt, CUIControl *pControl) {
    return DownArrowVisible(CCampaignManager::_pCampaignManager->GetSinglePlayerCampaignCount(), pControl, 7);
}

bool ReplayVisible(unsigned int dt, CUIControl *pControl) {
    return ListLineVisible(pControl, CProfileManager::Get()._currentProfile._ReplayCount, 7);
}

bool ReplayDownArrowVisible(unsigned int dt, CUIControl *pControl) {
    return DownArrowVisible(CProfileManager::Get()._currentProfile._ReplayCount - 1, pControl, 7);
}

bool ResumeButtonVisible(unsigned int dt, CUIControl *pControl) {
    return globals._hasSave && !globals._bSaveOverwrite;
}

bool PlayButtonVisible(unsigned int dt, CUIControl *pControl) {
    return !ResumeButtonVisible(dt, pControl);
}

bool BattleDrillsDownArrowVisible(unsigned int dt, CUIControl *pControl) {
    return DownArrowVisible(g_battledrillsManager._count - 1, pControl, 7);
}

bool BattleDrillVisible(unsigned int dt, CUIControl *pControl) {
    return ListLineVisible(pControl, g_battledrillsManager._count, 7);
}

bool BonusMoviesDownArrowVisible(unsigned int dt, CUIControl *pControl) {
    return DownArrowVisible(CBonusManager::Get().GetNumUnlockedBonuses(), pControl, 7);
}

bool BonusMovieVisible(unsigned int dt, CUIControl *pControl) {
    return ListLineVisible(pControl, CBonusManager::Get().GetNumUnlockedBonuses(), 7);
}

bool SpawnMapCallInVisible(unsigned int dt, CUIControl *pControl) {
    return true;
}

bool RadarMapReinforcementVisible(unsigned int dt, CUIControl *pControl) {
    if (g_HUDRadar->_Mode != HUD_RADAR_MODE_TEAM_SWITCH)
        return false;
    const CFaction *faction = CFactionManager::Get().GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
    return !faction || !faction->_bUseSquadInterface;
}

bool HasReports(unsigned int dt, CUIControl *pControl) {
    return CReportingManager::_View->_visibleReports != 0;
}

bool HasNoReports(unsigned int dt, CUIControl *pControl) {
    return CReportingManager::_View->_visibleReports == 0;
}

bool HasObjectives(unsigned int dt, CUIControl *pControl) {
    return CObjectiveManager::Get().GetVisibleButtonCount() != 0;
}

bool HasNoObjectives(unsigned int dt, CUIControl *pControl) {
    return CObjectiveManager::Get().GetVisibleButtonCount() == 0;
}

bool ReplayListVisible(unsigned int dt, CUIControl *pControl) {
    return CProfileManager::Get()._currentProfile._ReplayCount > 0;
}

bool ReplayListNotVisible(unsigned int dt, CUIControl *pControl) {
    return CProfileManager::Get()._currentProfile._ReplayCount < 1;
}

bool PlayMenuHeadingVisible(unsigned int dt, CUIControl *pControl) {
    return pControl && pControl->_pParent &&
            static_cast<CUIMenu *>(pControl->_pParent->_pParent)->GetSelectedControlIndex() != 0;
}

bool LevelNameVisible(unsigned int dt, CUIControl *pControl) {
    return !pControl || !pControl->_pParent ||
            static_cast<CUIMenu *>(pControl->_pParent->_pParent)->GetSelectedControlIndex() == 0;
}

bool SelectedSliderVisible(unsigned int dt, CUIControl *pControl) {
    if (!pControl || !pControl->_pParent || !pControl->_pParent->_pParent || !pControl->_pParent->_pParent->_pParent)
        return false;
    CUIControl *item = pControl->_pParent->_pParent->_pParent;
    return item->_pParent && SelectedIndex(item->_pParent) == item->GetIndex();
}

bool UnSelectedSliderVisible(unsigned int dt, CUIControl *pControl) {
    return !SelectedSliderVisible(dt, pControl);
}

bool CheckBoxSelectedVisible(unsigned int dt, CUIControl *pControl) {
    if (!pControl || !pControl->_pParent || !pControl->_pParent->_pParent)
        return false;
    CUIControl *item = pControl->_pParent->_pParent;
    return item->_pParent && SelectedIndex(item->_pParent) == item->GetIndex();
}

bool CheckBoxUnSelectedVisible(unsigned int dt, CUIControl *pControl) {
    return !CheckBoxSelectedVisible(dt, pControl);
}

bool SubTitleVisible(unsigned int dt, CUIControl *pControl) {
    return CUIVideoSettings::Get()._videoOptions._bSubtitles;
}

bool GoreVisible(unsigned int dt, CUIControl *pControl) {
    return CUIVideoSettings::Get().GetGore();
}

bool ProfanityVisible(unsigned int dt, CUIControl *pControl) {
    return CUIAudioSettings::Get().GetProfanity();
}

bool VibrateVisible(unsigned int dt, CUIControl *pControl) {
    return CUIControllerSettings::Get()._controllerOptions._bRumble;
}

bool ToggleABVisible(unsigned int dt, CUIControl *pControl) {
    return CUIControllerSettings::Get()._controllerOptions._bToggleAB;
}

bool CTSVisible(unsigned int dt, CUIControl *pControl) {
    return !CUIControllerSettings::Get()._controllerOptions._bToggleAB;
}

bool ScoreOverViewVisible(unsigned int dt, CUIControl *pControl) {
    return ListLineVisible(pControl, pControl->_pParent->_ControlList.GetCount(), 6);
}

bool ScoreOverViewDownVisible(unsigned int dt, CUIControl *pControl) {
    return ListDownArrowVisible(pControl, 6);
}

bool ScoreMedalVisible(unsigned int dt, CUIControl *pControl) {
    return ListLineVisible(pControl, pControl->_pParent->_ControlList.GetCount(), 3);
}

bool RibbonVisible(unsigned int dt, CUIControl *pControl) {
    if (!pControl || InNetGame())
        return false;
    const int count = CNetState::Get()._Flow->_State == NETSTATE_MEDALS
            ? static_cast<int>(CProfileManager::Get()._campaignScore._ribbonCount)
            : CScoreManager::Get().GetRibbonCount();
    return pControl->GetIndex() < count;
}

// The menu data has the entries of the PC version beside the console's: quit in the main menu (the battle drills are in
// the bonus material there too), online and LAN
bool PCVisible(unsigned int dt, CUIControl *pControl) {
    return true;
}

bool XboxVisible(unsigned int dt, CUIControl *pControl) {
    return false;
}

bool MPLevelDownArrowVisible(unsigned int dt, CUIControl *pControl) {
    return ListDownArrowVisible(pControl, 7);
}

bool MatchSettingsDisabled(unsigned int dt, CUIControl *pControl) {
    return !CNetManager::Get()._isHost && CNetState::Get()._Flow->_State != NETSTATE_CREATEMATCHSETTINGS;
}

bool SpectatorCheckVisible(unsigned int dt, CUIControl *pControl) {
    return CUIGameSettings::Get()._gameSettings._allowSpectators;
}

bool ManualSlotSelectionVisible(unsigned int dt, CUIControl *pControl) {
    return false;
}

bool ManualSlotSelectionCheckVisible(unsigned int dt, CUIControl *pControl) {
    return CUIGameSettings::Get()._gameSettings._allowManualSlotSelection;
}

bool RecycleGameCheckVisible(unsigned int dt, CUIControl *pControl) {
    return CUIGameSettings::Get()._gameSettings._automaticallyRecycle;
}

bool MatchPrivateCheckVisible(unsigned int dt, CUIControl *pControl) {
    return CUIGameSettings::Get().GetPrivateFlag();
}

bool LobbyFactionVisible(unsigned int dt, CUIControl *pControl) {
    return true;
}

bool LobbySpectatorFactionVisible(unsigned int dt, CUIControl *pControl) {
    if (!CNetManager::Get()._game._bAllowSpectators)
        return false;
    const int factions = CurrentLevel().count;
    const int spectators = 8 - std::max(factions, CUIPlayerManager::Get().GetPlayerWithFactions());
    return spectators >= 0 && pControl->GetIndex() - factions < spectators;
}

bool LobbySlotVisible(unsigned int dt, CUIControl *pControl) {
    const int slot = pControl->GetIndex() - 1;
    const CamLevel &level = CurrentLevel();
    CUIMenuItemList *list = LobbyList(pControl);
    if (!list)
        return false;
    const int selected = list->GetSelectedItemIndex();
    if (selected < level.count)
        return slot < level.factions[selected].count;
    if (selected != static_cast<int>(list->_ControlList.GetCount()) - 1)
        return slot == 0;
    const CRC faction = CUIPlayerManager::Get().GetLocalPlayer()._factionName;
    if (faction.crc == 0xffffffff || faction == SPECTATOR_FACTION)
        return false;
    return slot < level.GetFaction(faction).count;
}

bool SlotLobbySlotVisible(unsigned int dt, CUIControl *pControl) {
    const int slot = pControl->GetIndex() - 1;
    CUIMenuItemList *list = LobbyList(pControl);
    const CRC faction = CUIPlayerManager::Get().GetLocalPlayer()._factionName;
    if (!list || faction == SPECTATOR_FACTION)
        return false;
    return list->GetSelectedItemIndex() != static_cast<int>(list->_ControlList.GetCount()) &&
            slot < CurrentLevel().GetFaction(faction).count;
}

bool OptiionalSlotsVisible(unsigned int dt, CUIControl *pControl) {
    return CUIPlayerManager::Get()._bShowOptionalSlots;
}

bool LobbyPlayerVisible(unsigned int dt, CUIControl *pControl) {
    return PlayerVisible(dt, pControl);
}

bool LobbySettingComboVisible(unsigned int dt, CUIControl *pControl) {
    if (!pControl)
        return false;
    const bool *value = CUIDataRegistry::Get().GetBool(CRC(pControl->_dataID));
    return value && *value;
}

bool LobbyBriefingLineVisible(unsigned int dt, CUIControl *pControl) {
    const unsigned int count = pControl->_pParent->_ControlList.GetCount();
    const unsigned int selected = SelectedIndex(pControl->_pParent);
    const unsigned int index = pControl->GetIndex();
    return index < count && ListItemVisible(index, selected == count ? 0 : selected, 7);
}

bool MPGameLobbyBriefingUpArrowVisible(unsigned int dt, CUIControl *pControl) {
    return UpArrowVisible(dt, pControl);
}

bool MPGameLobbyBriefingDownArrowVisible(unsigned int dt, CUIControl *pControl) {
    return DownArrowVisible(ArrowMenu(pControl)->GetChild(1)->_ControlList.GetCount() - 1, pControl, 7);
}

bool MPGameLobbyBriefingVisible(unsigned int dt, CUIControl *pControl) {
    const CRC faction = CurrentCampaign()._bMultiplayer ? CUIPlayerManager::Get().GetLocalPlayer()._factionName
                                                           : CurrentLevel().GetSinglePlayerFaction().name;
    return faction != FACTION_CLEAR && faction != SPECTATOR_FACTION;
}

bool MPGameLobbyBriefingNotVisible(unsigned int dt, CUIControl *pControl) {
    return !MPGameLobbyBriefingVisible(dt, pControl);
}

bool LBCampaignVisible(unsigned int dt, CUIControl *pControl) {
    return ListLineVisible(pControl, pControl->_pParent->_ControlList.GetCount(), 7);
}

bool LBCampaignSelectionDownArrowVisible(unsigned int dt, CUIControl *pControl) {
    return DownArrowVisible(CCampaignManager::_pCampaignManager->_campaignCount, pControl, 7);
}

bool LBDisplayListPlayerVisible(unsigned int dt, CUIControl *pControl) {
    return ListLineVisible(pControl, CUILeaderBoardManager::Get()._playerCount, 7);
}

bool LBDisplayListUpArrowVisible(unsigned int dt, CUIControl *pControl) {
    return UpArrowVisible(dt, pControl) || CUILeaderBoardManager::Get()._pivot != 0;
}

bool LBDisplayListDownArrowVisible(unsigned int dt, CUIControl *pControl) {
    const CUILeaderBoardManager &board = CUILeaderBoardManager::Get();
    // The original took 1 from 0 with an empty list.
    return board._playerCount && (DownArrowVisible(board._playerCount - 1, pControl, 7) || !board.IsLastItem());
}

bool LBPlayerInfoFeatVisible(unsigned int dt, CUIControl *pControl) {
    return ListLineVisible(pControl, SelectedLeader()._featCount, 4);
}

bool LBPlayerInfoFeatDownArrowVisible(unsigned int dt, CUIControl *pControl) {
    return DownArrowVisible(SelectedLeader()._featCount, pControl, 4);
}

bool LBPlayerExists(unsigned int dt, CUIControl *pControl) {
    return CUILeaderBoardManager::Get()._playerCount != 0;
}

bool LBPlayerExistsNot(unsigned int dt, CUIControl *pControl) {
    return CUILeaderBoardManager::Get()._playerCount == 0;
}

bool LBFeatVisible(unsigned int dt, CUIControl *pControl) {
    return ListLineVisible(pControl, pControl->_pParent->_ControlList.GetCount(), 4);
}

bool LBListVisible(unsigned int dt, CUIControl *pControl) {
    return CUILeaderBoardManager::Get()._playerCount != 0;
}

bool LBListNotVisible(unsigned int dt, CUIControl *pControl) {
    return CUILeaderBoardManager::Get()._playerCount == 0;
}

bool ReplayMaxReachedMsgVisible(unsigned int dt, CUIControl *pControl) {
    return CProfileManager::Get()._currentProfile._ReplayCount > 7;
}

bool ReplaySpaceMaxedVisible(unsigned int dt, CUIControl *pControl) {
    return CProfileManager::Get()._currentProfile._ReplayCount < 8;
}

bool VerticalUnicodeVisible(unsigned int dt, CUIControl *pControl) {
    return TextFilled(pControl) > 0;
}

bool HorizontalUnicodeVisible(unsigned int dt, CUIControl *pControl) {
    const int filled = TextFilled(pControl);
    return filled > 0 && pControl->_bSelected;
}

bool SelectorItemVisible(unsigned int myindex, unsigned int selectedindex) {
    return myindex == selectedindex;
}

bool ListItemVisible(unsigned int myindex, unsigned int selectedindex, const unsigned int max_items) {
    if (selectedindex > max_items)
        return myindex <= selectedindex && myindex >= selectedindex - max_items;
    return myindex <= selectedindex || myindex <= max_items;
}

bool MPCampaignVisible(unsigned int dt, CUIControl *pControl) {
    const int index = pControl->GetIndex();
    return index >= 0 && index < CCampaignManager::_pCampaignManager->GetMultiplayerCampaignCount() &&
            index == SelectedIndex(pControl->_pParent);
}

bool MPCampaignSelectorVisible(unsigned int dt, CUIControl *pControl) {
    return CCampaignManager::_pCampaignManager->GetMultiplayerCampaignCount() > 1;
}

bool MPFactionVisible(unsigned int dt, CUIControl *pControl) {
    const int index = pControl->GetIndex();
    return index >= 0 && index < CurrentLevel().count && index == SelectedIndex(pControl->_pParent);
}

bool MPFactionSelectorVisible(unsigned int dt, CUIControl *pControl) {
    return CurrentLevel().count > 1;
}

bool SlotCheckVisible(unsigned int dt, CUIControl *pControl) {
    return pControl && MyFactionInLevel() &&
            CUIPlayerManager::Get().IsSlotSelected(static_cast<unsigned char>(ParentIndex(pControl)));
}

bool SlotDisableVisible(unsigned int dt, CUIControl *pControl) {
    if (!pControl || !pControl->_pParent || !pControl->_pParent->_pParent || !MyFactionInLevel())
        return true;
    return CUIPlayerManager::Get().IsSlotTaken(static_cast<unsigned char>(ParentIndex(pControl)));
}

bool SlotVisible(unsigned int dt, CUIControl *pControl) {
    return VerticalUnicodeVisible(dt, pControl);
}

bool PlayerVisible(unsigned int dt, CUIControl *pControl) {
    return static_cast<unsigned int>(pControl->GetIndex()) < CUIPlayerManager::Get()._playerCount;
}

bool PlayerSlotVisible(unsigned int dt, CUIControl *pControl) {
    const int slots = ParentPlayer(pControl)._slotCount;
    return slots && pControl->GetIndex() - 1 < slots;
}

bool PlayerReadyVisible(unsigned int dt, CUIControl *pControl) {
    return ParentPlayer(pControl)._bIsReady;
}

bool PlayerSessionInfoVisible(unsigned int dt, CUIControl *pControl) {
    const int count = CUIPlayerManager::Get()._playerCount;
    return count && pControl->_pParent->GetIndexOfChild(pControl) < count;
}

bool SessionInfoHostVisible(unsigned int dt, CUIControl *pControl) {
    return CNetManager::Get()._isHost;
}

bool SessionInfoClientVisible(unsigned int dt, CUIControl *pControl) {
    return !CNetManager::Get()._isHost;
}

bool ReadyButtonVisible(unsigned int dt, CUIControl *pControl) {
    return CUIPlayerManager::Get().GetLocalPlayer()._slotCount > 0;
}

bool OptimatchVisible(unsigned int dt, CUIControl *pControl) {
    return ListLineVisible(pControl, pControl->_pParent->_ControlList.GetCount(), 7);
}

bool OptimatchUpArrowVisible(unsigned int dt, CUIControl *pControl) {
    const int *data = static_cast<const int *>(CNetState::Get()._Flow->_pData);
    return data && data[1] && UpArrowVisible(dt, pControl);
}

bool OptimatchDownArrowVisible(unsigned int dt, CUIControl *pControl) {
    const int *data = static_cast<const int *>(CNetState::Get()._Flow->_pData);
    return data && DownArrowVisible(data[1] - 1, pControl, 7);
}

bool BeginLiveGameVisible(unsigned int dt, CUIControl *pControl) {
    return pControl && CNetManager::Get()._isHost && CNetManager::Get()._game.IsEveryoneReady() &&
            CUIPlayerManager::Get().IsSelectionComplete();
}

bool WaitClientMsgVisible(unsigned int dt, CUIControl *pControl) {
    return pControl && !CNetManager::Get()._isHost && !BeginLiveGameVisible(dt, pControl);
}

bool WaitHostMsgVisible(unsigned int dt, CUIControl *pControl) {
    return pControl && CNetManager::Get()._isHost && !BeginLiveGameVisible(dt, pControl);
}

bool SlotsRequiredMsgVisible(unsigned int dt, CUIControl *pControl) {
    return pControl && CNetManager::Get()._isHost && CNetManager::Get()._game.IsEveryoneReady() &&
            !CUIPlayerManager::Get().IsSelectionComplete();
}

bool GameLobbyFriendsVisible(unsigned int dt, CUIControl *pControl) {
    return InNetGame() && !CNetState::Get()._bLAN;
}

bool MPFriendsVisible(unsigned int dt, CUIControl *pControl) {
    return true;
}

bool MPRecentPlayersVisible(unsigned int dt, CUIControl *pControl) {
    return true;
}

bool MPSignOutVisible(unsigned int dt, CUIControl *pControl) {
    return true;
}

bool QuitVisible(unsigned int dt, CUIControl *pControl) {
    return false;
}

bool HasRecentPlayers(unsigned int dt, CUIControl *pControl) {
    return CNetService::Get().IsLoggedIn() && CUIRecentPlayerManager::Get()._playerCount > 0;
}

bool NoRecentPlayers(unsigned int dt, CUIControl *pControl) {
    return !HasRecentPlayers(dt, pControl);
}

bool RecentPlayerVisible(unsigned int dt, CUIControl *pControl) {
    return ListLineVisible(pControl, CUIRecentPlayerManager::Get()._playerCount, 7);
}

bool RPScrollVisible(unsigned int dt, CUIControl *pControl) {
    return CUIRecentPlayerManager::Get()._playerCount > 7;
}

bool RPFriendInviteVisible(unsigned int dt, CUIControl *pControl) {
    return pControl && !CNetService::Get().IsAlreadyFriend(CurrentRecentPlayer().GetUserID());
}

bool RPFriendWithdrawInviteVisible(unsigned int dt, CUIControl *pControl) {
    return pControl && CNetState::Get().IsRequestSentToFriend(CurrentRecentPlayer().GetUserID());
}

bool RPVoiceMuteVisible(unsigned int dt, CUIControl *pControl) {
    return pControl && !CNetState::Get().IsMuted(CurrentRecentPlayer().GetUserID());
}

bool RPVoiceUnMuteVisible(unsigned int dt, CUIControl *pControl) {
    return !RPVoiceMuteVisible(dt, pControl);
}

bool DrawForegroundCampaignMenu(unsigned int dt, CUIControl *pControl) {
    static unsigned int currentDT;
    if (s_bHideMenuFirst) {
        currentDT = 0;
        s_bHideMenuFirst = false;
    }
    currentDT += dt;
    return currentDT > 2000;
}

bool CheatGoodVisible(unsigned int dt, CUIControl *pControl) {
    return CCheatCodeManager::Get()._bLastCheatValid;
}

bool CheatBadVisible(unsigned int dt, CUIControl *pControl) {
    return !CCheatCodeManager::Get()._bLastCheatValid;
}

bool HasFriends(unsigned int dt, CUIControl *pControl) {
    return CNetService::Get().IsLoggedIn() && CNetService::Get().GetFriendsCount() != 0;
}

bool NoFriends(unsigned int dt, CUIControl *pControl) {
    return !HasFriends(dt, pControl);
}

bool FriendButtonVisible(unsigned int dt, CUIControl *pControl) {
    return CNetService::Get().IsLoggedIn();
}

bool FriendVisible(unsigned int dt, CUIControl *pControl) {
    return ListLineVisible(pControl, CNetService::Get().GetFriendsCount(), 7);
}

bool FriendScrollVisible(unsigned int dt, CUIControl *pControl) {
    return CNetService::Get().GetFriendsCount() > 7;
}

bool FriendOnlineIconVisible(unsigned int dt, CUIControl *pControl) {
    return CNetService::Get().IsFriendOnline(ParentIndex(pControl));
}

bool FriendRequestSentIconVisible(unsigned int dt, CUIControl *pControl) {
    return State().IsRequestSentToFriend(ParentIndex(pControl));
}

bool FriendRequestReceivedIconVisible(unsigned int dt, CUIControl *pControl) {
    return State().IsRequestReceivedFromFriend(ParentIndex(pControl));
}

bool FriendGameInviteSentIconVisible(unsigned int dt, CUIControl *pControl) {
    return InvitePending(ParentIndex(pControl));
}

bool FriendGameInviteReceivedIconVisible(unsigned int dt, CUIControl *pControl) {
    return State().IsInviteReceivedFromFriend(ParentIndex(pControl));
}

bool FriendVoiceOnIconVisible(unsigned int dt, CUIControl *pControl) {
    return State().IsFriendVoiceEnabled(ParentIndex(pControl));
}

bool FriendVoiceOffIconVisible(unsigned int dt, CUIControl *pControl) {
    const uint32_t index = ParentIndex(pControl);
    return CNetService::Get().IsFriendOnline(index) && CNetState::Get().IsMuted(CNetState::Get().GetFriendUserID(index));
}

bool FriendVoiceThruSpeakersIconVisible(unsigned int dt, CUIControl *pControl) {
    return false;
}

bool FriendsActionWithdrawRequestVisible(unsigned int dt, CUIControl *pControl) {
    return State().IsRequestSentToFriend(SelectedFriend());
}

bool FriendsActionAcceptRequestVisible(unsigned int dt, CUIControl *pControl) {
    return State().IsRequestReceivedFromFriend(SelectedFriend());
}

bool FriendsActionDeclineRequestVisible(unsigned int dt, CUIControl *pControl) {
    return State().IsRequestReceivedFromFriend(SelectedFriend());
}

bool FriendsActionBlockRequestVisible(unsigned int dt, CUIControl *pControl) {
    return State().IsRequestReceivedFromFriend(SelectedFriend());
}

bool FriendsActionRemoveVisible(unsigned int dt, CUIControl *pControl) {
    return !State().IsRequestSentToFriend(SelectedFriend()) && !State().IsRequestReceivedFromFriend(SelectedFriend());
}

bool FriendsActionJoinVisible(unsigned int dt, CUIControl *pControl) {
    const uint32_t index = SelectedFriend();
    return State().IsFriendsGameJoinable(index) && !State().PlayingTogether(index) &&
            !FriendsActionAcceptGameInviteVisible(dt, pControl);
}

bool FriendsActionWithdrawGameInviteVisible(unsigned int dt, CUIControl *pControl) {
    return InvitePending(SelectedFriend());
}

bool FriendsActionSendGameInviteVisible(unsigned int dt, CUIControl *pControl) {
    return CNetState::Get().IsSessionRunning() && CNetState::Get().IsSessionJoinable() &&
            !FriendsActionWithdrawGameInviteVisible(dt, pControl) && !FriendsActionWithdrawRequestVisible(dt, pControl) &&
            !State().PlayingTogether(SelectedFriend());
}

bool FriendsActionAcceptGameInviteVisible(unsigned int dt, CUIControl *pControl) {
    return State().IsInviteReceivedFromFriend(SelectedFriend()) && State().IsFriendsGameJoinable(SelectedFriend());
}

bool FriendsActionHasMessage(unsigned int dt, CUIControl *pControl) {
    return CLiveManager::Get()._Messages.GetMessageIndexFromFriendIndex(SelectedFriend()) != 0xffffffff;
}

bool FriendsActionDeclineGameInviteVisible(unsigned int dt, CUIControl *pControl) {
    return FriendsActionAcceptGameInviteVisible(dt, pControl);
}

bool AppearOfflineVisible(unsigned int dt, CUIControl *pControl) {
    return CNetState::Get()._bAppearOffline;
}

bool UseSpeakersVisible(unsigned int dt, CUIControl *pControl) {
    return CNetState::Get()._bVoiceThroughSpeakers;
}

bool PlayerSpeakingVisible(unsigned int dt, CUIControl *pControl) {
    if (!pControl || !pControl->_pParent)
        return false;
    if (!pControl->_pParent->_pParent)  // the original reads the word before the first player's flag
        return CNetState::Get()._bAppearOffline;
    return CNetState::Get()._bPlayerTalking[ParentIndex(pControl)];
}

bool MuteUnMuteVisible(unsigned int dt, CUIControl *pControl) {
    return true;
}

bool RPOnlineIconVisible(unsigned int dt, CUIControl *pControl) {
    const CUIRecentPlayer *player = ParentRecentPlayer(pControl);
    if (!player)
        return false;
    const int friendIndex = CNetService::Get().GetFriendIndex(player->GetUserID());
    return friendIndex >= 0 && CNetService::Get().IsFriendOnline(friendIndex);
}

bool RPRequestSentIconVisible(unsigned int dt, CUIControl *pControl) {
    const CUIRecentPlayer *player = ParentRecentPlayer(pControl);
    if (!player)
        return false;
    const int friendIndex = CNetService::Get().GetFriendIndex(player->GetUserID());
    return friendIndex >= 0 && State().IsRequestSentToFriend(friendIndex);
}

bool RPRequestReceivedIconVisible(unsigned int dt, CUIControl *pControl) {
    const CUIRecentPlayer *player = ParentRecentPlayer(pControl);
    if (!player)
        return false;
    const int friendIndex = CNetService::Get().GetFriendIndex(player->GetUserID());
    return friendIndex >= 0 && State().IsRequestReceivedFromFriend(friendIndex);
}

bool RPGameInviteSentVisible(unsigned int dt, CUIControl *pControl) {
    const CUIRecentPlayer *player = ParentRecentPlayer(pControl);
    if (!player)
        return false;
    const int friendIndex = CNetService::Get().GetFriendIndex(player->GetUserID());
    return friendIndex >= 0 && InvitePending(friendIndex);
}

bool RPGameInviteReceivedIconVisible(unsigned int dt, CUIControl *pControl) {
    const CUIRecentPlayer *player = ParentRecentPlayer(pControl);
    if (!player)
        return false;
    const int friendIndex = CNetService::Get().GetFriendIndex(player->GetUserID());
    return friendIndex >= 0 && State().IsInviteReceivedFromFriend(friendIndex);
}

bool RPVoiceOnIconVisible(unsigned int dt, CUIControl *pControl) {
    const CUIRecentPlayer *player = ParentRecentPlayer(pControl);
    if (!player)
        return false;
    const CNetUserID id = player->GetUserID();
    if (CNetManager::Get()._game.GetPlayerByUserID(id))
        return CNetState::Get().IsVoiceOn(id);
    const int friendIndex = CNetService::Get().GetFriendIndex(id);
    return friendIndex >= 0 && !CNetState::Get().IsMuted(id) && State().IsFriendVoiceEnabled(friendIndex);
}

bool RPVoiceOffIconVisible(unsigned int dt, CUIControl *pControl) {
    const CUIRecentPlayer *player = ParentRecentPlayer(pControl);
    if (!player)
        return false;
    return CNetState::Get().IsMuted(player->GetUserID());
}

bool RPThruSpeakersIconVisible(unsigned int dt, CUIControl *pControl) {
    const CUIRecentPlayer *player = ParentRecentPlayer(pControl);
    if (!player)
        return false;
    const CNetUserID id = player->GetUserID();
    return CNetState::Get().IsVoiceThroughSpeakers(&id);
}

bool RecentPlayerSpeakingVisible(unsigned int dt, CUIControl *pControl) {
    if (!pControl || !pControl->_pParent)
        return false;
    const CUIRecentPlayer &player = CUIRecentPlayerManager::Get()._players[pControl->_pParent->GetIndex()];
    const CNetPlayer *netPlayer = CNetManager::Get()._game.GetPlayerByUserID(player.GetUserID());
    return netPlayer && CNetState::Get()._bPlayerTalking[netPlayer->_Index];
}

bool FriendSpeakingVisible(unsigned int dt, CUIControl *pControl) {
    return false;
}

bool BatteDrillsOptionVisible(unsigned int dt, CUIControl *pControl) {
    return !globals._szMovieName.CompareCaseInsensitive("none");
}

bool PriorityVisible(unsigned int dt, CUIControl *pControl) {
    return ParentIndex(pControl) < static_cast<int>(CUIGameSettings::Get()._factionPriority._slotCount) - 1 && pControl->_bSelected;
}

bool MPLobbyReadyVisible(unsigned int dt, CUIControl *pControl) {
    const CUIPlayer &player = CUIPlayerManager::Get().GetLocalPlayer();
    return player._bIsSpectator || (player._slotCount > 0 && CUIPlayerManager::Get().HasEverybodyHereSlots());
}

bool DefaultProfileVisible(unsigned int dt, CUIControl *pControl) {
    return !str::CompareNoCase(CProfileManager::Get()._profileToBeDeleted.GetString(), u"Default");
}

bool NotDefaultProfileVisible(unsigned int dt, CUIControl *pControl) {
    return !DefaultProfileVisible(dt, pControl);
}

bool HasBonusVisible(unsigned int dt, CUIControl *pControl) {
    return CBonusManager::Get().GetNumUnlockedBonuses() > 0;
}

bool GoreOptionVisible(unsigned int dt, CUIControl *pControl) {
    return g_pShellHandler._bShellRunning && g_defaultGore;
}

bool ProfanityOptionVisible(unsigned int dt, CUIControl *pControl) {
    return LocationCurrLanguage() == LANGUAGE_ENGLISH;
}

bool GameAbortVisible(unsigned int dt, CUIControl *pControl) {
    return CScoreManager::Get()._bGameAborted;
}

bool GameEndVisible(unsigned int dt, CUIControl *pControl) {
    return !CScoreManager::Get()._bGameAborted;
}

}  // namespace fswth
