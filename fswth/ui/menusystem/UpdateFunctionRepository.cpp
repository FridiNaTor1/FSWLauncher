#include "fswth/ui/menusystem/UpdateFunctionRepository.h"

#include <algorithm>

#include "fswth/ai/CAIActor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/HUDRadar.h"
#include "fswth/hud/hud_util/HUDTextTicker.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/menu/controls/CUIImageControl.h"
#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/menu/controls/CUIVariableTextControl.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/spawning/cores/CSoldierCore.h"
#include "fswth/libraries/menu/controls/CUITextEntryControl.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CProfile.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/loadsave/CReplaySaveManager.h"
#include "fswth/main/CApplicationManager.h"
#include "fswth/main/Constants.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CCheatCodeManager.h"
#include "fswth/managers/CCreditsManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetError.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetService.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/CNetStateXbox.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/strings.h"
#include "fswth/runtime/xbox_types.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivatePopup.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CBattleDrillsManager.h"
#include "fswth/ui/manager/CBonusManager.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/manager/CUILeaderBoardManager.h"
#include "fswth/ui/manager/CUIRecentPlayerManager.h"
#include "fswth/ui/manager/CUIScoreManager.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/ui/menusystem/CStateUpdate.h"
#include "fswth/ui/menusystem/CloudMenu.h"
#include "fswth/ui/menusystem/HostGameMenu.h"
#include "fswth/ui/menusystem/NewsTicker.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

static const float MAXGAMMA = 0.5f;
int g_selectedPriority = -1;
static bool g_bReplayNameFirstTime;
static CRC NO_ICON_NAME("<NONE>");
CUIDataRegistryObj g_RegistryDestructiveActionUpdate("DestructiveActionUpdate",
        reinterpret_cast<void *>(DestructiveActionUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryProfileListUpdate("ProfileListUpdate",
        reinterpret_cast<void *>(ProfileSelectionListUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryProfileDeleteConfirmUpdate("ProfileDeleteConfirmUpdate",
        reinterpret_cast<void *>(DestructiveActionUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryNewProfileMenuUpdate("NewProfileMenuUpdate",
        reinterpret_cast<void *>(CreateProfileUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryProfileNameSelectorUpdate("ProfileNameSelectorUpdate",
        reinterpret_cast<void *>(ProfileNameSelectorUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryCheatCodeSelectorUpdate("CheatCodeSelectorUpdate",
        reinterpret_cast<void *>(CheatCodeSelectorUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryAddProfile("AddProfile", reinterpret_cast<void *>(AddProfile), eRegCallback);
CUIDataRegistryObj g_RegistryApplyCheat("ApplyCheat", reinterpret_cast<void *>(ApplyCheat), eRegCallback);
CUIDataRegistryObj g_RegistryCampaignSelectorUpdate("CampaignSelectorUpdate",
        reinterpret_cast<void *>(CampaignSelectorUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryPlayMenuUpdate("PlayMenuUpdate", reinterpret_cast<void *>(PlayMenuUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryDifficultyMenuUpdate("DifficultyMenuUpdate",
        reinterpret_cast<void *>(DifficultyMenuUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryDifficultySelectorUpdate("DifficultySelectorUpdate",
        reinterpret_cast<void *>(DifficultySelectorUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryLevelLoadingUpdate("LevelLoadingUpdate", reinterpret_cast<void *>(LevelLoadingUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryRestartSelectorUpdate("RestartSelectorUpdate",
        reinterpret_cast<void *>(RestartSelectorUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMedalsUpdate("MedalsUpdate", reinterpret_cast<void *>(MedalsUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryReplayListUpdate("ReplayListUpdate", reinterpret_cast<void *>(ReplayListUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistrySoundSliderUpdate("SoundSliderUpdate", reinterpret_cast<void *>(SoundSliderUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMusicSliderUpdate("MusicSliderUpdate", reinterpret_cast<void *>(MusicSliderUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryVoiceSliderUpdate("VoiceSliderUpdate", reinterpret_cast<void *>(VoiceSliderUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMoviesSliderUpdate("MoviesSliderUpdate", reinterpret_cast<void *>(MoviesSliderUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryProfanityUpdate("ProfanityUpdate", reinterpret_cast<void *>(ProfanityUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryBrightnessSliderUpdate("BrightnessSliderUpdate",
        reinterpret_cast<void *>(BrightnessSliderUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistrySubTitlesUpdate("SubTitlesUpdate", reinterpret_cast<void *>(SubTitlesUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryGoreUpdate("GoreUpdate", reinterpret_cast<void *>(GoreUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistrySelectorLeftUpdate("SelectorLeftUpdate", reinterpret_cast<void *>(SelectorLeftUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistrySelectorRightUpdate("SelectorRightUpdate",
        reinterpret_cast<void *>(SelectorRightUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryScrollBarUpUpdate("ScrollBarUpUpdate", reinterpret_cast<void *>(ScrollBarUpUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryScrollBarDownUpdate("ScrollBarDownUpdate",
        reinterpret_cast<void *>(ScrollBarDownUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryVibrateUpdate("VibrateUpdate", reinterpret_cast<void *>(VibrateUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryToggleABUpdate("ToggleABUpdate", reinterpret_cast<void *>(ToggleABUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryBattleDrillsListUpdate("BattleDrillsListUpdate",
        reinterpret_cast<void *>(BattleDrillsListUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryBonusMoviesUpdate("BonusMoviesUpdate", reinterpret_cast<void *>(BonusMoviesUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryCreditsUpdate("CreditsUpdate", reinterpret_cast<void *>(CreditsUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryBiosUpdate("BiosUpdate", reinterpret_cast<void *>(BiosUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPCreateMatchSettingsUpdate("MPCreateMatchSettingsUpdate",
        reinterpret_cast<void *>(MPCreateMatchSettingsUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPOptimatchSettingsUpdate("MPOptimatchSettingsUpdate",
        reinterpret_cast<void *>(MPOptimatchSettingsUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPOptimatchLevelSelectionUpdate("MPOptimatchLevelSelectionUpdate",
        reinterpret_cast<void *>(MPOptimatchLevelSelectionUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPLevelSelectionUpdate("MPLevelSelectionUpdate",
        reinterpret_cast<void *>(MPLevelSelectionUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPGameNameSelectorUpdate("MPGameNameSelectorUpdate",
        reinterpret_cast<void *>(MPGameNameSelectorUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistrySaveGameName("SaveGameName", reinterpret_cast<void *>(SaveGameName), eRegCallback);
CUIDataRegistryObj g_RegistryMPOPStatusUpdate("MPOPStatusUpdate", reinterpret_cast<void *>(MPOPStatusUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPOPConnectionQualityUpdate("MPOPConnectionQualityUpdate",
        reinterpret_cast<void *>(MPOPConnectionQualityUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPOPPlayerRankingsUpdate("MPOPPlayerRankingsUpdate",
        reinterpret_cast<void *>(MPOPPlayerRankingsUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPOPGameTypeUpdate("MPOPGameTypeUpdate", reinterpret_cast<void *>(MPOPGameTypeUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPOPSpectatorSlotsUpdate("MPOPSpectatorSlotsUpdate",
        reinterpret_cast<void *>(MPOPSpectatorSlotsUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPOPManualSlotSelectionUpdate("MPOPManualSlotSelectionUpdate",
        reinterpret_cast<void *>(MPOPManualSlotSelectionUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPOPRecycleUpdate("MPOPRecycleUpdate", reinterpret_cast<void *>(MPOPRecycleUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryNetworkErrorUpdate("NetworkErrorUpdate", reinterpret_cast<void *>(NetworkErrorUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPGameEndUpdate("MPGameEndUpdate", reinterpret_cast<void *>(MPGameEndUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryReportingUpdate("ReportingUpdate", reinterpret_cast<void *>(ReportingUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryObjectivesUpdate("ObjectivesUpdate", reinterpret_cast<void *>(ObjectivesUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryAddReplay("AddReplay", reinterpret_cast<void *>(AddReplay), eRegCallback);
CUIDataRegistryObj g_RegistryReplayNameSelectorUpdate("ReplayNameSelectorUpdate",
        reinterpret_cast<void *>(ReplayNameSelectorUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryReplaySavingUpdate("ReplaySavingUpdate", reinterpret_cast<void *>(ReplaySavingUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistrySavingGameUpdate("SavingGameUpdate", reinterpret_cast<void *>(SaveSavingUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryHintUpdate("HintUpdate", reinterpret_cast<void *>(HintUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryTestUpdate("TestUpdate", reinterpret_cast<void *>(TestUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryScoreOverViewUpdate("ScoreOverViewUpdate",
        reinterpret_cast<void *>(ScoreOverviewUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryScorePerformanceUpdate("ScorePerformanceUpdate",
        reinterpret_cast<void *>(ScorePerformanceUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryScoreMedalsUpdate("ScoreMedalsUpdate", reinterpret_cast<void *>(ScoreMedalsUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryRadapMapUpdate("RadapMapUpdate", reinterpret_cast<void *>(RadarMapUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistrySpawnMapUpdate("SpawnMapUpdate", reinterpret_cast<void *>(SpawnMapUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryLoginUpdate("LoginUpdate", reinterpret_cast<void *>(AnimationUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPCreatingMatchUpdate("MPCreatingMatchUpdate", reinterpret_cast<void *>(MatchInit),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPJoiningMatchUpdate("MPJoiningMatchUpdate",
        reinterpret_cast<void *>(MPJoiningMatchUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPLobbyFactionUpdate("MPLobbyFactionUpdate",
        reinterpret_cast<void *>(MPLobbyFactionUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPLobbySlotUpdate("MPLobbySlotUpdate", reinterpret_cast<void *>(MPLobbySlotUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPLobbyBriefingUpdate("MPLobbyBriefingUpdate",
        reinterpret_cast<void *>(MPLobbyBriefingUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPLobbySettingsUpdate("MPLobbySettingsUpdate",
        reinterpret_cast<void *>(MPLobbySettingsUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPMatchSettingsUpdate("MPMatchSettingsUpdate",
        reinterpret_cast<void *>(MPMatchSettingsUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPLobbySettingsComboUpdate("MPLobbySettingsComboUpdate",
        reinterpret_cast<void *>(MPLobbySettingsComboUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPLobbySettingsSelectorUpdate("MPLobbySettingsSelectorUpdate",
        reinterpret_cast<void *>(MPLobbySettingsSelectorUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPLobbyPriorityUpdate("MPLobbyPriorityUpdate",
        reinterpret_cast<void *>(MPLobbyPriorityUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPLobbyPrioritySelectorUpdate("MPLobbyPrioritySelectorUpdate",
        reinterpret_cast<void *>(MPLobbyPrioritySelectorUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPGameLobbyPlayerListUpdate("MPGameLobbyPlayerListUpdate",
        reinterpret_cast<void *>(MPLobbyPlayersListUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPInGameLobbyUpdate("MPInGameLobbyUpdate",
        reinterpret_cast<void *>(MPInGameLobbyUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryLBCampaignSelectionUpdate("LBCampaignSelectionUpdate",
        reinterpret_cast<void *>(LBCampaignSelectionUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryLBDisplayListUpdate("LBDisplayListUpdate",
        reinterpret_cast<void *>(LBDisplayListUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryLBPlayerInfoUpdate("LBPlayerInfoUpdate", reinterpret_cast<void *>(LBPlayerInfoUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryLBFilterUpdate("LBFilterUpdate", reinterpret_cast<void *>(LBFilterUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryFriendsListUpdate("FriendsListUpdate", reinterpret_cast<void *>(FriendsListUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryFriendsActionUpdate("FriendsActionUpdate",
        reinterpret_cast<void *>(FriendsActionUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryFriendsRemoveConfirmUpdate("FriendsRemoveConfirmUpdate",
        reinterpret_cast<void *>(FriendsRemoveConfirmUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryFriendsBlockConfirmUpdate("FriendsBlockConfirmUpdate",
        reinterpret_cast<void *>(FriendsBlockConfirmUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryXboxCampaignSelectionUpdate("XboxCampaignSelectionUpdate",
        reinterpret_cast<void *>(MPCampaignSelectionUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryXboxCampaignSelectorUpdate("XboxCampaignSelectorUpdate",
        reinterpret_cast<void *>(MPCampaignSelectorUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistrySessionInfoUpdate("SessionInfoUpdate", reinterpret_cast<void *>(SessionInfoUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryOptiMatchListUpdate("OptiMatchListUpdate",
        reinterpret_cast<void *>(MPOptiMatchListUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryPlayerInfoUpdate("PlayerInfoUpdate", reinterpret_cast<void *>(MPPlayerInfoUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryPlayerSlotUpdate("PlayerSlotUpdate", reinterpret_cast<void *>(MPPlayerSlotUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryRecentPlayerListUpdate("RecentPlayerListUpdate",
        reinterpret_cast<void *>(RecentPlayersListUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryRecentPlayerActionUpdate("RecentPlayerActionUpdate",
        reinterpret_cast<void *>(RecentPlayerActionUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryPauseMenuUpdate("PauseMenuUpdate", reinterpret_cast<void *>(PauseMenuUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMPLostHostUpdate("MPLostHostUpdate", reinterpret_cast<void *>(MPLostHostUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryGameLobbyMessageUpdate("GameLobbyMessageUpdate",
        reinterpret_cast<void *>(GameLobbyMessageUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryShellFadeOutUpdate("ShellFadeOutUpdate", reinterpret_cast<void *>(ShellFadeOutUpdate),
        eRegUpdateFunction);

static const float yOffset = 30.0f;
static const wchar nofaction[] = u"";
static const wchar unknownRank[] = u" - ";
static const int LOBBY_FACTIONS = 8;  // the lines of the faction list; those after the level's factions are spectators
static const int LOBBY_SLOTS = 4;
static const int LOBBY_LINE = 25;
static const float sliderOffset = 15.0f;
static const char *const MEDAL_KEYS[] = {"MedalScreenMedalA", "MedalScreenMedalB", "MedalScreenMedalC",
    "MedalScreenMedalD", "MedalScreenReprimand"};

static CUIMenuItemList *AsList(CUIControl *pControl) {
    return static_cast<CUIMenuItemList *>(pControl);
}

// The mission that was last chosen may not be in the list, after a match or with another profile. Then nothing was selected,
// and without a selection a list shows no line and takes no button.
static void SelectID(CUIControl *pControl, uint32_t dataID) {
    CUIMenuItemList *pList = AsList(pControl);
    const int index = pList->GetIndexFromID(dataID);
    pList->SetSelectedItem(index);
    for (int i = 0; index >= pList->_ControlList.count && i < pList->_ControlList.count; i++)
        if (pList->GetChild(i)->_bSelectable) {
            pList->SetSelectedItem(i);
            break;
        }
}

// The patterns of a menu's lists are children of the first control of the menu.
static CUIControl *MenuPattern(CUIControl *pControl, int index) {
    CUIControl *pFirst = pControl && pControl->_pParent ? pControl->_pParent->GetChild(0) : nullptr;
    return pFirst ? pFirst->GetChild(index) : nullptr;
}

template <typename T>
static T *Clone(CUIControl *from) {
    T *to = new T;
    from->Duplicate(to);
    return to;
}

static CRC Key(const char *format, int a, int b = 0) {
    char key[65];
    std::snprintf(key, sizeof key, format, a, b);
    return CRC(key);
}

static void SetKey(CUIControl *pControl, CRC key, TVariableType type = eUnicodeString) {
    CUIVariableTextControl *pText = static_cast<CUIVariableTextControl *>(pControl);
    pText->_datatype = type;
    pText->SetDataKey(key);
}

static bool Accepted() {
    CUIInputSystem &input = CUIInputSystem::Get();
    return input.QueryAndClearEvent(CUIInputSystem::eAction) || input.QueryAndClearEvent(CUIInputSystem::eStart);
}

static void Place(CUIControl *pControl, float x) {
    ZeroVector3 pos(x, 0.0f, 0.0f);
    pControl->SetPosition(pos);
}

static void SelectLevel(CRC levelName) {
    globals._SelectedlevelName = levelName;
    CSettings::Get()._currentLevel = levelName;
}

static void SetNetLevel(CRC levelName) {
    CNetState::Get()._crcLevel = levelName;
}

static ZeroColor FactionColor(const CamFaction &faction, unsigned char alpha) {
    ZeroColor color(static_cast<uint32_t>(faction.color));
    color.a = alpha;
    return color;
}

static ZeroColor SpectatorColor() {
    return ZeroColor(0x8cffffffu);
}

static bool HasOptionalSlots(const CamFaction &faction) {
    return std::any_of(faction.slots, faction.slots + faction.count, [](const CamSlot &slot) { return slot.optional; });
}

static void SetMenuText(CUIControl *pControl, const wchar *text, const CRC key) {
    CUIDataRegistry::Get().UIRegisterUnicodeString(key, text);
    SetKey(pControl, key);
}

// The switches of a multiplayer level: a check box or a choice of words for each.
static void InitSettings(CUIControl *pList, CUIControl *pFlagPattern, CUIControl *pOptionPattern, bool bLobby) {
    pList->RemoveAllChildren();
    const CCampaign &campaign = CCampaignManager::Get().GetCampaign(CSettings::Get()._currentCampaign);
    if (!campaign._bMultiplayer)
        return;
    CUIGameSettings &game = CUIGameSettings::Get();
    const CamChapter &chapter = campaign._Chapters[0];
    ZeroVector3 pos(320.0f, 110.0f, 0.0f);
    int index = 0;
    for (int p = 0; p < chapter.paramCount; p++) {
        const CamParam &param = chapter.params[p];
        if (param.count < 1)
            continue;
        const bool bFlag = param.count == 1;
        CUIControl *pItem = Clone<CUIControl>(bFlag ? pFlagPattern : pOptionPattern);
        pItem->_visibleFlag = 0;
        pItem->SetPosition(pos);
        pos.y += yOffset;
        if (CUIControl *pName = pItem->GetChild(0))
            SetMenuText(pName, campaign.GetString(param.displayName),
                    Key(bLobby ? "SettingIndex%d" : bFlag ? "SettingIndex_C_%d" : "SettingIndex_S_%d", index));
        CUIControl *pBox = pItem->GetChild(1);
        CUIControl *pValue = pBox ? pBox->GetChild(2) : nullptr;
        if (pValue && bFlag) {
            CShellVariableData &variable = game.GetShellVariable(param.triggers[0]);
            if (bLobby) {
                pValue->_dataID = variable._triggerName.crc;
                CUIDataRegistry::Get().UIRegisterBool(variable._triggerName, &variable._bFlag);
                pValue->_visibleFlag = 1;
                pValue->SetVisibleCRC(CRC("LobbySettingComboVisible"));
                pValue->SetUpdateCRC(CRC("MPLobbySettingsComboUpdate"));
            } else if (!variable._bFlag) {
                pBox->RemoveChild(pValue);
            }
        } else if (pValue) {
            int selected = 0;
            while (selected < param.count && !game.FindShellVariable(param.triggers[selected]))
                selected++;
            if (selected == param.count)
                selected = 0;
            SetMenuText(pValue, campaign.GetString(param.keys[selected]), Key("SettingOption%d", index));
            pValue->_dataID = param.triggers[selected].crc;
        }
        pList->AddChild(pItem);
        index++;
    }
}

// a line of a medal list: the medal, its name and the picture of the feat on it
static void AddFeat(CUIControl *pList, CUIControl *pattern, CFeatTable::CFeatData &feat, const char *visible) {
    CUIControl *pItem = Clone<CUIControl>(pattern);
    CUIStaticTextControl *pText = static_cast<CUIStaticTextControl *>(pItem->GetChild(1));
    pText->_textKeyCRC = feat._cDescKey;
    const float offset = pText->GetWidth() * 0.5f + 5.0f;
    CUIImageControl *pMedal = static_cast<CUIImageControl *>(pItem->GetChild(0));
    ZeroVector3 pos = pMedal->GetPosition();
    pos.x -= offset;
    pMedal->SetPosition(pos);
    pMedal->SetTexture(feat.GetMedalIcon());
    if (feat._cIconName != NO_ICON_NAME) {
        CUIImageControl *pIcon = static_cast<CUIImageControl *>(pItem->GetChild(2));
        pos = pIcon->GetPosition();
        pos.x += offset;
        pIcon->SetPosition(pos);
        pIcon->SetTexture(feat._cIconName);
        pIcon->SetColor(feat._iconColor);
    }
    pItem->_visibleFlag = 1;
    pItem->SetVisibleCRC(CRC(visible));
    pList->AddChild(pItem);
}

static void ScoreText(CUIControl *pControl, CRC key, ZeroColor &color) {
    if (!pControl)
        return;
    CUIVariableTextControl *pText = static_cast<CUIVariableTextControl *>(pControl);
    pText->SetDataKey(key);
    pText->SetColor(color);
    pText->_bShadow = 1;
}

// The factions with their players below them. The list holds one pattern line of each kind at the start.
static void FillScoreList(CUIMenuItemList *pList,
        void (*fill)(CUIControl *pItem, int faction, int player, int index, ZeroColor &color)) {
    CUIControl *pFactionLine = pList ? pList->GetChild(0) : nullptr;
    CUIControl *pPlayerLine = pList ? pList->GetChild(1) : nullptr;
    if (!pFactionLine || !pPlayerLine)
        return;
    CUIControl *pFactionPattern = Clone<CUIControl>(pFactionLine);
    CUIControl *pPlayerPattern = Clone<CUIControl>(pPlayerLine);
    pList->RemoveAllChildren();
    int index = 0;
    for (int f = 0; f < g_ScoreManager.GetNoOfFactions(); f++) {
        ZeroColor color = CFactionManager::Get().GetFaction(g_ScoreManager._data.GetFaction(f)->_cFactionCRC)->_Color;
        color.a = 0x8c;
        CUIControl *pItem = Clone<CUIControl>(pFactionPattern);
        pItem->_bSelectable = false;
        g_ScoreManager.SetFactionName(f);
        ScoreText(pItem->GetChild(0), Key("ScoreFactionName%d", f + 1), color);
        pList->AddChild(pItem);
        for (int p = 0; p < g_ScoreManager.GetNoOfPlayers(f); p++, index++) {
            pItem = Clone<CUIControl>(pPlayerPattern);
            pItem->_bSelectable = true;
            globals.SetScorePlayerName(index, g_ScoreManager.GetPlayerName(f, p));
            ScoreText(pItem->GetChild(0), Key("ScorePlayerName%d", index + 1), color);
            fill(pItem, f, p, index, color);
            pList->AddChild(pItem);
        }
    }
    delete pFactionPattern;
    delete pPlayerPattern;
    pList->SetSelectedItem(1);
}

static void ShowFriendState(uint32_t index) {
    CLiveManager &live = CLiveManager::Get();
    const _XONLINE_FRIEND &entry = live.GetFriends()._friendsArray[std::min(index, 99u)];
    if (!live.IsFriendOnline(index)) {
        globals.SetFriendState(eOffline, entry.szGamertag, u"");
        return;
    }
    wchar title[41] = {};
    static_cast<CNetStateXbox &>(CNetState::Get()).IsFriendPlaying(index, title, 40);
    globals.SetFriendState(entry.dwFriendState & 2 ? ePlaying : eOnlineIn, entry.szGamertag, title);
}

// slider ends and mouse tests
static void Extents(CUIControl *pControl, ZeroVector3 &min, ZeroVector3 &max) {
    min = ZeroVector3(1e7f, 1e7f, 1e7f);
    max = ZeroVector3(-1e7f, -1e7f, -1e7f);
    pControl->GetExtents(min, max);
}

static bool Clicked(CUIControl *pControl, unsigned int times) {
    if (!pControl->Visible(times, true))
        return false;
    ZeroVector3 min, max;
    Extents(pControl, min, max);
    CUIInputSystem &input = CUIInputSystem::Get();
    const float x = static_cast<float>(input._mousepos.x);
    const float y = static_cast<float>(input._mousepos.y);
    return x >= min.x && x <= max.x && y >= min.y && y <= max.y && input.QueryEvent(CUIInputSystem::eMouseClick, false);
}

static void VolumeSlider(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times, float &volume,
        CMenuSystem::CueType cue) {
    const float value = CommonSliderUpdate(dt, pControl, bSelected, times, volume);
    if (!bSelected)
        return;
    if (value != volume) {
        volume = value;
        CUIAudioSettings::Get().ApplyChanges();
    }
    CMenuSystem::Get()._cueOverrideType = cue;
}

static void Percent(wchar (&to)[65], float value) {
    char text[65];
    std::snprintf(text, sizeof text, "%d%%", static_cast<int>(value));
    str::Copy(to, text, 65);
}

static void RollCredits(CCreditsManager &credits, unsigned int dt) {
    credits.Update(static_cast<float>(dt) * 0.001f);
}

// "Save Replay" is the second item of the pause menus.
static void EnableReplayItem(CUIControl *pControl, bool bCanSave) {
    bCanSave = bCanSave && CProfileManager::Get().SavesProfile();
    CUIMenuItemList *pList = static_cast<CUIMenuItemList *>(pControl->GetChild(1));
    CUIControl *pItem = pList->GetChild(1);
    pItem->_bSelectable = bCanSave;
    pItem->SetAlpha(bCanSave ? 0x8c : 0x28);
    if (!bCanSave && static_cast<CUIMenu *>(pControl)->GetSelectedControlIndex() == 1)
        pList->SetFirstVisibleSelected();
}

void DestructiveActionUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0)
        AsList(pControl)->SetSelectedItem(0);
}

void InitProfileList(CUIMenuItemList *pMenuItemList) {
    CProfileManager &profiles = CProfileManager::Get();
    const unsigned int index = profiles.GetSelectedProfileIndex();
    for (unsigned int i = 0; i < profiles._profileCount; i++)
        globals.SetProfileInfo(i, profiles.GetProfileName(i));
    if (!profiles._bUnsaved && str::CompareNoCase(profiles.GetCurrentProfileName().GetString(), profiles.GetProfileName(index)) != 0)
        profiles.SetSelectedProfile(index);
    pMenuItemList->SetSelectedItem(static_cast<int>(index + 1));
}

void ProfileSelectionListUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (!pControl || times != 0)
        return;
    CProfileManager::Get().EnumerateProfiles();
    InitProfileList(AsList(pControl));
    if (const int installed = cloud_menu::TakeInstalled(); installed >= 0)
        AsList(pControl)->SetSelectedItem(installed + 1);
    CProfileManager::Get().SaveInitialProfile();
}

void CreateProfileUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0)
        CProfileManager::Get().CreateNewProfile();
}

void ProfileNameSelectorUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0 && pControl)
        static_cast<CUITextEntryControl *>(pControl)->SetFirstTimeFlag(true);
}

void CheatCodeSelectorUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    CCheatCodeManager::Get().ClearCheatStr();
    if (pControl)
        static_cast<CUITextEntryControl *>(pControl)->SetFirstTimeFlag(true);
}

void AddProfile() {
    CProfileManager::Get()._bAddNewProfileFlag = true;
}

void ApplyCheat() {
    CCheatCodeManager::Get().ApplyCheatStr();
}

void CampaignSelectorUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CCampaignManager &campaigns = CCampaignManager::Get();
    if (times == 0) {
        globals.InitCampaigns();
        campaigns._bCampaignLoadingFlag = false;
        if (!pControl)
            return;
        pControl->RemoveAllChildren();
        CUIControl *pattern = MenuPattern(pControl, 2);
        if (pattern) {
            for (int i = 0; i < campaigns.GetSinglePlayerCampaignCount(); i++) {
                const CCampaign &campaign = campaigns.GetCoopCampaign(i);
                CUIControl *pItem = Clone<CUIControl>(pattern);
                pItem->_visibleFlag = 1;
                pItem->SetVisibleCRC(CRC("CampaignVisible"));
                globals.SetCampaign(i, campaign.GetDisplayName());
                if (CUIControl *pText = pItem->GetChild(0))
                    SetKey(pText, Key("CampaignName%d", i + 1));
                pControl->AddChild(pItem);
            }
        }
        AsList(pControl)->SetSelectedItem(0);
    }
    if (!Accepted())
        return;
    if (pControl)
        CSettings::Get().SetCurrentCampaign(
                campaigns.GetCoopCampaign(AsList(pControl)->GetSelectedItemIndex())._DisplayName);
    campaigns._bCampaignLoadingFlag = true;
}

void PlayMenuUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    CProfileManager &profiles = CProfileManager::Get();
    CCampaignManager &campaigns = CCampaignManager::Get();
    CSettings &settings = CSettings::Get();
    profiles.CleanLevelInfo();
    if (campaigns.GetCampaign(settings._currentCampaign)._bMultiplayer) {
        settings.SetCurrentCampaign(profiles.GetLastSPCampaign());
        SelectLevel(profiles.GetLastSPLevel());
    }
    if (!campaigns.CampaignExists(settings._currentCampaign)) {
        settings.SetCurrentCampaign(campaigns._campaigns[0]._DisplayName);
        SelectLevel(campaigns._campaigns[0]._Levels->displayName);
    }
    CCampaign &campaign = campaigns.GetCampaign(settings._currentCampaign);
    globals.SetPlayMenuLevelName(campaign.GetString(settings._currentLevel));
    globals.SetPlayMenuDifficulty(profiles.GetCurrentDifficulty());
    if (profiles._currentScore._levelName != settings._currentLevel)
        profiles.LoadScores(settings._currentLevel);
    globals.SetPlayMenuScore(profiles._currentScore._avgPerformance);
    bool bCoop = false;
    globals._hasSave = profiles.HasSave(settings._currentCampaign, bCoop);
    campaigns.InitLevelAnimations(&campaign, campaign.GetLevelIndex(settings._currentLevel), false);
}

void DifficultyMenuUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0)
        CProfileManager::Get()._bChangedDifficultyFlag = false;
}

void DifficultySelectorUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    const TProfileDifficulty difficulty = CNetState::Get()._Flow->_State == NETSTATE_MPDIFFICULTYSELECTION
            ? CProfileManager::Get().GetMPDifficulty()
            : eEasy;
    AsList(pControl)->SetSelectedItem(difficulty == eHard ? 1 : difficulty == eIron ? 2 : 0);
}

void LevelLoadingUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CSettings &settings = CSettings::Get();
    if (times == 0) {
        globals._bLoadingDone = false;
        if (!settings._bLoadingReplay && !settings._bLoadShell &&
                (!CNetState::Get().IsMultiplayer() ||
                        CCampaignManager::Get().GetCampaign(settings._currentCampaign)._bMultiplayer))
            CProfileManager::Get().SetLastPlayedL(settings._currentCampaign, settings._currentLevel, true);
        TProfileDifficulty difficulty = CProfileManager::Get().GetCurrentDifficulty();
        const CNetManager &net = CNetManager::Get();
        if (net._state == MULTIPLAYER_GAME_STATE_NET_TIME_SYNC || net._state == MULTIPLAYER_GAME_STATE_IN_GAME ||
                net._state == MULTIPLAYER_GAME_STATE_IN_LOBBY)
            difficulty = static_cast<TProfileDifficulty>(net._game._Difficulty);
        else
            CGameWorld::_bGoreOption = settings._bLoadingReplay ? settings._bReplayGore : CUIVideoSettings::Get().GetGore();
        if (difficulty == eEasy)
            CRulesManager::Get()._Difficulty = DIFFICULTY_EASY;
        else if (difficulty == eHard)
            CRulesManager::Get()._Difficulty = DIFFICULTY_HARD;
        else if (difficulty == eIron)
            CRulesManager::Get()._Difficulty = DIFFICULTY_IRON;
    } else if (times > 3) {
        if (settings._bLoadShell)
            settings.SetLevel("shell.pak");
        CApplicationManager::Get().ContextSwitch(CRC(settings._bLoadShell ? "Shell" : "Game"));
    }
}

static bool AreAllUnlocked() {
    return CCheatCodeManager::Get().IsCheatSet(CCheatCodeManager::eUnlockMission);
}

int LevelsAvailable() {
    const int done = CProfileManager::Get().GetChaptersDone();
    if (AreAllUnlocked())
        return CCampaignManager::Get().GetCampaign(CRC_DEFAULT_SPCAMPAIGN)._LevelCount;
    return done + 1;
}

// The first mission is for one player only: two can start with the second one at once and go on from there. The original
// hides them all until the first mission is won.
static int LevelsAvailableTogether() {
    const CCampaign &campaign = CCampaignManager::Get().GetCampaign(CRC_DEFAULT_SPCAMPAIGN);
    if (AreAllUnlocked())
        return campaign._LevelCount;
    CProfile &profile = CProfileManager::Get()._currentProfile;
    int available = 1;
    while (available < campaign._LevelCount && (!campaign._Levels[available - 1].IsCoopPlayable()
            || profile.IsChapterUnlocked(static_cast<unsigned int>(available))))
        available++;
    return available;
}

void RestartSelectorUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CCampaignManager &campaigns = CCampaignManager::Get();
    if (times == 0) {
        campaigns._bLevelLoadingFlag = false;
        globals.InitCampaigns();
        globals.InitLevels();
        globals.InitChapters();
        globals.InitLevelName();
        globals.InitLevelDifficulty();
        const int available = LevelsAvailable();
        CProfileManager::Get().UpdateLevelInfoList();
        if (CUIControl *pFirst = pControl->GetChild(0)) {
            pFirst->_bSelectable = false;
            CUIVariableTextControl *pattern = Clone<CUIVariableTextControl>(pFirst);
            pControl->RemoveAllChildren();
            int chapterIndex = 0;
            int levelIndex = 0;
            for (int i = 0; i < campaigns.GetSinglePlayerCampaignCount(); i++) {
                const CCampaign &campaign = campaigns.GetCoopCampaign(i);
                CUIVariableTextControl *pName = Clone<CUIVariableTextControl>(pattern);
                globals.SetCampaign(i, campaign.GetDisplayName());
                SetKey(pName, Key("CampaignName%d", i + 1));
                pControl->AddChild(pName);
                int levelInCampaign = 0;
                bool bLocked = false;
                for (int c = 0; c < campaign._ChapterCount && !bLocked; c++) {
                    const CamChapter &chapter = campaign.GetChapter(c);
                    CUIVariableTextControl *pChapter = Clone<CUIVariableTextControl>(pattern);
                    globals.SetChapter(chapterIndex, campaign.GetString(chapter.displayName));
                    SetKey(pChapter, Key("ChapterName%d", chapterIndex + 1));
                    Place(pChapter, 20.0f);
                    pControl->AddChild(pChapter);
                    for (int l = 0; l < chapter.levelCount; l++) {
                        if (campaign._DisplayName == CRC_DEFAULT_SPCAMPAIGN && levelInCampaign >= available) {
                            bLocked = true;
                            break;
                        }
                        const CamLevel &level = campaign.GetLevel(levelInCampaign);
                        CUIVariableTextControl *pLevel = Clone<CUIVariableTextControl>(pattern);
                        globals.SetLevel(levelIndex, campaign.GetString(level.displayName));
                        SetKey(pLevel, Key("LevelName%d", levelIndex + 1));
                        pLevel->_bSelectable = true;
                        Place(pLevel, 30.0f);
                        pLevel->_dataID = level.displayName.crc;
                        pControl->AddChild(pLevel);
                        levelInCampaign++;
                        levelIndex++;
                    }
                    chapterIndex++;
                }
            }
            delete pattern;
        }
        SelectID(pControl, globals._SelectedlevelName.crc);
    }
    CUIControl *pSelected = pControl ? pControl->GetChild(AsList(pControl)->GetSelectedItemIndex()) : nullptr;
    if (pSelected) {
        const CRC levelName = pSelected->_dataID;
        CCampaign &campaign = campaigns.GetCampaign(campaigns.GetCampaignFromLevel(levelName));
        globals.SetLevelName(campaign.GetString(levelName));
        campaigns.InitLevelAnimations(&campaign, campaign.GetLevelIndex(levelName), false);
        if (CLevelInfo *pInfo = CProfileManager::Get().GetLevelInfo(levelName)) {
            globals.SetLevelScore(pInfo->_avgPerformance);
            globals.SetLevelDifficulty(pInfo->_difficulty);
            globals.SetLevelTime(pInfo->_time);
        } else {
            globals.SetLevelScore(0);
            globals.SetLevelDifficulty(eEasy);
            _SYSTEMTIME none = {};
            globals.SetLevelTime(none);
        }
    }
    if (!Accepted() || !pSelected)
        return;
    globals._SelectedlevelName = pSelected->_dataID;
    campaigns._bLevelLoadingFlag = true;
}

void ReplayListUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0)
        globals.InitReplayNames();
    CUIInputSystem &input = CUIInputSystem::Get();
    if (input.QueryAndClearEvent(CUIInputSystem::eDelete)) {
        input._bEventProcessed[CUIInputSystem::eDelete] = true;
        if (pControl) {
            CReplaySaveManager::Get().RemoveReplay(AsList(pControl)->GetSelectedItemIndex());
            globals.InitReplayNames();
        }
    }
    const CProfile &profile = CProfileManager::Get()._currentProfile;
    const int count = static_cast<int>(profile._ReplayCount);
    for (int i = 0; i < count; i++)
        globals.SetReplayName(i, profile._replays[i]._name);
    if (count > 0 && pControl) {
        const int index = AsList(pControl)->GetSelectedItemIndex();
        if (index == -1 || index > count - 1)
            AsList(pControl)->SetSelectedItem(count - 1);
    }
}

void MedalsUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0 || !pControl)
        return;
    static int medals[5], campaignMedals[5];
    static wchar performance[65], campaignPerformance[65];
    CProfileManager &profiles = CProfileManager::Get();
    CUIDataRegistry &registry = CUIDataRegistry::Get();
    if (profiles._currentScore._levelName != CSettings::Get()._currentLevel)
        profiles.LoadScores(CSettings::Get()._currentLevel);
    const CScore &score = profiles._currentScore;
    const CScore &campaignScore = profiles._campaignScore;
    CFeatTable table;
    table.Initialize();
    std::fill_n(medals, 5, 0);
    std::fill_n(campaignMedals, 5, 0);
    for (int i = 0; i < 32; i++) {
        const int featClass = table.GetFeatData(static_cast<unsigned char>(i))._featClass;
        if (featClass < CFeatTable::CFeatData::FC_A || featClass > CFeatTable::CFeatData::FC_Z)
            continue;
        medals[featClass] += score._feats[i];
        campaignMedals[featClass] += campaignScore._feats[i];
    }
    static const char *const CAMPAIGN_KEYS[] = {"MedalScreenCMedalA", "MedalScreenCMedalB", "MedalScreenCMedalC",
        "MedalScreenCMedalD", "MedalScreenCReprimand"};
    for (int i = 0; i < 5; i++) {
        registry.UIRegisterInt(CAMPAIGN_KEYS[i], &campaignMedals[i]);
        registry.UIRegisterInt(MEDAL_KEYS[i], &medals[i]);
    }
    registry.UIRegisterUnicodeString("ScoreMedalsPlayerName", profiles.GetCurrentProfileName()._buf);
    Percent(performance, score._avgPerformance);
    Percent(campaignPerformance, campaignScore._avgPerformance);
    registry.UIRegisterUnicodeString("MissionPerformance", campaignPerformance);
    registry.UIRegisterUnicodeString("MedalsMissionPerformance", performance);
    registry.UIRegisterInt("MedalsMissionRibbons", reinterpret_cast<const int *>(&score._ribbonCount));
    const CCampaign &campaign = CCampaignManager::Get().GetCampaign(CSettings::Get()._currentCampaign);
    registry.UIRegisterUnicodeString("ScoreMedalsCampaignName", campaign.GetString(campaign._DisplayName));
    CUIControl *pList = pControl->GetChild(1);
    pList->RemoveAllChildren();
    CUIControl *pattern = pControl->GetChild(0) ? pControl->GetChild(0)->GetChild(12) : nullptr;
    if (!pattern)
        return;
    int count = 0;
    for (int i = 0; i < 32; i++)
        for (int n = 0; n < score._feats[i]; n++, count++)
            AddFeat(pList, pattern, table.GetFeatData(static_cast<unsigned char>(i)), "ScoreMedalVisible");
    if (count > 0)
        AsList(pList)->SetSelectedItem(0);
}

ZeroVector3 &GetSliderPos(float value) {
    static ZeroVector3 pos(0.0f, 0.0f, 0.0f);
    pos.x = (128.0f - sliderOffset * 2.0f) * value + sliderOffset;
    return pos;
}

float SliderUpdate(float value, ZeroVector3 &minv, ZeroVector3 &maxv) {
    CUIInputSystem &input = CUIInputSystem::Get();
    float change = 0.0f;
    if (input.QueryAndClearEvent(CUIInputSystem::eLeft)) {
        change = -0.1f;
    } else if (input.QueryAndClearEvent(CUIInputSystem::eRight)) {
        change = 0.1f;
    } else {
        const bool bClick = input.QueryEvent(CUIInputSystem::eMouseClick, false);
        if (!bClick && !input.QueryEvent(CUIInputSystem::eMouseLDown, false))
            return value;
        const float x = static_cast<float>(input._mousepos.x);
        const float y = static_cast<float>(input._mousepos.y);
        if (x < minv.x || x > maxv.x || y < minv.y || y > maxv.y)
            return value;
        const float arrow = static_cast<float>(ZeroVideo::GetVideo()->_Width) * 0.0015625f * 15.0f;
        if (bClick) {
            if (x > maxv.x - arrow)
                change = 0.1f;
            else if (x < minv.x + arrow)
                change = -0.1f;
        } else if (x > minv.x + arrow && x < maxv.x - arrow) {
            minv.x += arrow;
            maxv.x -= arrow;
            return std::clamp(1.0f - (maxv.x - x) / (maxv.x - minv.x), 0.0f, 1.0f);
        }
        input.QueryAndClearEvent(CUIInputSystem::eMouseLDown);
        input.QueryAndClearEvent(CUIInputSystem::eMouseClick);
        if (change == 0.0f)
            return value;
    }
    return std::clamp(value + change, 0.0f, 1.0f);
}

float CommonSliderUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times, float value) {
    if (bSelected) {
        ZeroVector3 minv, maxv;
        Extents(pControl->_pParent->GetChild(0)->GetChild(0), minv, maxv);
        value = SliderUpdate(value, minv, maxv);
    }
    pControl->SetPosition(GetSliderPos(value));
    return value;
}

void SoundSliderUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    VolumeSlider(dt, pControl, bSelected, times, CUIAudioSettings::Get()._audioOptions._soundVolume,
            CMenuSystem::eEffectsCue);
}

void MusicSliderUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    VolumeSlider(dt, pControl, bSelected, times, CUIAudioSettings::Get()._audioOptions._musicVolume,
            CMenuSystem::eMusicCue);
}

void VoiceSliderUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    VolumeSlider(dt, pControl, bSelected, times, CUIAudioSettings::Get()._audioOptions._voiceVolume,
            CMenuSystem::eSpeechCue);
}

void MoviesSliderUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    VolumeSlider(dt, pControl, bSelected, times, CUIAudioSettings::Get()._audioOptions._moviesVolume,
            CMenuSystem::eMovieCue);
}

void ProfanityUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (!bSelected || !Accepted())
        return;
    CUIAudioSettings &audio = CUIAudioSettings::Get();
    audio._audioOptions._bProfanity = LocationCurrLanguage() == LANGUAGE_ENGLISH && !audio._audioOptions._bProfanity;
    audio.ApplyChanges();
}

void BrightnessSliderUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CUIVideoSettings &video = CUIVideoSettings::Get();
    if (bSelected) {
        ZeroVector3 minv, maxv;
        // (the original asks the picture of the entry not selected, which has no place before another entry was selected)
        Extents(pControl->_pParent->GetChild(0)->GetChild(0), minv, maxv);
        const float value = SliderUpdate(1.0f - (video.GetGamma() - MAXGAMMA) * 2.0f, minv, maxv);
        video.SetGamma((1.0f - value) * MAXGAMMA + MAXGAMMA);
    }
    pControl->SetPosition(GetSliderPos(1.0f - (video.GetGamma() - MAXGAMMA) * 2.0f));
}

void GoreUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (!bSelected || !Accepted())
        return;
    CUIVideoSettings &video = CUIVideoSettings::Get();
    video._videoOptions._bGore = !video.GetGore();
    video.ApplyChanges();
}

void SelectorLeftUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    // the original also calls the function its data ID points to with -1; no control has one
    if (Clicked(pControl, times))
        CUIInputSystem::Get()._bEvents[CUIInputSystem::eRight] = true;
}

void SelectorRightUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    // the original also calls the function its data ID points to with 1; no control has one
    if (Clicked(pControl, times))
        CUIInputSystem::Get()._bEvents[CUIInputSystem::eLeft] = true;
}

void ScrollBarUpUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (Clicked(pControl, times))
        CUIInputSystem::Get()._bEvents[CUIInputSystem::eUp] = true;
}

void ScrollBarDownUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (Clicked(pControl, times))
        CUIInputSystem::Get()._bEvents[CUIInputSystem::eDown] = true;
}

void SubTitlesUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (!bSelected || !Accepted())
        return;
    CUIVideoSettings &video = CUIVideoSettings::Get();
    video._videoOptions._bSubtitles = !video._videoOptions._bSubtitles;
    video.ApplyChanges();
}

void VibrateUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CUIControllerSettings &controller = CUIControllerSettings::Get();
    if (bSelected && Accepted())
        controller.SetRumble(!controller._controllerOptions._bRumble);
}

void ToggleABUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CUIInputSystem &input = CUIInputSystem::Get();
    if (!bSelected || (!input.QueryAndClearEvent(CUIInputSystem::eLeft) &&
                              !input.QueryAndClearEvent(CUIInputSystem::eRight)))
        return;
    CUIControllerSettings &controller = CUIControllerSettings::Get();
    controller.SetToggleAB(!controller._controllerOptions._bToggleAB);
}

void BattleDrillsListUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    static int current;
    if (times == 0) {
        CUIControl *pattern = MenuPattern(pControl, 3);
        pControl->RemoveAllChildren();
        for (unsigned int i = 0; i < g_battledrillsManager._count; i++) {
            CUIControl *pItem = Clone<CUIControl>(pattern);
            pItem->_visibleFlag = 1;
            static_cast<CUIStaticTextControl *>(pItem->GetChild(0))->_textKeyCRC =
                    g_battledrillsManager._battleDrills[i]._diplayName;
            pControl->AddChild(pItem);
        }
        AsList(pControl)->SetSelectedItem(current);
    }
    if (!pControl)
        return;
    current = AsList(pControl)->GetSelectedItemIndex();
    const unsigned int index = static_cast<unsigned int>(current) < g_battledrillsManager._count ? current : 0;
    globals.SetDrillDescription(LocationGetString(g_battledrillsManager._battleDrills[index]._displayDescription));
}

void BonusMoviesUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CBonusManager &bonus = CBonusManager::Get();
    if (times == 0) {
        globals.InitBonusMovies();
        for (int i = 0; i < static_cast<int>(bonus.GetNumUnlockedBonuses()); i++)
            globals.SetBonusMovie(i, LocationGetString(bonus.GetUnlockedBonus(i)._diplayName));
    }
    if (pControl)
        globals.SetMovieDescription(LocationGetString(bonus.GetNumUnlockedBonuses() < 1
                        ? CRC(0xfe41c27f)
                        : bonus.GetUnlockedBonus(AsList(pControl)->GetSelectedItemIndex())._displayDescription));
}

void CreditsUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CCreditsManager &credits = CCreditsManager::Get();
    if (times == 0)
        credits.Start(false);
    RollCredits(credits, dt);
}

void BiosUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CCreditsManager &credits = CCreditsManager::Get();
    if (times == 0)
        credits.Start(true);
    RollCredits(credits, dt);
    if (CUIInputSystem::Get().QueryAndClearEvent(CUIInputSystem::eLeft)) {
        if (--credits._Bio < 0)
            credits._Bio = 10;
    } else if (CUIInputSystem::Get().QueryAndClearEvent(CUIInputSystem::eRight)) {
        if (++credits._Bio > 10)
            credits._Bio = 0;
    } else if (times != 0) {
        return;
    }
    static_cast<CUIImageControl *>(MenuPattern(pControl, 0))->SetTexture(credits._crcImages[credits._Bio]);
    static_cast<CUIStaticTextControl *>(pControl->GetChild(0))->_textKeyCRC = credits._crcDescription[credits._Bio];
}

void MPCreateMatchSettingsUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CProfileManager &profiles = CProfileManager::Get();
    CUIGameSettings &game = CUIGameSettings::Get();
    if (times == 0) {
        const CRC campaignName = profiles.GetLastMPCampaign();
        const CRC levelName = profiles.GetLastMPLevel();
        globals.SetCreateMatchLevelName(CCampaignManager::Get().GetCampaign(campaignName).GetString(levelName));
        game.SetGameSettings(profiles._currentProfile._gameSettings);
        if (CNetService::Get().IsLoggedIn())
            game.SetGameName(CLiveManager::Get()._logon._loggedInUser.szGamertag);
        else
            game.SetGameName(profiles.GetCurrentProfileName()._buf);
        globals.SetCreateMatchGameName(game._gameSettings._gameName);
        CSettings::Get().SetCurrentCampaign(campaignName);
        SelectLevel(levelName);
        SetNetLevel(levelName);
        str::Copy(CNetState::Get()._wszGameName, game._gameSettings._gameName, 32);
        globals._bCreateServer = false;
        bool bStart;
        const int selected = host_game_menu::Open(bStart);
        if (pControl)
            AsList(pControl)->SetSelectedItem(selected);
        globals._processState = bStart;
    }
    if (!pControl || !Accepted())
        return;
    switch (AsList(pControl)->GetSelectedItemIndex()) {
    case 0: game._gameSettings._allowSpectators = !game._gameSettings._allowSpectators; break;
    case 1: game._gameSettings._allowManualSlotSelection = !game._gameSettings._allowManualSlotSelection; break;
    case 2: game._gameSettings._automaticallyRecycle = !game._gameSettings._automaticallyRecycle; break;
    case 3: game._gameSettings._bOnlyPrivate = !game.GetPrivateFlag(); [[fallthrough]];
    case 4:
    case 5:
    case host_game_menu::kBegin:
    case host_game_menu::kContinue: globals._processState = true; break;
    default: break;
    }
}

void MPOptimatchSettingsUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    CProfileManager &profiles = CProfileManager::Get();
    CUIGameSettings &game = CUIGameSettings::Get();
    game.SetGameSettings(profiles._currentProfile._gameSettings);
    const CRC levelName = profiles.GetLastJoinedMPLevel();
    globals.SetCreateMatchLevelName(levelName == CRC_ANYLEVEL
                    ? LocationGetString("UI.Shell.XBox.OptimatchSettings.Any")
                    : CCampaignManager::Get().GetCampaign(profiles.GetLastJoinedMPCampaign()).GetString(levelName));
    for (int type = eStatus; type < eOptionCount; type++)
        globals.SetMPOptimatchSettings(static_cast<TOptionType>(type), game._gameSettings._optiMatchOptions[type]);
    SetNetLevel(levelName);
    if (pControl)
        AsList(pControl)->SetSelectedItem(static_cast<int>(pControl->_ControlList.GetCount()) - 1);
}

void InitLevelSelection(CUIControl *pControl, bool bOptimatch) {
    const int available = LevelsAvailableTogether();
    CCampaignManager &campaigns = CCampaignManager::Get();
    CUIControl *pLast = pControl->GetChild(bOptimatch ? 2 : 1);
    CUIControl *pFirst = pControl->GetChild(0);
    if (!pLast || !pFirst)
        return;
    CUIVariableTextControl *namePattern = Clone<CUIVariableTextControl>(pLast);
    CUIStaticTextControl *headingPattern = Clone<CUIStaticTextControl>(pFirst);
    pControl->RemoveAllChildren();
    const auto AddHeading = [&](const char *key, bool bSelectable) {
        CUIStaticTextControl *pHeading = Clone<CUIStaticTextControl>(headingPattern);
        pHeading->_textKeyCRC = CRC(key);
        pHeading->_bSelectable = bSelectable;
        pControl->AddChild(pHeading);
        return pHeading;
    };
    int index = 0;
    const auto AddName = [&](const CCampaign &campaign, CRC name, float x, bool bSelectable) {
        CUIVariableTextControl *pName = Clone<CUIVariableTextControl>(namePattern);
        pName->_bSelectable = bSelectable;
        const CRC key = Key("MPLevel%d", ++index);
        CUIDataRegistry::Get().UIRegisterUnicodeString(key, campaign.GetString(name));
        pName->SetDataKey(key);
        pName->_dataID = name.crc;
        Place(pName, x);
        pControl->AddChild(pName);
    };
    if (bOptimatch)
        AddHeading("UI.Shell.XBox.OptimatchSettings.Any", true)->_dataID = CRC_ANYLEVEL.crc;
    AddHeading("UI.Shell.MPLevelSelection.Versus", false);
    for (int i = 0; i < campaigns.GetMultiplayerCampaignCount(); i++) {
        const CCampaign &campaign = campaigns.GetVersusCampaign(i);
        AddName(campaign, campaign._Levels->displayName, 40.0f, true);
    }
    AddHeading("UI.Shell.MPLevelSelection.Coop", false);
    for (int i = 0; i < campaigns.GetSinglePlayerCampaignCount(); i++) {
        const CCampaign &campaign = campaigns.GetCoopCampaign(i);
        const bool bLockable = !bOptimatch && campaign._DisplayName == CRC_DEFAULT_SPCAMPAIGN;
        AddName(campaign, campaign._DisplayName, 20.0f, false);
        int levelIndex = 0;
        bool bLocked = false;
        for (int c = 0; c < campaign._ChapterCount && !bLocked; c++) {
            const CamChapter &chapter = campaign.GetChapter(c);
            AddName(campaign, chapter.displayName, 40.0f, false);
            for (int l = 0; l < chapter.levelCount; l++, levelIndex++) {
                if (bLockable && levelIndex >= available) {
                    bLocked = true;
                    break;
                }
                const CamLevel &level = campaign.GetLevel(levelIndex);
                if (!(level.flags & CamLevel::FLAG_NOCOOP))
                    AddName(campaign, level.displayName, 60.0f, true);
            }
        }
    }
    delete namePattern;
    delete headingPattern;
    const CRC last = bOptimatch ? CProfileManager::Get().GetLastJoinedMPLevel() : CProfileManager::Get().GetLastMPLevel();
    if (bOptimatch && last == CRC_ANYLEVEL)
        AsList(pControl)->SetSelectedItem(0);
    else
        SelectID(pControl, last.crc);
    campaigns._bCampaignLoadingFlag = false;
}

void MPOptimatchLevelSelectionUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0 && pControl)
        InitLevelSelection(pControl, true);
    CUIControl *pSelected = pControl ? pControl->GetChild(AsList(pControl)->GetSelectedItemIndex()) : nullptr;
    if (!Accepted() || !pSelected)
        return;
    CCampaignManager &campaigns = CCampaignManager::Get();
    CUIGameSettings &game = CUIGameSettings::Get();
    const CRC levelName = pSelected->_dataID;
    if (levelName == CRC_ANYLEVEL) {
        globals._bSaveOverwrite = false;
        game._gameSettings._lastJoinedMPCampaign = CRC_ANYLEVEL;
        game._gameSettings._lastJoinedMPLevel = CRC_ANYLEVEL;
    } else {
        const CRC campaignName = campaigns.GetCampaignFromLevel(levelName);
        globals._bSaveOverwrite = CSettings::Get()._currentCampaign == campaignName;
        game._gameSettings._lastJoinedMPCampaign = campaignName;
        game._gameSettings._lastJoinedMPLevel = levelName;
    }
    campaigns._bCampaignLoadingFlag = true;
    CProfileManager::Get()._currentProfile._gameSettings = game._gameSettings;
}

void MPLevelSelectionUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0 && pControl)
        InitLevelSelection(pControl, false);
    CUIControl *pSelected = pControl ? pControl->GetChild(AsList(pControl)->GetSelectedItemIndex()) : nullptr;
    if (!Accepted() || !pSelected)
        return;
    CCampaignManager &campaigns = CCampaignManager::Get();
    CSettings &settings = CSettings::Get();
    CUIGameSettings &game = CUIGameSettings::Get();
    const CRC levelName = pSelected->_dataID;
    const CRC campaignName = campaigns.GetCampaignFromLevel(levelName);
    globals._bSaveOverwrite = settings._currentCampaign == campaignName;
    settings.SetCurrentCampaign(campaignName);
    SelectLevel(levelName);
    campaigns._bCampaignLoadingFlag = true;
    game._gameSettings._lastMPCampaign = campaignName;
    game._gameSettings._lastMPLevel = levelName;
    if (campaigns.GetCampaign(campaignName)._bMultiplayer)
        game._gameSettings._mpDifficulty = eHard;
    CProfileManager::Get()._currentProfile._gameSettings = game._gameSettings;
    SetNetLevel(levelName);
}

void MPGameNameSelectorUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0 || !pControl)
        return;
    globals.SetCreateMatchGameName(CUIGameSettings::Get()._gameSettings._gameName);
    static_cast<CUITextEntryControl *>(pControl)->SetFirstTimeFlag(true);
}

void SaveGameName() {
    globals._bCreateServer = true;
    CProfileManager::Get()._currentProfile._gameSettings = CUIGameSettings::Get()._gameSettings;
}

void MPOPSettingUpdate(bool bSelected, TOptionType type, int firstOption, int lastOption) {
    if (!bSelected)
        return;
    const bool bLeft = CUIInputSystem::Get().QueryAndClearEvent(CUIInputSystem::eLeft);
    const bool bRight = CUIInputSystem::Get().QueryAndClearEvent(CUIInputSystem::eRight);
    if (!bLeft && !bRight)
        return;
    TOptionSetting &option = CUIGameSettings::Get()._gameSettings._optiMatchOptions[type];
    int selection = option + (bLeft ? -1 : 1);
    if (selection < firstOption)
        selection = lastOption;
    else if (selection > lastOption)
        selection = firstOption;
    option = static_cast<TOptionSetting>(selection);
    globals.SetMPOptimatchSettings(type, option);
}

void MPOPStatusUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    MPOPSettingUpdate(bSelected, eStatus, 0, 2);
}

void MPOPConnectionQualityUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    MPOPSettingUpdate(bSelected, eConnectionQuality, 0, 4);
}

void MPOPPlayerRankingsUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    MPOPSettingUpdate(bSelected, ePlayerRanking, 0, 3);
}

void MPOPGameTypeUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    MPOPSettingUpdate(bSelected, eGameType, 0, 2);
}

void MPOPSpectatorSlotsUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    MPOPSettingUpdate(bSelected, eSpectators, 0, 2);
}

void MPOPManualSlotSelectionUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    MPOPSettingUpdate(bSelected, eManualSlotSelection, 0, 2);
}

void MPOPRecycleUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    MPOPSettingUpdate(bSelected, eRecycle, 0, 2);
}

void NetworkErrorUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    static const struct {
        uint32_t error, text;  // the text's CRC
        TLegendType legend;
    } ERRORS[] = {
        {0x80151200, 0x01506d57, eAcceptAndBack}, {0x80151000, 0x8a688dcf, eAcceptAndBack},
        {0x80151001, 0x965c0509, eAcceptAndBack}, {0x80151002, 0xe2605fed, eAcceptAndBack},
        {0x80151003, 0x31ada3e6, eAccept}, {0x80151004, 0x98bee1f9, eAcceptAndBack},
        {0x80151005, 0xdc68451e, eAccept}, {0x80151006, 0x47794f7f, eAcceptAndBack},
        {0xf0000001, 0x4b89a036, eAccept}, {0xf0000002, 0xe948eb7c, eAccept},
        {0x001512f0, 0x67a37965, eAcceptAndBack},
    };
    CRC text("UI.NWErrors.Default");
    for (const auto &error : ERRORS)
        if (error.error == static_cast<uint32_t>(CNetError::_sLastError)) {
            text = CRC(error.text);
            CStateUpdate::Get().SetLegendState(error.legend);
            break;
        }
    const wchar *pText = LocationGetString(text);
    if (static_cast<uint32_t>(CNetError::_sLastError) == XONLINE_E_LOGON_UPDATE_REQUIRED) {
        static wchar versions[256];
        str::Copy(versions, news_ticker::UpdateRequired().c_str(), 256);
        pText = versions;
    }
    CUIDataRegistry::Get().UIRegisterUnicodeString("NetworkError", pText);
}

void MPGameEndUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0 && pControl)
        static_cast<CUIStaticTextControl *>(pControl)->_textKeyCRC = CRC("UI.Shell.MPGameEnd.NoPlayers");
}

void ReportingUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    g_HUDStateMachine->SetState(&g_HUDStateMachine->_HUDStateGPS, true);
    CMenuSystem::Get().SetShellActive(true, true);
    if (times == 0)
        CReportingManager::Get().UIInit();
    if (CReportingManager::_View->_visibleReports == 0)
        return;
    if (CUIControl *pText = pControl->GetChild(0)) {
        const CRC report = CReportingManager::Get().GetCurrentReportCRC();
        if (report != CRC())
            static_cast<CUIStaticTextControl *>(pText)->_textKeyCRC = report;
    }
    CReportingManager::ButtonUpdate(dt, pControl, bSelected, times);
}

void RadarMapUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
}

void ObjectivesUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CObjectiveManager &objectives = CObjectiveManager::Get();
    if (times == 0)
        objectives.UIInit();
    if (CObjectiveManager::GetVisibleButtonCount() == 0)
        return;
    if (CUIControl *pText = pControl->GetChild(0)) {
        const CRC objective = objectives.GetCurrentObjectiveCRC();
        if (objective != CRC())
            static_cast<CUIStaticTextControl *>(pText)->_textKeyCRC = objective;
    }
    objectives.ButtonUpdate(dt, pControl, bSelected, times);
}

void ReplayNameSelectorUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    pControl->_dataID = CRC("REPLAY").crc;
    if (g_bReplayNameFirstTime)
        static_cast<CUITextEntryControl *>(pControl)->SetFirstTimeFlag(true);
    g_bReplayNameFirstTime = false;
    CReplaySaveManager::Get()._bReplaySavingFlag = false;
}

void AddReplay() {
    CReplaySaveManager::Get()._bReplaySavingFlag = true;
}

void ReplaySavingUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CProfileManager &profiles = CProfileManager::Get();
    profiles._bSavedSuccessfully = false;
    profiles._bSavingDone = false;
    if (times != 0)
        return;
    CReplayManager &replay = CReplayManager::Get();
    if (replay._pRecordData)
        replay._bSaveOnFrame = true;
    else
        profiles._bSavingDone = true;
}

void SaveSavingUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CProfileManager &profiles = CProfileManager::Get();
    profiles._bSavedSuccessfully = false;
    profiles._bSavingDone = false;
    if (times == 0)
        CSettings::Get().Save(false, false);
}

void HintUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (!pControl)
        return;
    for (int i = 2; i <= 5; i++)
        if (!pControl->GetChild(i))
            return;
    if (times == 0)
        globals.SetHint(CActivatePopup::GetText());
    // every picture takes 64 pixels from the text
    static_cast<CUIStaticTextControl *>(pControl->GetChild(2))->_maxPixelsOnALine =
            517 - CActivatePopup::GetImageCount() * 64;
    for (int i = 0; i < 3; i++) {
        CUIImageControl *pImage = static_cast<CUIImageControl *>(pControl->GetChild(3 + i));
        const CRC image = CActivatePopup::GetImage(i);
        if (times == 0 || pImage->_filename != image)
            pImage->SetTexture(image);
    }
    globals.SetHint(CActivatePopup::GetText());
}

void TestUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    globals.InitTestString();
    globals.SetTestString(u"AaBbCcDdEeFfGgHhIiJjKkLlMmNnOoPpQqRrSsTtUuVvWwXxYyZz");
}

void ScoreMedalsUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0 || !pControl)
        return;
    CUIDataRegistry &registry = CUIDataRegistry::Get();
    CScoreUILocalPlayerData &player = g_ScoreManager._data._localPlayerData;
    const int *const medals[] = {&player._iMedalA, &player._iMedalB, &player._iMedalC, &player._iMedalD,
        &player._iReprimands};
    for (int i = 0; i < 5; i++)
        registry.UIRegisterInt(MEDAL_KEYS[i], medals[i]);
    registry.UIRegisterUnicodeString("ScoreMedalsPlayerName", player._playerName);
    CUIControl *pList = pControl->GetChild(1);
    pList->RemoveAllChildren();
    CUIControl *pattern = pControl->GetChild(0) ? pControl->GetChild(0)->GetChild(13) : nullptr;
    if (!player._pScoreTarget || !pattern)
        return;
    CScoreManager &scores = CScoreManager::Get();
    int count = 0;
    for (int i = 0; i < 32; i++)
        for (int n = 0; n < player._pScoreTarget->_featList[i]; n++, count++)
            AddFeat(pList, pattern, scores._featTable.GetFeatData(static_cast<unsigned char>(i)), "ScoreMedalVisible");
    for (const CRC ribbon : scores._cRibbonTable) {
        if (ribbon == CRC(0))
            continue;
        CUIControl *pItem = Clone<CUIControl>(pattern);
        CUIStaticTextControl *pText = static_cast<CUIStaticTextControl *>(pItem->GetChild(1));
        pText->_textKeyCRC = ribbon;
        CUIImageControl *pImage = static_cast<CUIImageControl *>(pItem->GetChild(0));
        ZeroVector3 pos = pImage->GetPosition();
        pos.x -= pText->GetWidth() * 0.5f + 5.0f;
        pImage->SetPosition(pos);
        pImage->SetTexture(CRC("SHL_Ribbon_01"));
        pItem->_visibleFlag = 1;
        pItem->SetVisibleCRC(CRC("ScoreMedalVisible"));
        pList->AddChild(pItem);
        count++;
    }
    if (count > 0)
        AsList(pList)->SetSelectedItem(0);
}

void ScoreOverviewUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    if (CScoreManager::Get()._bGameAborted)
        GameAbortUpdate(dt, pControl, bSelected, times);
    else
        ActualScoreOverviewUpdate(dt, pControl, bSelected, times);
}

void GameAbortUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (!pControl)
        return;
    CUIStaticTextControl *pText = static_cast<CUIStaticTextControl *>(pControl->GetChild(2)->GetChild(1));
    CUIPlayerManager &players = CUIPlayerManager::Get();
    pText->_textKeyCRC = CRC(players._bHasHostEnded ? "UI.Score.GameAbort.HostEnded" : "UI.Score.GameAbort.NoPlayers");
    players._bHasHostEnded = false;
}

void ActualScoreOverviewUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    CScoreManager &scores = CScoreManager::Get();
    scores.UpdateFeatData();
    g_ScoreManager.Init();
    g_ScoreManager.SetScoreOverViewHeading();
    globals.InitScorePlayerNames();
    if (!pControl)
        return;
    CUIControl *pHeading = pControl->GetChild(0) ? pControl->GetChild(0)->GetChild(0) : nullptr;
    if (pHeading && CCampaignManager::Get().IsVSMultiplayer())
        if (CFaction *pFaction = CFactionManager::Get().GetFaction(scores._cWinningFaction)) {
            ZeroColor color = pFaction->_Color;
            color.a = 0xff;
            pHeading->SetColor(color);
        }
    FillScoreList(static_cast<CUIMenu *>(pControl)->GetMenuItemList(),
            [](CUIControl *pItem, int faction, int player, int index, ZeroColor &color) {
                globals.SetPlayerPerformance(index, g_ScoreManager.GetPlayerPerformance(faction, player));
                ScoreText(pItem->GetChild(1), Key("ScorePerformance%d", index + 1), color);
                for (int medal = 0; medal < g_ScoreManager._medalCount; medal++) {
                    globals.SetPlayerMedal(index, medal, g_ScoreManager.GetPlayerMedal(faction, player, medal));
                    ScoreText(pItem->GetChild(medal + 2), Key("ScoreMedals%d_%d", medal, index + 1), color);
                }
                globals.SetPlayerRibbon(index, g_ScoreManager.GetPlayerRibbon(faction, player));
                ScoreText(pItem->GetChild(6), Key("ScoreRibbon%d", index + 1), color);
                globals.SetPlayerReprimand(index, g_ScoreManager.GetPlayerReprimand(faction, player));
                ScoreText(pItem->GetChild(7), Key("ScoreReprimand%d", index + 1), color);
            });
}

void ScorePerformanceUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0 || !pControl)
        return;
    FillScoreList(static_cast<CUIMenu *>(pControl)->GetMenuItemList(),
            [](CUIControl *pItem, int faction, int player, int index, ZeroColor &color) {
                static const struct {
                    const char *key;
                    wchar *(CUIScoreManager::*get)(int, int);
                    void (CUIGlobals::*set)(int, const wchar *);
                } COLUMNS[] = {
                    {"ScoreKills%d", &CUIScoreManager::GetPlayerKills, &CUIGlobals::SetPlayerKills},
                    {"ScoreCommand%d", &CUIScoreManager::GetPlayerCommand, &CUIGlobals::SetPlayerCommand},
                    {"ScoreCover%d", &CUIScoreManager::GetPlayerCover, &CUIGlobals::SetPlayerCover},
                    {"ScoreFire%d", &CUIScoreManager::GetPlayerFire, &CUIGlobals::SetPlayerFire},
                    {"ScoreTact%d", &CUIScoreManager::GetPlayerTact, &CUIGlobals::SetPlayerTact},
                    {"ScoreCollateral%d", &CUIScoreManager::GetPlayerCollateral, &CUIGlobals::SetPlayerCollateral},
                };
                int child = 1;
                for (const auto &column : COLUMNS) {
                    (globals.*column.set)(index, (g_ScoreManager.*column.get)(faction, player));
                    ScoreText(pItem->GetChild(child++), Key(column.key, index + 1), color);
                }
            });
}

void SpawnMapUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (!pControl)
        return;
    static local_players::PerPlayer<HUDRadar::CSpawnPoint *> lastSpawnPoint;
    HUDRadar::CSpawnPoint *pPoint = g_HUDRadar->GetSelectedSpawnPoint();
    if (times == 0 || *lastSpawnPoint != pPoint) {
        pControl->RemoveAllChildren();
        if (pPoint) {
            ZeroList<CSpawnMapCharacter> characters;
            g_HUDRadar->_spawnMapData.GetCharacterList(pPoint->_pSpawnMapNode, characters);
            const int count = characters.GetCount();
            ZeroVector3 pos = pControl->GetPosition();
            pos.x = 320.0f - static_cast<float>(count * 32) * 0.5f + 16.0f;
            pControl->SetPosition(pos);
            CUIControl *pattern = MenuPattern(pControl, 1);
            if (pattern) {
                for (auto it = characters.GetHead(); it.GetNode(); ++it) {
                    CUIControl *pItem = Clone<CUIControl>(pattern);
                    CUIImageControl *pImage = static_cast<CUIImageControl *>(pItem->GetChild(0));
                    if (!pImage) {
                        delete pItem;
                        break;
                    }
                    pImage->SetTexture(static_cast<CSoldierCore *>((*it)._pCore)->_cImageName);
                    pItem->_visibleFlag = 0;
                    pControl->AddChild(pItem);
                }
            }
        }
        *lastSpawnPoint = pPoint;
    }
    AsList(pControl)->SetSelectedItem(g_HUDRadar->_curCharacterSel);
}

void AnimationUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0)
        StartLoadingBar(true);
}

void MatchInit(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    CUIGameSettings::Get()._bNewGame = true;
    CUIPlayerManager::Get().SetMyFactionName(FACTION_CLEAR);
}

void MPJoiningMatchUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    MatchInit(dt, pControl, bSelected, times);
    StartLoadingBar(true);
}

void InitLobbyFactions(CUIControl *pControl) {
    if (!pControl)
        return;
    CCampaignManager &campaigns = CCampaignManager::Get();
    CUIPlayerManager &players = CUIPlayerManager::Get();
    if (CUIGameSettings::Get()._bNewGame) {
        CUIGameSettings::Get()._bNewGame = false;
        const CRC levelName = CNetState::Get()._crcLevel;
        const CRC campaignName = campaigns.GetCampaignFromLevel(levelName);
        CCampaign &campaign = campaigns.GetCampaign(campaignName);
        if (!CNetManager::Get()._isHost) {
            CSettings::Get().SetCurrentCampaign(campaignName);
            SelectLevel(levelName);
        }
        players.SetMyFactionName(FACTION_CLEAR);
        campaigns.InitLevelAnimations(&campaign, campaign.GetLevelIndex(levelName), true);
        g_SHLPlayerTicker._Queue.RemoveAll();
    }
    const CCampaign &campaign = campaigns.GetCampaign(CSettings::Get()._currentCampaign);
    const CamLevel &level = campaign.GetLevel(CSettings::Get()._currentLevel);
    CUIControl *pFirst = pControl->GetChild(0);
    CUIControl *pLast = pControl->GetChild(static_cast<int>(pControl->_ControlList.GetCount()) - 1);
    if (!pFirst || !pLast)
        return;
    CUIVariableTextControl *pattern = Clone<CUIVariableTextControl>(pFirst);
    CUIStaticTextControl *pReady = Clone<CUIStaticTextControl>(pLast);
    pControl->RemoveAllChildren();
    for (int i = 0; i < LOBBY_FACTIONS; i++) {
        const bool bSpectators = i >= level.count;
        CUIVariableTextControl *pName = Clone<CUIVariableTextControl>(pattern);
        pName->_bSelectable = true;
        globals.SetMPFaction(i, bSpectators ? LocationGetString("UI.Shell.MPFactionSelection.Spectator")
                                            : campaign.GetString(level.factions[i].displayName));
        SetKey(pName, Key("LobbyFaction%dName", i + 1));
        pName->_dataID = (bSpectators ? SPECTATOR_FACTION : level.factions[i].name).crc;
        ZeroColor color = bSpectators ? SpectatorColor() : FactionColor(level.factions[i], 0x8c);
        pName->SetColor(color);
        ZeroVector3 pos = pattern->GetPosition();
        pos.y += static_cast<float>(i * LOBBY_LINE);
        pName->SetPosition(pos);
        pControl->AddChild(pName);
        if (bSpectators)
            pName->SetVisibleCRC(CRC("LobbySpectatorFactionVisible"));
    }
    delete pattern;
    pControl->AddChild(pReady);
    AsList(pControl)->SetSelectedItem(0);
    CSlotManager::Get().Initialise(CSettings::Get()._currentLevel);
    players._bManualSlotSelection = CNetManager::Get()._game._bManualSlotSelection;
}

void MPLobbyFactionUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (!pControl)
        return;
    const CCampaign &campaign = CCampaignManager::Get().GetCampaign(CSettings::Get()._currentCampaign);
    const CamLevel &level = campaign.GetLevel(CSettings::Get()._currentLevel);
    CUIPlayerManager &players = CUIPlayerManager::Get();
    if (times == 0) {
        players._bUpdate = true;
        players.Update();
        InitLobbyFactions(pControl);
        const CRC mine = players.GetLocalPlayer()._factionName;
        if (mine == SPECTATOR_FACTION) {
            if (CNetState::Get().IsAllowSpectators())
                AsList(pControl)->SetSelectedItem(level.count);
        } else if (mine != FACTION_CLEAR) {
            AsList(pControl)->SetSelectedItem(level.GetFactionIndex(mine));
        }
        CUILeaderBoardManager &board = CUILeaderBoardManager::Get();
        board._campaignName = campaign._DisplayName;
        board._selectedLeaderBoardID = campaign._Levels->leaderboard;
    }
    const CRC mine = players.GetLocalPlayer()._factionName;
    const int lines = static_cast<int>(pControl->_ControlList.GetCount()) - 1;
    if (mine != FACTION_CLEAR)
        for (int i = 0; i < lines; i++) {
            CUIControl *pName = pControl->GetChild(i);
            const bool bMine = pName->_dataID == mine.crc &&
                    (mine != SPECTATOR_FACTION || players.IsSpectatorFactionMine(i - level.count));
            ZeroColor color = pName->_color;
            color.a = bMine ? 0xff : 0x8c;
            pName->SetColor(color);
        }
    CUIControl *pImages = MenuPattern(pControl, 7);
    for (int i = 0; pImages && i < LOBBY_SLOTS; i++)
        if (CUIControl *pImage = pImages->GetChild(i))
            static_cast<CUIImageControl *>(pImage)->SetTexture(CRC("SHL_BACKGROUND"));
    CUIControl *pNames = MenuPattern(pControl, 5);
    CUIControl *pStates = MenuPattern(pControl, 6);
    const int selected = AsList(pControl)->GetSelectedItemIndex();
    const CamFaction *pFaction = nullptr;
    if (selected < level.count)
        pFaction = &level.factions[selected];
    else if (selected == lines && mine != CRC(0xffffffff) && mine != SPECTATOR_FACTION && mine != FACTION_CLEAR)
        pFaction = &level.GetFaction(mine);
    if (pFaction) {
        for (int i = 0; i < pFaction->count; i++) {
            const CamSlot &slot = pFaction->slots[i];
            const unsigned char slotIndex = CSlotManager::Get().GetIndexFromCRC(slot.name);
            globals.SetMPSlot(i, campaign.GetString(slot.displayName));
            globals.SetMPSlotStatus(i, players.GetSlotStatus(slotIndex));
            ZeroColor color = FactionColor(*pFaction, players.IsSlotTakenByMe(slotIndex) ? 0xff : 0x8c);
            if (CUIControl *pImage = pImages ? pImages->GetChild(i) : nullptr) {
                static_cast<CUIImageControl *>(pImage)->SetTexture(slot.image);
                pImage->SetColor(color);
            }
            if (CUIControl *pName = pNames ? pNames->GetChild(i + 1) : nullptr)
                pName->SetColor(color);
            if (CUIControl *pState = pStates ? pStates->GetChild(i + 1) : nullptr) {
                ZeroColor state = players.IsSlotTaken(slotIndex) ? color : SpectatorColor();
                pState->SetColor(state);
            }
        }
    } else if (selected != lines) {  // on "ready" without a side the last ones stay
        for (int i = 0; i < LOBBY_SLOTS; i++) {
            globals.SetMPSlot(i, u"");
            globals.SetMPSlotStatus(i, u"");
            ZeroColor color = SpectatorColor();
            pNames->GetChild(i + 1)->SetColor(color);
            pStates->GetChild(i + 1)->SetColor(color);
        }
        globals.SetMPSlot(0, LocationGetString("UI.Shell.MPFactionSelection.Spectator"));
        globals.SetMPSlotStatus(0, players.GetSpectatorSlotStatus(selected - level.count));
    }
    players._bShowOptionalSlots = selected < level.count && HasOptionalSlots(level.factions[selected]);
}

void InitLobbySlots(CUIControl *pControl) {
    if (!pControl)
        return;
    const CCampaign &campaign = CCampaignManager::Get().GetCampaign(CSettings::Get()._currentCampaign);
    const CamLevel &level = campaign.GetLevel(CSettings::Get()._currentLevel);
    CUIPlayerManager &players = CUIPlayerManager::Get();
    const CamFaction &faction = level.GetFaction(players.GetLocalPlayer()._factionName);
    CUIControl *pFirst = pControl->GetChild(0);
    CUIControl *pLast = pControl->GetChild(static_cast<int>(pControl->_ControlList.GetCount()) - 1);
    if (!pFirst || !pLast)
        return;
    CUIVariableTextControl *pattern = Clone<CUIVariableTextControl>(pFirst);
    CUIStaticTextControl *pReady = Clone<CUIStaticTextControl>(pLast);
    pControl->RemoveAllChildren();
    for (int i = 0; i < faction.count; i++) {
        CUIVariableTextControl *pName = Clone<CUIVariableTextControl>(pattern);
        pName->_bSelectable = true;
        globals.SetMPSlot(i, campaign.GetString(faction.slots[i].displayName));
        SetKey(pName, Key("LobbySlot%dName", i + 1));
        ZeroVector3 pos = pattern->GetPosition();
        pos.y += static_cast<float>(i * LOBBY_LINE);
        pName->SetPosition(pos);
        ZeroColor color = FactionColor(faction, 0x8c);
        pName->SetColor(color);
        pControl->AddChild(pName);
    }
    delete pattern;
    pControl->AddChild(pReady);
    AsList(pControl)->SetSelectedItem(0);
    CUIControl *pFactions = MenuPattern(pControl, 4);
    for (int i = 1; i < static_cast<int>(pFactions->_ControlList.GetCount()); i++)
        pFactions->GetChild(i)->SetAlpha(0x8c);
    const int mine = level.GetFactionIndex(faction.name);
    for (int i = 0; i < LOBBY_FACTIONS; i++) {
        const bool bSpectators = i >= level.count;
        CUIControl *pName = pFactions->GetChild(i + 1);
        pName->_bSelectable = false;
        ZeroColor color = bSpectators ? SpectatorColor() : FactionColor(level.factions[i], i == mine ? 0xff : 0x8c);
        pName->SetColor(color);
        pName->SetVisibleCRC(CRC(bSpectators ? "LobbySpectatorFactionVisible" : "LobbyFactionVisible"));
        globals.SetMPFaction(i, bSpectators ? LocationGetString("UI.Shell.MPFactionSelection.Spectator")
                                            : campaign.GetString(level.factions[i].displayName));
    }
    CUIControl *pImages = MenuPattern(pControl, 7);
    CUIControl *pStates = MenuPattern(pControl, 6);
    for (int i = 0; i < LOBBY_SLOTS; i++) {
        CUIImageControl *pImage = static_cast<CUIImageControl *>(pImages->GetChild(i));
        if (i < faction.count && pImage) {
            const unsigned char slotIndex = CSlotManager::Get().GetIndexFromCRC(faction.slots[i].name);
            ZeroColor color = FactionColor(faction, players.IsSlotTakenByMe(slotIndex) ? 0xff : 0x8c);
            pImage->SetTexture(faction.slots[i].image);
            pImage->SetColor(color);
        } else if (pImage) {
            pImage->SetTexture(CRC("SHL_BACKGROUND"));
        }
        ZeroColor color = FactionColor(faction, 0x8c);
        pStates->GetChild(i + 1)->SetColor(color);
    }
}

void MPLobbySlotUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (!pControl)
        return;
    const CamLevel &level = CCampaignManager::Get().GetCampaign(CSettings::Get()._currentCampaign)
                                    .GetLevel(CSettings::Get()._currentLevel);
    if (times == 0)
        InitLobbySlots(pControl);
    CUIPlayerManager &players = CUIPlayerManager::Get();
    const CamFaction &faction = level.GetFaction(players.GetLocalPlayer()._factionName);
    if (players.GetLocalPlayer()._factionName != SPECTATOR_FACTION)
        for (int i = 0; i < faction.count; i++) {
            const unsigned char slotIndex = CSlotManager::Get().GetIndexFromCRC(faction.slots[i].name);
            globals.SetMPSlotStatus(i, players.GetSlotStatus(slotIndex));
            ZeroColor color = FactionColor(faction, players.IsSlotTakenByMe(slotIndex) ? 0xff : 0x8c);
            MenuPattern(pControl, 6)->GetChild(i + 1)->SetColor(color);
            pControl->GetChild(i)->SetColor(color);
        }
    players._bShowOptionalSlots = HasOptionalSlots(faction);
}

void MPLobbyBriefingUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    globals.SetMPBriefingUpdate();
    const CCampaign &campaign = CCampaignManager::Get().GetCampaign(CSettings::Get()._currentCampaign);
    const CamLevel &level = campaign.GetLevel(CSettings::Get()._currentLevel);
    const CRC factionName = campaign._bMultiplayer ? CUIPlayerManager::Get().GetLocalPlayer()._factionName
                                                   : level.GetSinglePlayerFaction().name;
    CUIControl *pLines = pControl->GetChild(1);
    pLines->RemoveAllChildren();
    CUIImageControl *pImage = static_cast<CUIImageControl *>(pControl->GetChild(0)->GetChild(3));
    CUIStaticTextControl *pattern = static_cast<CUIStaticTextControl *>(pControl->GetChild(2));
    if (factionName == FACTION_CLEAR || factionName == SPECTATOR_FACTION) {
        pImage->SetTexture(CRC("SHL_BACKGROUND"));
        return;
    }
    const CamFaction &faction = level.GetFaction(factionName);
    pImage->SetTexture(faction.briefingImage);
    const wchar *text = campaign.GetString(faction.briefingKey);
    const int length = str::Len(text);
    CUIFont *pFont = CUIFont::GetFont(pattern->_fontCRC);
    int lines = 0;
    for (int at = 0; at < length; lines++) {
        int offset = 0;
        int size = 0;
        int width = 0;
        pFont->WordWrap(text + at, offset, size, width, 250, false, length - at);
        CUIVariableTextControl *pLine = Clone<CUIVariableTextControl>(pattern);
        pLine->_visibleFlag = 1;
        pLine->SetVisibleCRC(CRC("LobbyBriefingLineVisible"));
        const CRC key = Key("BriefingTxt%d", lines + 1);
        CUIDataRegistry::Get().UIRegisterUnicodeString(key, text + at + offset);
        SetKey(pLine, key);
        pLine->_length = size;
        pLines->AddChild(pLine);
        at += std::max(offset + size, 1);
    }
    if (lines > 0)
        AsList(pLines)->SetSelectedItem(0);
}

void MPLobbySettingsUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0 || !pControl || !pControl->GetChild(0) || !pControl->GetChild(1))
        return;
    CUIControl *pFlagPattern = pControl->GetChild(0)->GetChild(4);
    CUIControl *pOptionPattern = pControl->GetChild(0)->GetChild(5);
    if (!pFlagPattern || !pOptionPattern)
        return;
    InitSettings(pControl->GetChild(1), pFlagPattern, pOptionPattern, true);
    AsList(pControl->GetChild(1))->SetSelectedItem(0);
}

void MPMatchSettingsUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0)
        InitSettings(pControl->GetChild(1), pControl->GetChild(0)->GetChild(2), pControl->GetChild(0)->GetChild(3), false);
}

void MPLobbySettingsComboUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (!bSelected || !CNetManager::Get()._isHost || !Accepted())
        return;
    if (bool *pFlag = CUIDataRegistry::Get().GetBool(CRC(pControl->_dataID)))
        *pFlag = !*pFlag;
    CNetState::Get().Update(NETSTATEEVENT_UPDATE, 0, nullptr);
}

void MPLobbySettingsSelectorUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (!bSelected || !CNetManager::Get()._isHost)
        return;
    const bool bLeft = CUIInputSystem::Get().QueryAndClearEvent(CUIInputSystem::eLeft);
    const bool bRight = CUIInputSystem::Get().QueryAndClearEvent(CUIInputSystem::eRight);
    if (!bLeft && !bRight)
        return;
    const CCampaign &campaign = CCampaignManager::Get().GetCampaign(CSettings::Get()._currentCampaign);
    const CamChapter &chapter = campaign._Chapters[0];
    for (int p = 0; p < chapter.paramCount; p++) {
        const CamParam &param = chapter.params[p];
        for (int i = 0; param.count > 1 && i < param.count; i++) {
            if (param.triggers[i] != CRC(pControl->_dataID))
                continue;
            const int next = (i + (bLeft ? param.count - 1 : 1)) % param.count;
            CShellVariableData variable;
            variable._triggerName = param.triggers[next];
            variable._bFlag = true;
            CUIGameSettings::Get().ReplaceShellVariable(CRC(pControl->_dataID), variable);
            CUIDataRegistry::Get().UIRegisterUnicodeString(
                    static_cast<CUIVariableTextControl *>(pControl)->_dataKeyCRC, campaign.GetString(param.keys[next]));
            pControl->_dataID = param.triggers[next].crc;
            static_cast<CUIVariableTextControl *>(pControl)->SetDataFromCRC();
            break;
        }
    }
    CNetState::Get().Update(NETSTATEEVENT_UPDATE, 0, nullptr);
}

void InitMPLobbyPriorityUpdate(CUIControl *pControl) {
    const CCampaign &campaign = CCampaignManager::Get().GetCampaign(CSettings::Get()._currentCampaign);
    const CamLevel &level = campaign.GetLevel(CSettings::Get()._currentLevel);
    const CUIGameSettings &game = CUIGameSettings::Get();
    if (!pControl || !pControl->_pParent || !pControl->_pParent->GetChild(0))
        return;
    CUIControl *pattern = MenuPattern(pControl, 2);
    CUIControl *pReady = MenuPattern(pControl, 3);
    if (!pattern || !pReady)
        return;
    const CamFaction &faction = level.GetFaction(game._factionPriorityCRC);
    ZeroColor color = FactionColor(faction, 0x8c);
    pControl->RemoveAllChildren();
    for (uint32_t i = 0; i < game._factionPriority._slotCount; i++) {
        CUIControl *pItem = Clone<CUIControl>(pattern);
        ZeroVector3 pos = pItem->GetPosition();
        pos.y += static_cast<float>(i) * yOffset;
        pItem->SetPosition(pos);
        pItem->_visibleFlag = 0;
        const CRC slot = game._factionPriority._slotCRC[i];
        const CRC key = Key("SlotPriorityName%d", static_cast<int>(i) + 1);
        CUIDataRegistry::Get().UIRegisterUnicodeString(key, campaign.GetString(level.GetSlotDisplayName(slot)));
        SetKey(pItem->GetChild(0), key);
        pItem->GetChild(0)->SetColor(color);
        pItem->GetChild(1)->GetChild(0)->SetColor(color);
        pItem->GetChild(2)->GetChild(0)->SetColor(color);
        pItem->_dataID = slot.crc;
        pControl->AddChild(pItem);
    }
    CUIStaticTextControl *pLast = Clone<CUIStaticTextControl>(pReady);
    pLast->_visibleFlag = 0;
    pControl->AddChild(pLast);
}

void MPLobbyPriorityUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0) {
        InitMPLobbyPriorityUpdate(pControl);
        if (pControl) {
            AsList(pControl)->SetSelectedItem(static_cast<int>(pControl->_ControlList.GetCount()) - 1);
            g_selectedPriority = AsList(pControl)->GetSelectedItemIndex();
        }
        return;
    }
    if (g_selectedPriority == -1)
        return;
    InitMPLobbyPriorityUpdate(pControl);
    AsList(pControl)->SetSelectedItem(g_selectedPriority);
    g_selectedPriority = -1;
    CUIPlayerManager::Get()._bPrioritiesChanged = true;
}

void MPLobbyPrioritySelectorUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (!bSelected)
        return;
    CFactionPriority &priority = CUIGameSettings::Get()._factionPriority;
    const bool bLeft = CUIInputSystem::Get().QueryAndClearEvent(CUIInputSystem::eLeft);
    const bool bRight = CUIInputSystem::Get().QueryAndClearEvent(CUIInputSystem::eRight);
    const int index = pControl->GetIndex();
    const int last = static_cast<int>(priority._slotCount) - 1;
    if (index < last) {
        SetKey(pControl->GetChild(1)->GetChild(0), Key("SlotPriorityName%d", last + 1));
        SetKey(pControl->GetChild(2)->GetChild(0), Key("SlotPriorityName%d", index + 2));
    }
    if ((!bLeft && !bRight) || index == last)
        return;
    g_selectedPriority = index;
    std::swap(priority._slotCRC[index], priority._slotCRC[bLeft ? last : index + 1]);
}

void MPLobbyPlayersListUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    const CCampaign &campaign = CCampaignManager::Get().GetCampaign(CSettings::Get()._currentCampaign);
    const CamLevel &level = campaign.GetLevel(CSettings::Get()._currentLevel);
    CUIPlayerManager &players = CUIPlayerManager::Get();
    CUIDataRegistry &registry = CUIDataRegistry::Get();
    for (unsigned int i = 0; i < players._playerCount; i++) {
        CUIPlayer &player = players.GetPlayer(i);
        // Every machine asks the server by itself; the answer comes while the lobby is open.
        if (CNetState::Get().IsSessionRunning())
            player._rank = CLiveManager::Get().GetPlayerRank(player._playerID, true);
        ZeroColor color = players.GetFactionColor(static_cast<int>(i));
        color.a = 0x8c;
        CUIControl *pItem = pControl->GetChild(static_cast<int>(i));
        const auto Show = [&](int child, const wchar *text) {
            CUIVariableTextControl *pText = static_cast<CUIVariableTextControl *>(pItem->GetChild(child));
            if (text)
                registry.UIRegisterUnicodeString(pText->_dataKeyCRC, text);
            pText->SetColor(color);
            pText->_bShadow = 1;
            return pText;
        };
        Show(0, player._playerName);
        const bool bNone = player._factionName == FACTION_CLEAR;
        const bool bSpectator = player._factionName == SPECTATOR_FACTION;
        Show(1, bNone ? nofaction
                        : bSpectator ? LocationGetString("UI.Shell.MPFactionSelection.Spectator")
                                     : campaign.GetString(level.GetFaction(player._factionName).displayName));
        int slot = 0;
        for (int s = 0; s < LOBBY_SLOTS; s++) {
            CUIImageControl *pImage = static_cast<CUIImageControl *>(pItem->GetChild(2)->GetChild(s));
            pImage->SetTexture(CRC("SHL_BACKGROUND"));
            pImage->SetColor(color);
        }
        for (int s = 0; !bNone && !bSpectator && s < LOBBY_SLOTS; s++)
            if (player._acquiredSlots[s] != 0xff)
                static_cast<CUIImageControl *>(pItem->GetChild(2)->GetChild(slot++))
                        ->SetTexture(level.GetSlotImage(CSlotManager::Get().GetCRCFromIndex(player._acquiredSlots[s])));
        CUIVariableTextControl *pRank = static_cast<CUIVariableTextControl *>(pItem->GetChild(3));
        const bool bRanked = player._rank != 0xffffffff;
        pRank->_datatype = bRanked ? eInt : eUnicodeString;
        if (bRanked)
            registry.UIRegisterInt(pRank->_dataKeyCRC, reinterpret_cast<const int *>(&player._rank));
        Show(3, bRanked ? nullptr : unknownRank);
        Show(4, LocationGetString(player._bIsReady ? "UI.Globals.Multiplayer.Ready"
                                                   : "UI.Globals.Multiplayer.Waiting"));
    }
}

void MPInGameLobbyUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0) {
        CReplaySaveManager::Get().InitReplayName();
        g_bReplayNameFirstTime = true;
    }
    EnableReplayItem(pControl,
            CReplayManager::Get()._pRecordData && CReplaySaveManager::Get()._replayTimer == 0);
    CCore *pCore = CHUDCmd::Get()._pViewedCore;
    if (pCore && pCore->_pActor && pCore->_pActor->GetVehiclePtr())
        g_HUDStateMachine->SetDefaultVehicleState();
    else
        g_HUDStateMachine->SetDefaultTeamState();
    CMenuSystem::Get().SetShellActive(CMenuSystem::Get()._bShellActive, true);
}

void LBCampaignSelectionUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    pControl->RemoveAllChildren();
    CUIControl *pattern = MenuPattern(pControl, 2);
    if (!pattern)
        return;
    const CCampaignManager &campaigns = CCampaignManager::Get();
    for (int i = 0; i < campaigns._campaignCount; i++) {
        const CCampaign &campaign = campaigns._campaigns[i];
        const CRC key = Key("LBCampaignName%d", i + 1);
        CUIDataRegistry::Get().UIRegisterUnicodeString(key, campaign.GetString(campaign._DisplayName));
        CUIVariableTextControl *pName = Clone<CUIVariableTextControl>(pattern);
        SetKey(pName, key);
        pName->_visibleFlag = 1;
        pName->SetVisibleCRC(CRC("LBCampaignVisible"));
        pControl->AddChild(pName);
    }
    AsList(pControl)->SetSelectedItem(0);
    CUILeaderBoardManager &board = CUILeaderBoardManager::Get();
    board._bIsInGameLobby = false;
    board._numEntries = 16;
    board._selectedPlayerIndex = 0;
    board._bResetToPivot = true;
    board._pivot = 0;
    board._leaderboardType = eLRanks;
    board._listType = eLTop;
    CLiveManager &live = CLiveManager::Get();
    live._LeaderboardRankStart = 1;
    live._bLeaderboardPivot = false;
    live._bFriendsLeaderboard = false;
    live._bLeaderboardInvalidate = true;
}

void Init(CUIControl *pControl) {
    pControl->RemoveAllChildren();
    CUIControl *pattern = MenuPattern(pControl, 4);
    CUIDataRegistry &registry = CUIDataRegistry::Get();
    CUILeaderBoardManager &board = CUILeaderBoardManager::Get();
    static const wchar rankStr[] = u"999+";
    int index = 1;
    for (auto it = board._playerList.GetHead(); it.GetNode(); ++it, ++index) {
        const CLBPlayer &player = **it;
        CUIControl *pItem = Clone<CUIControl>(pattern);
        const CRC name = Key("LBPlayerName%d", index);
        registry.UIRegisterUnicodeString(name, player._name);
        SetKey(pItem->GetChild(0), name);
        const CRC performance = Key("LBPlayerPerformance%d", index);
        registry.UIRegisterUnicodeString(performance, player._perf);
        SetKey(pItem->GetChild(1), performance);
        for (int medal = 0; medal < 4; medal++) {
            const CRC key = Key("LBPlayerMedal%d_%d", medal + 1, index);
            registry.UIRegisterInt(key, reinterpret_cast<const int *>(&player._medals[medal]));
            SetKey(pItem->GetChild(2)->GetChild(medal)->GetChild(0), key, eInt);
        }
        const CRC reprimands = Key("LBPlayerRreprimand%d", index);
        registry.UIRegisterInt(reprimands, reinterpret_cast<const int *>(&player._reprimands));
        SetKey(pItem->GetChild(3)->GetChild(0), reprimands, eInt);
        const CRC rank = Key("LBPlayerRank%d", index);
        if (player._rank < 1000)
            registry.UIRegisterInt(rank, reinterpret_cast<const int *>(&player._rank));
        else
            registry.UIRegisterUnicodeString(rank, rankStr);
        SetKey(pItem->GetChild(5), rank, player._rank < 1000 ? eInt : eUnicodeString);
        pItem->_visibleFlag = 1;
        pItem->SetVisibleCRC(CRC("LBDisplayListPlayerVisible"));
        pControl->AddChild(pItem);
    }
    AsList(pControl)->SetSelectedItem(static_cast<int>(board._selectedPlayerIndex - board._pivot));
}

void LBDisplayListUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CUILeaderBoardManager &board = CUILeaderBoardManager::Get();
    if (times == 0) {
        const CCampaign &campaign = CCampaignManager::Get().GetCampaign(board._campaignName);
        CUIDataRegistry::Get().UIRegisterUnicodeString("LeaderBoardCampaignName", campaign.GetString(campaign._DisplayName));
    }
    if (times == 0 || (board._leaderboardType == eLFriends && board._bNeedsUpdate)) {
        board.UpdatePlayers();
        Init(pControl);
    }
    board._bNeedsUpdate = false;
    uint32_t item = static_cast<uint32_t>(AsList(pControl)->GetSelectedItemIndex());
    bool bMoved = false;
    if (CUIInputSystem::Get().QueryAndClearEvent(CUIInputSystem::eDown))
        bMoved = board.MoveDown(item);
    else if (CUIInputSystem::Get().QueryAndClearEvent(CUIInputSystem::eUp))
        bMoved = board.MoveUp(item);
    if (bMoved)
        AsList(pControl)->SetSelectedItem(static_cast<int>(item));
    globals.SetLeaderBoardHeading(0, 0);  // the arguments are not used
}

void LBPlayerInfoUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0 || !pControl)
        return;
    CUILeaderBoardManager &board = CUILeaderBoardManager::Get();
    CUIDataRegistry &registry = CUIDataRegistry::Get();
    if (board._bIsInGameLobby) {
        board.UpdatePlayers();
        if (board._playerCount == 0) {
            registry.UIRegisterUnicodeString("LBPlayerInfoHeading", u"");
            return;
        }
    }
    const CLBPlayer &player = board.GetPlayer(board._bIsInGameLobby ? 0 : board._selectedPlayerIndex - board._pivot);
    registry.UIRegisterUnicodeString("LBPlayerInfoHeading", player._name);
    registry.UIRegisterUnicodeString("LBPlayerInfoFootnote", player._perf);
    for (int medal = 0; medal < 4; medal++)
        registry.UIRegisterInt(Key("LBPlayerInfoCampaignMedal%d", medal + 1),
                reinterpret_cast<const int *>(&player._medals[medal]));
    registry.UIRegisterInt("LBPlayerInfoCampaignReprimands", reinterpret_cast<const int *>(&player._reprimands));
    registry.UIRegisterInt("LBPlayerInfoMissionReprimands", reinterpret_cast<const int *>(&player._reprimands));
    CUIControl *pList = pControl->GetChild(1);
    pList->RemoveAllChildren();
    CUIControl *pattern = pControl->GetChild(0) ? pControl->GetChild(0)->GetChild(6) : nullptr;
    if (!pattern)
        return;
    CFeatTable &table = CScoreManager::Get()._featTable;
    table.Initialize();
    for (uint32_t i = 0; i < player._featCount; i++)
        AddFeat(pList, pattern, table.GetFeatData(static_cast<unsigned char>(player._feats[i])), "LBFeatVisible");
    if (player._featCount > 0)
        AsList(pList)->SetSelectedItem(0);
}

void LBFilterUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CUILeaderBoardManager &board = CUILeaderBoardManager::Get();
    const int selected = AsList(pControl)->GetSelectedItemIndex();
    if (selected == 2 || selected == 3)
        AsList(pControl)->SetSelectedItem(7);
    pControl->GetChild(2)->SetAlpha(0);
    pControl->GetChild(3)->SetAlpha(0);
    pControl->GetChild(7)->SetAlpha(0x8c);
    const bool bRanks = board._leaderboardType == eLRanks;
    pControl->GetChild(0)->SetAlpha(bRanks ? 0xff : 0x8c);
    pControl->GetChild(1)->SetAlpha(bRanks ? 0x8c : 0xff);
    CUIControl *pTop = pControl->GetChild(4);
    CUIControl *pNearest = pControl->GetChild(5);
    CUIControl *pBottom = pControl->GetChild(6);
    pTop->SetAlpha(0x8c);
    pNearest->SetAlpha(0x8c);
    pBottom->SetAlpha(0x8c);
    board.SetMyRank();
    pNearest->_bSelectable = board._myRank != -1;
    if (board._myRank == -1)
        pNearest->SetAlpha(0x28);
    if (board._listType == eLTop)
        pTop->SetAlpha(0xff);
    else if (board._listType == eLNearest)
        pNearest->SetAlpha(0xff);
    else if (board._listType == eLBottom)
        pBottom->SetAlpha(0xff);
}

void FriendsListUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    globals.InitPlayerNames();
    pControl->RemoveAllChildren();
    CLiveManager &live = CLiveManager::Get();
    const _XONLINE_FRIEND *pFriends = live.GetFriends()._friendsArray;
    const uint32_t count = live.GetFriendsCount();
    if (times == 0 && count) {
        str::Copy(globals._selectedFriend, pFriends[0].szGamertag, kNameSize);
        globals._selectedFriendIndex = 0;
    }
    const uint32_t first = static_cast<uint32_t>(std::max(globals._selectedFriendIndex - 9, 0));
    uint32_t selected = 0;
    CUIControl *pattern = MenuPattern(pControl, 4);
    int line = 0;
    for (uint32_t i = 0; pattern && i < count; i++) {
        const _XONLINE_FRIEND &entry = pFriends[std::min(i, 99u)];
        CUIControl *pItem = Clone<CUIControl>(pattern);
        if (i < first) {
            SetKey(pItem->GetChild(0), CRC());
        } else {
            globals.SetFriendName(line, entry.szGamertag);
            SetKey(pItem->GetChild(0), Key("Friend%d", ++line));
        }
        pItem->_visibleFlag = 1;
        pItem->SetVisibleCRC(CRC("FriendVisible"));
        pControl->AddChild(pItem);
        if (times != 0 && str::CompareNoCase(globals._selectedFriend, entry.szGamertag) == 0)
            selected = i;
    }
    if (pControl->_ControlList.GetCount() == 0)
        return;
    AsList(pControl)->SetSelectedItem(static_cast<int>(selected));
    const uint32_t index = static_cast<uint32_t>(AsList(pControl)->GetSelectedItemIndex());
    ShowFriendState(index);
}

void FriendsActionUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CUIControl *pSelected = times != 0 ? pControl->GetChild(AsList(pControl)->GetSelectedItemIndex()) : nullptr;
    if (!pSelected || !pSelected->Visible(0, true))
        AsList(pControl)->SetFirstVisibleSelected();
    const CLiveManager &live = CLiveManager::Get();
    ShowFriendState(live.GetFriendIndex(globals._selectedFriendUserID));
    if (live._Messages._ReceiveMessageState == 1)
        globals.SetFriendState(reinterpret_cast<const wchar *>(live._Messages._wszMessage));
}

void FriendsRemoveConfirmUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0)
        globals.SetFriendRemoveMsg();
}

void FriendsBlockConfirmUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0)
        globals.SetFriendBlockMsg();
}

void MPCampaignSelectionUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    CCampaignManager &campaigns = CCampaignManager::Get();
    globals.InitMPCampaigns();
    campaigns._bCampaignLoadingFlag = false;
    for (int i = 0; i < campaigns.GetMultiplayerCampaignCount(); i++)
        globals.SetMPCampaign(i, campaigns.GetVersusCampaign(i).GetDisplayName());
}

void MPCampaignSelectorUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (!Accepted())
        return;
    CCampaignManager &campaigns = CCampaignManager::Get();
    if (pControl) {
        const CCampaign &campaign = campaigns.GetVersusCampaign(AsList(pControl)->GetSelectedItemIndex());
        CSettings::Get().SetCurrentCampaign(campaign._DisplayName);
        SelectLevel(campaign._Levels->displayName);
    }
    SetNetLevel(CSettings::Get()._currentCampaign);
    campaigns._bCampaignLoadingFlag = true;
}

void SessionInfoUpdate() {
    CUIPlayerManager &players = CUIPlayerManager::Get();
    globals.InitMultiPlayerInfo();
    for (unsigned int i = 0; i < players._playerCount; i++)
        globals.SetMultiPlayerInfo(static_cast<int>(i), players.GetPlayer(i).GetPlayerName());
}

// The games a search has found, a line for each. The line they are made after stands beside the list.
void ListGames(CUIControl *pControl, int patternIndex, unsigned int times) {
    if (times == 0)
        globals._lastSelectedOptimatchIndex = 0;
    CUIControl *pattern = pControl && pControl->_pParent ? pControl->_pParent->GetChild(patternIndex) : nullptr;
    if (!pattern)
        return;
    pControl->RemoveAllChildren();
    const CNetGameSearch *pSearch = static_cast<const CNetGameSearch *>(CNetState::Get()._Flow->_pData);
    if (!pSearch)
        return;
    static const char *const QUALITY[] = {
        nullptr, "UI.Shell.XBox.OptimatchSettings.Poor", "UI.Shell.XBox.OptimatchSettings.Fair",
        "UI.Shell.XBox.OptimatchSettings.Good", "UI.Shell.XBox.OptimatchSettings.Great",
    };
    const int count = static_cast<int>(std::min(pSearch->_Count, 16u));
    for (int i = 0; i < count; i++) {
        const CNetGameSearchResult &game = pSearch->_Result[i];
        CCampaignManager &campaigns = CCampaignManager::Get();
        const bool bKnown = game._crcLevel != CRC();
        const wchar *level = bKnown
                ? campaigns.GetCampaign(campaigns.GetCampaignFromLevel(game._crcLevel)).GetString(game._crcLevel)
                : u"?";
        const std::u16string_view quality = game._Quality == eConnectionQuality_Any ? u"" : LocationGetString(QUALITY[game._Quality]);
        globals.SetOptiMatchGameInfo(i, game._wszGameName, level, game._NumPlayers, game._MaxPlayers,
                fsw::warriorspy::marked(game._sure, quality).c_str());
        CUIControl *pItem = Clone<CUIControl>(pattern);
        pItem->_bSelectable = true;
        pItem->_visibleFlag = 1;
        pItem->SetVisibleCRC(CRC("OptimatchVisible"));
        SetKey(pItem->GetChild(0), Key("OptiMatch%d", i + 1));
        SetKey(pItem->GetChild(1), Key("OPPlayerCount%d", i + 1), eInt);
        SetKey(pItem->GetChild(2), Key("OPSlotCount%d", i + 1), eInt);
        SetKey(pItem->GetChild(3), Key("OPQuality%d", i + 1));
        SetKey(pItem->GetChild(4), Key("OPLevelName%d", i + 1));
        pControl->AddChild(pItem);
    }
    // The one chosen may be the last one and have gone.
    if (count)
        AsList(pControl)->SetSelectedItem(std::clamp(static_cast<int>(globals._lastSelectedOptimatchIndex), 0, count - 1));
}

void MPOptiMatchListUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    ListGames(pControl, 1, times);
}

void MPPlayerInfoUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    SessionInfoUpdate();
    CUIPlayerManager &players = CUIPlayerManager::Get();
    for (unsigned int i = 0; i < players._playerCount; i++) {
        ZeroColor color = players.GetFactionColor(static_cast<int>(i));
        CUIControl *pItem = pControl->GetChild(static_cast<int>(i));
        for (int c = 0; c < 6; c++)
            pItem->GetChild(c)->SetColor(color);
    }
}

void MPPlayerSlotUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    CUIPlayerManager &players = CUIPlayerManager::Get();
    CUIControl *pList = pControl->_pParent->_pParent;
    const unsigned int index = pList ? pList->GetIndexOfChild(pControl->_pParent) : 0xffffffff;
    if (index >= players._playerCount || players.GetPlayer(index)._slotCount == 0)
        return;
    CUIPlayer &player = players.GetPlayer(index);
    CRC image("SHL_BACKGROUND");
    const CamFaction &faction = CCampaignManager::Get().GetCampaign(CSettings::Get()._currentCampaign)
                                        .GetLevel(CSettings::Get()._currentLevel)
                                        .GetFaction(player._factionName);
    const int slot = pControl->GetIndex() - 1;
    if (slot < player._slotCount) {
        const CRC name = CSlotManager::Get().GetCRCFromIndex(player.GetAcquiredSlot(slot));
        for (int i = 0; i < faction.count; i++)
            if (faction.slots[i].name == name) {
                if (faction.slots[i].image.crc)
                    image = faction.slots[i].image;
                break;
            }
    }
    static_cast<CUIImageControl *>(pControl)->SetTexture(image);
}

void RecentPlayersListUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    globals.InitPlayerNames();
    CUIRecentPlayerManager &recent = CUIRecentPlayerManager::Get();
    for (int i = 0; i < recent._playerCount; i++)
        globals.SetPlayerName(i, recent._players[i]._szGamertag);
    if (times == 0 && recent._playerCount > 0 && pControl)
        AsList(pControl)->SetSelectedItem(0);
}

void RecentPlayerActionUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (!pControl)
        return;
    const CUIRecentPlayerManager &recent = CUIRecentPlayerManager::Get();
    globals.SetFriendName(recent._players[recent._currentIndex]._szGamertag);
    // the first two items take turns: when one of them goes, the other one is selected
    const int selected = AsList(pControl)->GetSelectedItemIndex();
    if (selected != 0 && selected != 1)
        return;
    if (pControl->GetChild(selected)->Visible(0, true))
        return;
    AsList(pControl)->SetSelectedItem(pControl->GetChild(1 - selected)->Visible(0, true) ? 1 - selected : 3);
}

void PauseMenuUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0) {
        CReplaySaveManager::Get().InitReplayName();
        g_bReplayNameFirstTime = true;
    }
    if (CNetState::Get()._Flow->_State != NETSTATE_SINGLEPLAYERPAUSEMENU)
        return;
    const CSettings &settings = CSettings::Get();
    bool bCanSave = CReplayManager::Get()._pRecordData && CReplaySaveManager::Get()._replayTimer == 0;
    const CCampaign &campaign = CCampaignManager::Get().GetCampaign(settings._currentCampaign);
    if (!campaign._bMultiplayer && (campaign.GetLevel(settings._currentLevel).flags & CamLevel::FLAG_NOCOOP))
        bCanSave = false;
    EnableReplayItem(pControl, bCanSave);
    g_HUDStateMachine->SetDefaultState();
    CMenuSystem::Get().SetShellActive(CMenuSystem::Get()._bShellActive, true);
}

void MPLostHostUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0)
        static_cast<CUIStaticTextControl *>(pControl)->_textKeyCRC = CRC(CNetState::Get()._bKicked
                        ? "UI.Shell.MPLostHost.KickedByHost"
                        : CNetState::Get()._bSaveUnusable ? "ui.port.net.save"
                        : CNetState::Get()._bDiffered ? "ui.port.net.differs"
                        : "UI.Shell.MPLostHost.Heading");
}

void GameLobbyMessageUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    static bool bLockedGame;
    if (times == 0) {
        bLockedGame = CNetState::Get()._uNumGamesPlayed >= 2 && !((CLiveManager::Get()._stateFlags >> 4) & 1);
        if (!bLockedGame)
            static_cast<CUIStaticTextControl *>(pControl)->_textKeyCRC = CRC("UI.Shell.MPGameLobby.WaitForClientMsg");
    }
    if (bLockedGame)
        static_cast<CUIStaticTextControl *>(pControl)->_textKeyCRC = CRC(
                CNetState::Get()._uNumPlayers > 1 && CUIPlayerManager::Get().IsSelectionComplete()
                        ? "UI.Shell.MPLobby.WaitingforPlayersToReJoin"
                        : "UI.Shell.MPLobby.NeedtoGoBack");
}

void ShellFadeOutUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    pControl->SetAlpha(static_cast<unsigned char>(pControl->_color.a - static_cast<int>(static_cast<float>(dt) * -0.17f)));
}

}  // namespace fswth
