#include "fswth/ui/menueffects/CLegendsUI.h"

#include <algorithm>

#include "fswth/ai/actors/CAITeam.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/HUDRadar.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetService.h"
#include "fswth/network/CNetState.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/menusystem/CStateUpdate.h"

namespace fswth {

local_players::PerShell<Legends> g_Legends;
CRC s_AcceptTextCRC("UI.Legends.Accept");
CRC s_ProceedTextCRC("UI.Legends.Proceed");
CRC s_SelectTextCRC("UI.Legends.Select");
CRC s_BackTextCRC("UI.Legends.Back");
CRC s_DeleteTextCRC("UI.Legends.Delete");
CRC s_FriendsTextCRC("UI.Legends.Friends");
CRC s_RestoreTextCRC("UI.Legends.RestoreDefaults");
CRC s_RecordCRC("UI.Legends.Record");
CRC s_PrioritiesCRC("UI.Legends.Priorities");
CRC s_SelectSlotCRC("UI.Legends.SelectSlot");
CRC s_SelectFactionCRC("UI.Legends.SelectFaction");
CRC s_ObjectivesCRC("UI.Legends.Objectives");
CRC s_ReportingCRC("UI.Legends.Reporting");
CRC s_FilterCRC("UI.Legends.Filter");
CRC s_InfoCRC("UI.Legends.Info");
CRC s_VoiceMsgCRC("UI.Legends.VoiceMsg");
CRC s_RecentPlayersCRC("UI.Legends.RecentPlayers");
CRC s_RFriendsTextCRC("UI.Legends.RFriends");
CRC s_MoveMapTextCRC("UI.Legends.MoveMap");
CRC s_ZoomTextCRC("UI.Legends.Zoom");
CRC s_SelectTeamTextCRC("UI.Legends.SelectTeam");
CRC s_SelectSpawnTextCRC("UI.Legends.SelectSpawn");
CRC s_SelectSpawnCharacterTextCRC("UI.Legends.SelectSpawnCharacter");
CRC s_PlayerInfoCRC("UI.Legends.PlayerInfo");
CRC s_RefreshTextCRC("UI.Legends.Refresh");
CRC s_SelectSlotsTextCRC("UI.Legends.SelectSlots");
CRC s_BackToFactionCRC("UI.Legends.BackToFaction");
CRC g_ProceedVisibleCRC("ProceedVisible");
CRC g_AcceptVisibleCRC("AcceptVisible");
CRC g_BackVisibleCRC("BackVisible");
CRC g_DeleteVisibleCRC("DeleteVisible");
CRC FriendLegendVisibleCRC("FriendLegendVisible");
CRC g_SelectVisibleCRC("SelectVisible");
CRC g_RestoreVisibleCRC("RestoreVisible");
CRC g_RecordVisibleCRC("RecordVisible");
CRC g_PrioritiesVisibleCRC("PrioritiesVisible");
CRC g_SelectSlotVisibleCRC("SelectSlotVisible");
CRC g_SelectFactionVisibleCRC("SelectFactionVisible");
CRC g_ObjectivesVisibleCRC("ObjectivesVisible");
CRC g_ReportingLegendVisibleCRC("ReportingLegendVisible");
CRC g_FilterVisibleCRC("FilterLegendVisible");
CRC g_InfoVisibleCRC("InfoLegendVisible");
CRC g_VoiceMsgVisibleCRC("VoiceMsgVisible");
CRC g_RecentPlayersVisibleCRC("RecentPlayersVisible");
CRC g_RFriendsCRC("RFriendsVisible");
CRC g_MoveMapVisibleCRC("MoveMapVisible");
CRC g_ZoomVisibleCRC("ZoomVisible");
CRC g_SelectTeamVisibleCRC("SelectTeamVisible");
CRC g_SelectSpawnVisibleCRC("SelectSpawnVisible");
CRC g_SelectSpawnCharacterVisibleCRC("SelectSpawnCharacterVisible");
CRC g_PlayerInfoVisibleCRC("PlayerInfoVisible");
CRC g_RefreshVisibleCRC("RefreshVisible");
CRC g_SelectSlotsVisibleCRC("SelectSlotsVisible");
CRC s_FontCRC("Console");
[[maybe_unused]] static ZeroVector3 pos[6][6] = {{ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f),
        ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f),
        ZeroVector3(0.0f, 0.0f, 0.0f)}, {ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f),
        ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f),
        ZeroVector3(0.0f, 0.0f, 0.0f)}, {ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f),
        ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f),
        ZeroVector3(0.0f, 0.0f, 0.0f)}, {ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f),
        ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f),
        ZeroVector3(0.0f, 0.0f, 0.0f)}, {ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f),
        ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f),
        ZeroVector3(0.0f, 0.0f, 0.0f)}, {ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f),
        ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f),
        ZeroVector3(0.0f, 0.0f, 0.0f)}};
CUIDataRegistryObj g_RegistryProceedVisible("ProceedVisible", reinterpret_cast<void *>(ProceedVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryAcceptVisible("AcceptVisible", reinterpret_cast<void *>(AcceptVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryBackVisible("BackVisible", reinterpret_cast<void *>(BackVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryDeleteVisible("DeleteVisible", reinterpret_cast<void *>(DeleteVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFriendLegendVisible("FriendLegendVisible",
        reinterpret_cast<void *>(FriendLegendVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySelectVisible("SelectVisible", reinterpret_cast<void *>(SelectVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRestoreVisible("RestoreVisible", reinterpret_cast<void *>(RestoreVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRecordVisible("RecordVisible", reinterpret_cast<void *>(RecordVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryPrioritiesVisible("PrioritiesVisible", reinterpret_cast<void *>(PrioritiesVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySelectSlotVisible("SelectSlotVisible", reinterpret_cast<void *>(SelectSlotVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySelectFactionVisible("SelectFactionVisible",
        reinterpret_cast<void *>(SelectFactionVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryObjectivesVisible("ObjectivesVisible", reinterpret_cast<void *>(ObjectivesVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryReportingLegendVisible("ReportingLegendVisible",
        reinterpret_cast<void *>(ReportingLegendVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryFilterLegendVisible("FilterLegendVisible",
        reinterpret_cast<void *>(FilterLegendVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryInfoLegendVisible("InfoLegendVisible", reinterpret_cast<void *>(InfoLegendVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryVoiceMsgVisible("VoiceMsgVisible", reinterpret_cast<void *>(VoiceMsgVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRecentPlayersVisible("RecentPlayersVisible",
        reinterpret_cast<void *>(RecentPlayersVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRFriendsVisible("RFriendsVisible", reinterpret_cast<void *>(RFriendsVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryMoveMapVisible("MoveMapVisible", reinterpret_cast<void *>(MoveMapVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryZoomVisible("ZoomVisible", reinterpret_cast<void *>(ZoomVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryPlayerInfoVisible("PlayerInfoVisible", reinterpret_cast<void *>(PlayerInfoVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySelectTeamVisible("SelectTeamVisible", reinterpret_cast<void *>(SelectTeamVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySelectSpawnVisible("SelectSpawnVisible", reinterpret_cast<void *>(SelectSpawnVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySelectSpawnCharacterVisible("SelectSpawnCharacterVisible",
        reinterpret_cast<void *>(SelectSpawnCharacterVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRefreshVisible("RefreshVisible", reinterpret_cast<void *>(RefreshVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistrySelectSlotsVisible("SelectSlotsVisible", reinterpret_cast<void *>(SelectSlotsVisible),
        eRegVisibleFunction);

// One text of the bar at the bottom; LegendUpdate places it.
static CUIStaticTextControl *CreateText(CRC text, CRC visible) {
    auto *pText = new CUIStaticTextControl;
    ZeroVector3 position(0.0f, 0.0f, 0.0f);
    pText->SetPosition(position);
    pText->_horizJustification = 0;
    pText->_vertJustification = 0;
    pText->_textKeyCRC = text;
    pText->_fontCRC = s_FontCRC;
    pText->_visibleFlag = 1;
    pText->SetVisibleCRC(visible);
    ZeroColor color(0xff, 0xff, 0xff, 0x8c);
    pText->SetColor(color);
    return pText;
}

static void Place(CUIStaticTextControl *pText, ZeroVector3 &position, unsigned char justification) {
    pText->SetPosition(position);
    pText->_horizJustification = justification;
}

static TLegendType GetLegend() {
    return CStateUpdate::Get()._legends[CNetState::Get().GetState()];
}

static bool IsLegend(std::initializer_list<TLegendType> legends) {
    return std::find(legends.begin(), legends.end(), GetLegend()) != legends.end();
}

static bool IsLoggedIn() {
    return CNetService::Get().IsLoggedIn();
}

// Whether the viewed soldier's team sees its map
static bool IsMapShown() {
    CCore *pCore = CHUDCmd::Get()._pViewedCore;
    CAITeam *pTeam = pCore && pCore->_pActor ? pCore->_pActor->GetTeam() : nullptr;
    CAITeam *pRoot = pTeam ? pTeam->GetRoot() : nullptr;
    return pRoot && (pRoot->_pHUDTeamData->_GPS._Vis._Flags & 2);
}

void CLegendsUI::Init() {
    Cleanup();
    g_Legends->LegendControl = new CUIControl;
    CreateTexts();
    static const float places[6][6][2] = {
        {{580.0f, 430.0f}},
        {{60.0f, 430.0f}, {580.0f, 430.0f}},
        {{60.0f, 430.0f}, {320.0f, 430.0f}, {580.0f, 430.0f}},
        {{60.0f, 430.0f}, {240.0f, 430.0f}, {365.0f, 430.0f}, {580.0f, 430.0f}},
        {{60.0f, 430.0f}, {320.0f, 430.0f}, {580.0f, 430.0f}, {60.0f, 400.0f}, {580.0f, 400.0f}},
        {{60.0f, 430.0f}, {320.0f, 430.0f}, {580.0f, 430.0f}, {60.0f, 390.0f}, {320.0f, 390.0f}, {580.0f, 390.0f}},
    };
    for (int count = 0; count < 6; count++)
        for (int i = 0; i <= count; i++)
            pos[count][i] = ZeroVector3(places[count][i][0], places[count][i][1], 0.0f);
    CUIStaticTextControl *const texts[] = {
        g_Legends->AcceptText, g_Legends->ProceedText, g_Legends->BackText, g_Legends->DeleteText, g_Legends->FriendsText, g_Legends->SelectText, g_Legends->RestoreText,
        g_Legends->RecordText, g_Legends->PrioritiesText, g_Legends->SelectSlotText, g_Legends->SelectFactionText, g_Legends->ObjectivesText,
        g_Legends->ReportingText, g_Legends->FilterText, g_Legends->InfoText, g_Legends->VoiceMsgText, g_Legends->RecentPlayersText, g_Legends->RFriendsText,
        g_Legends->MoveMapText, g_Legends->ZoomText, g_Legends->SelectTeamText, g_Legends->SelectSpawnText, g_Legends->SelectSpawnCharacterText,
        g_Legends->PlayerInfoText, g_Legends->RefreshText, g_Legends->SelectSlotsText,
        g_Legends->CloudUploadText, g_Legends->CloudDownloadText,
    };
    for (CUIStaticTextControl *pText : texts)
        g_Legends->LegendControl->AddChild(pText);
}

void CLegendsUI::CreateTexts() {
    g_Legends->AcceptText = CreateText(s_AcceptTextCRC, g_AcceptVisibleCRC);
    g_Legends->ProceedText = CreateText(s_ProceedTextCRC, g_ProceedVisibleCRC);
    g_Legends->SelectText = CreateText(s_SelectTextCRC, g_SelectVisibleCRC);
    g_Legends->BackText = CreateText(s_BackTextCRC, g_BackVisibleCRC);
    g_Legends->DeleteText = CreateText(s_DeleteTextCRC, g_DeleteVisibleCRC);
    g_Legends->FriendsText = CreateText(s_FriendsTextCRC, FriendLegendVisibleCRC);
    g_Legends->RestoreText = CreateText(s_RestoreTextCRC, g_RestoreVisibleCRC);
    g_Legends->RecordText = CreateText(s_RecordCRC, g_RecordVisibleCRC);
    g_Legends->PrioritiesText = CreateText(s_PrioritiesCRC, g_PrioritiesVisibleCRC);
    g_Legends->SelectSlotText = CreateText(s_SelectSlotCRC, g_SelectSlotVisibleCRC);
    g_Legends->SelectFactionText = CreateText(s_SelectFactionCRC, g_SelectFactionVisibleCRC);
    g_Legends->SelectSlotsText = CreateText(s_SelectSlotsTextCRC, g_SelectSlotsVisibleCRC);
    g_Legends->ObjectivesText = CreateText(s_ObjectivesCRC, g_ObjectivesVisibleCRC);
    g_Legends->ReportingText = CreateText(s_ReportingCRC, g_ReportingLegendVisibleCRC);
    g_Legends->FilterText = CreateText(s_FilterCRC, g_FilterVisibleCRC);
    g_Legends->InfoText = CreateText(s_InfoCRC, g_InfoVisibleCRC);
    g_Legends->VoiceMsgText = CreateText(s_VoiceMsgCRC, g_VoiceMsgVisibleCRC);
    g_Legends->RecentPlayersText = CreateText(s_RecentPlayersCRC, g_RecentPlayersVisibleCRC);
    g_Legends->RFriendsText = CreateText(s_RFriendsTextCRC, g_RFriendsCRC);
    g_Legends->MoveMapText = CreateText(s_MoveMapTextCRC, g_MoveMapVisibleCRC);
    g_Legends->ZoomText = CreateText(s_ZoomTextCRC, g_ZoomVisibleCRC);
    g_Legends->SelectTeamText = CreateText(s_SelectTeamTextCRC, g_SelectTeamVisibleCRC);
    g_Legends->SelectSpawnText = CreateText(s_SelectSpawnTextCRC, g_SelectSpawnVisibleCRC);
    g_Legends->SelectSpawnText->_bTextWrap = true;
    g_Legends->SelectSpawnText->_maxPixelsOnALine = 1000;
    g_Legends->SelectSpawnCharacterText = CreateText(s_SelectSpawnCharacterTextCRC, g_SelectSpawnCharacterVisibleCRC);
    g_Legends->SelectSpawnCharacterText->_bTextWrap = true;
    g_Legends->SelectSpawnCharacterText->_maxPixelsOnALine = 1000;
    g_Legends->PlayerInfoText = CreateText(s_PlayerInfoCRC, g_PlayerInfoVisibleCRC);
    g_Legends->RefreshText = CreateText(s_RefreshTextCRC, g_RefreshVisibleCRC);
    g_Legends->CloudUploadText = CreateText(CRC("ui.port.cloud.legendupload"), CRC("none"));
    g_Legends->CloudUploadText->SetVisibleCallback(CloudUploadVisible);
    g_Legends->CloudDownloadText = CreateText(CRC("ui.port.cloud.legenddownload"), CRC("none"));
    g_Legends->CloudDownloadText->SetVisibleCallback(CloudDownloadVisible);
}

void CLegendsUI::Cleanup() {
    delete g_Legends->LegendControl;
    g_Legends->LegendControl = nullptr;
}

void CLegendsUI::UpdateHeirarchy(unsigned int dt, const ZeroMatrix &parentMatrix, float currentChildOffset, bool bCallBack) {
    LegendUpdate();
    g_Legends->LegendControl->UpdateHeirarchy(dt, parentMatrix, 0.0f, bCallBack);
}

void CLegendsUI::Render(ZeroCamera *pCam, ZeroMatrix &mat) {
    g_Legends->LegendControl->RenderHeirarchy(pCam, false);
}

void LegendUpdate() {
    Place(g_Legends->CloudUploadText, pos[5][3], 1);
    Place(g_Legends->CloudDownloadText, pos[5][5], 2);
    switch (GetLegend()) {
    case eProceed:
        Place(g_Legends->ProceedText, pos[0][0], 2);
        break;
    case eAccept:
        Place(g_Legends->AcceptText, pos[0][0], 2);
        break;
    case eAcceptAndBack:
        Place(g_Legends->AcceptText, pos[1][0], 1);
        Place(g_Legends->BackText, pos[1][1], 2);
        break;
    case eBack:
        Place(g_Legends->BackText, pos[0][0], 2);
        break;
    case eYXAB:
        Place(g_Legends->FriendsText, pos[3][0], 1);
        Place(g_Legends->DeleteText, pos[3][1], 0);
        Place(g_Legends->AcceptText, pos[3][2], 0);
        Place(g_Legends->BackText, pos[3][3], 2);
        break;
    case eXAB:
        Place(g_Legends->DeleteText, pos[2][0], 1);
        Place(g_Legends->AcceptText, pos[2][1], 0);
        Place(g_Legends->BackText, pos[2][2], 2);
        break;
    case eYAB:
        Place(g_Legends->FriendsText, pos[2][0], 1);
        Place(g_Legends->AcceptText, pos[2][1], 0);
        Place(g_Legends->BackText, pos[2][2], 2);
        break;
    case eYA:
        Place(g_Legends->FriendsText, pos[1][0], 1);
        Place(g_Legends->AcceptText, pos[1][1], 2);
        break;
    case eYXB:
        Place(g_Legends->FriendsText, pos[2][0], 1);
        Place(g_Legends->RestoreText, pos[2][1], 0);
        Place(g_Legends->BackText, pos[2][2], 2);
        break;
    case eXB:
        Place(g_Legends->RestoreText, pos[1][0], 1);
        Place(g_Legends->BackText, pos[1][1], 2);
        break;
    case eYXA:
        Place(g_Legends->FriendsText, pos[2][0], 1);
        Place(g_Legends->DeleteText, pos[2][1], 0);
        Place(g_Legends->AcceptText, pos[2][2], 2);
        break;
    case eYB:
        Place(g_Legends->FriendsText, pos[1][0], 1);
        Place(g_Legends->BackText, pos[1][1], 2);
        break;
    case eRecordBack:
        Place(g_Legends->RecordText, pos[1][0], 1);
        Place(g_Legends->BackText, pos[1][1], 2);
        break;
    case eFactionLobbyLegends:
    case eFactionLobbyLegendsWithSlots:
        Place(g_Legends->FriendsText, pos[2][0], 1);
        Place(g_Legends->SelectFactionText, pos[2][1], 0);
        Place(g_Legends->BackText, pos[2][2], 2);
        Place(g_Legends->PrioritiesText, pos[4][3], 1);
        Place(g_Legends->SelectSlotsText, pos[2][1], 0);
        break;
    case eSlotLobbyLegends:
        Place(g_Legends->FriendsText, pos[2][0], 1);
        Place(g_Legends->SelectSlotText, pos[2][1], 0);
        Place(g_Legends->BackText, pos[2][2], 2);
        break;
    case eObjectivesLegends:
        Place(g_Legends->ReportingText, pos[4][0], 1);
        Place(g_Legends->BackText, pos[4][2], 2);
        Place(g_Legends->ZoomText, pos[4][3], 1);
        Place(g_Legends->MoveMapText, pos[4][4], 2);
        break;
    case eReportingLegends:
        Place(g_Legends->ObjectivesText, pos[4][0], 1);
        Place(g_Legends->AcceptText, pos[4][1], 0);
        Place(g_Legends->BackText, pos[4][2], 2);
        Place(g_Legends->ZoomText, pos[4][3], 1);
        Place(g_Legends->MoveMapText, pos[4][4], 2);
        break;
    case eYFilterInfoB:
        Place(g_Legends->FriendsText, pos[3][0], 1);
        Place(g_Legends->FilterText, pos[3][1], 0);
        Place(g_Legends->InfoText, pos[3][2], 0);
        Place(g_Legends->BackText, pos[3][3], 2);
        break;
    case eProceedBackMessage:
        Place(g_Legends->ProceedText, pos[2][0], 1);
        Place(g_Legends->VoiceMsgText, pos[2][1], 0);
        Place(g_Legends->BackText, pos[2][2], 2);
        break;
    case eFriendsLegends:
        Place(g_Legends->RecentPlayersText, pos[2][0], 1);
        Place(g_Legends->AcceptText, pos[2][1], 0);
        Place(g_Legends->BackText, pos[2][2], 2);
        break;
    case eRecentPlayersLegends:
        Place(g_Legends->RFriendsText, pos[2][0], 1);
        Place(g_Legends->AcceptText, pos[2][1], 0);
        Place(g_Legends->BackText, pos[2][2], 2);
        break;
    case eRadarMap:
        Place(g_Legends->ZoomText, pos[2][2], 2);
        Place(g_Legends->SelectTeamText, pos[2][1], 0);
        break;
    case eSpawnMap:
        Place(g_Legends->AcceptText, pos[5][1], 0);
        Place(g_Legends->BackText, pos[5][2], 2);
        Place(g_Legends->ZoomText, pos[5][3], 1);
        Place(g_Legends->SelectSpawnText, pos[5][4], 0);
        Place(g_Legends->SelectSpawnCharacterText, pos[5][5], 2);
        break;
    case eLobbyPlayerHostLegends:
        Place(g_Legends->FriendsText, pos[2][0], 1);
        Place(g_Legends->PlayerInfoText, pos[2][1], 0);
        Place(g_Legends->SelectText, pos[2][2], 2);
        break;
    case eLobbyPlayerClientLegends:
        Place(g_Legends->FriendsText, pos[2][0], 1);
        Place(g_Legends->PlayerInfoText, pos[2][1], 0);
        Place(g_Legends->BackText, pos[2][2], 2);
        break;
    case eAcceptRefreshBack:
        Place(g_Legends->AcceptText, pos[2][0], 1);
        Place(g_Legends->RefreshText, pos[2][1], 0);
        Place(g_Legends->BackText, pos[2][2], 2);
        break;
    case eFriends:
        Place(g_Legends->FriendsText, pos[0][0], 2);
        [[fallthrough]];
    case eProceedAndBack:
        Place(g_Legends->ProceedText, pos[1][0], 1);
        Place(g_Legends->BackText, pos[1][1], 2);
        break;
    default:
        break;
    }
}

bool BackVisible(unsigned int dt, CUIControl *pControl) {
    return IsLegend({eBack, eProceedAndBack, eAcceptAndBack, eYXAB, eYAB, eYXB, eRecordBack, eSlotLobbyLegends,
            eFactionLobbyLegends, eFactionLobbyLegendsWithSlots, eXB, eObjectivesLegends, eReportingLegends, eYFilterInfoB, eYB,
            eProceedBackMessage, eRecentPlayersLegends, eFriendsLegends, eSpawnMap, eAcceptRefreshBack, eXAB});
}

bool AcceptVisible(unsigned int dt, CUIControl *pControl) {
    return IsLegend({eAccept, eAcceptAndBack, eYXAB, eYAB, eYXA, eYA, eRecentPlayersLegends, eFriendsLegends, eSpawnMap,
            eAcceptRefreshBack, eXAB}) || (GetLegend() == eReportingLegends && CReportingManager::_View->_visibleReports > 0);
}

bool ProceedVisible(unsigned int dt, CUIControl *pControl) {
    return IsLegend({eProceed, eProceedAndBack, eProceedBackMessage});
}

bool DeleteVisible(unsigned int dt, CUIControl *pControl) {
    return IsLegend({eYXAB, eYXA, eXAB});
}

bool FriendLegendVisible(unsigned int dt, CUIControl *pControl) {
    return IsLegend({eYXAB, eYAB, eYXB, eYXA, eSlotLobbyLegends, eFactionLobbyLegends, eYA, eFactionLobbyLegendsWithSlots,
            eYFilterInfoB, eYB, eLobbyPlayerHostLegends, eLobbyPlayerClientLegends, eFriends}) && IsLoggedIn();
}

bool SelectVisible(unsigned int dt, CUIControl *pControl) {
    return GetLegend() == eLobbyPlayerHostLegends;
}

bool RestoreVisible(unsigned int dt, CUIControl *pControl) {
    return IsLegend({eYXB, eXB});
}

bool RecordVisible(unsigned int dt, CUIControl *pControl) {
    return GetLegend() == eRecordBack;
}

bool PrioritiesVisible(unsigned int dt, CUIControl *pControl) {
    if (!IsLegend({eFactionLobbyLegendsWithSlots, eFactionLobbyLegends}))
        return false;
    if (CUIPlayerManager::Get().GetLocalPlayer()._factionName == SPECTATOR_FACTION)
        return false;
    CSettings &settings = CSettings::Get();
    const CamLevel &level = CCampaignManager::Get().GetCampaign(settings._currentCampaign).GetLevel(settings._currentLevel);
    CUIMenu *pMenu = CUIMenuManager::Get().GetTopMenu();
    return pMenu && pMenu->GetSelectedControlIndex() < level.count;
}

bool SelectSlotVisible(unsigned int dt, CUIControl *pControl) {
    return GetLegend() == eSlotLobbyLegends;
}

bool SelectSlotsVisible(unsigned int dt, CUIControl *pControl) {
    return GetLegend() == eFactionLobbyLegendsWithSlots;
}

bool SelectFactionVisible(unsigned int dt, CUIControl *pControl) {
    return GetLegend() == eFactionLobbyLegends;
}

bool ObjectivesVisible(unsigned int dt, CUIControl *pControl) {
    return GetLegend() == eReportingLegends;
}

bool ReportingLegendVisible(unsigned int dt, CUIControl *pControl) {
    return GetLegend() == eObjectivesLegends;
}

bool FilterLegendVisible(unsigned int dt, CUIControl *pControl) {
    return GetLegend() == eYFilterInfoB;
}

bool InfoLegendVisible(unsigned int dt, CUIControl *pControl) {
    return GetLegend() == eYFilterInfoB;
}

bool VoiceMsgVisible(unsigned int dt, CUIControl *pControl) {
    return GetLegend() == eProceedBackMessage && CLiveManager::Get().GetMessages()._NumMessages != 0;
}

bool RecentPlayersVisible(unsigned int dt, CUIControl *pControl) {
    return GetLegend() == eFriendsLegends;
}

bool RFriendsVisible(unsigned int dt, CUIControl *pControl) {
    return GetLegend() == eRecentPlayersLegends;
}

bool MoveMapVisible(unsigned int dt, CUIControl *pControl) {
    return (IsLegend({eReportingLegends, eObjectivesLegends}) && IsMapShown()) || GetLegend() == eRadarMap;
}

bool ZoomVisible(unsigned int dt, CUIControl *pControl) {
    return (IsLegend({eReportingLegends, eObjectivesLegends}) && IsMapShown()) || IsLegend({eRadarMap, eSpawnMap});
}

bool SelectTeamVisible(unsigned int dt, CUIControl *pControl) {
    return GetLegend() == eRadarMap;
}

bool SelectSpawnVisible(unsigned int dt, CUIControl *pControl) {
    return GetLegend() == eSpawnMap && g_HUDRadar->_SpawnPointArray._Size != 0;
}

bool SelectSpawnCharacterVisible(unsigned int dt, CUIControl *pControl) {
    return GetLegend() == eSpawnMap && g_HUDRadar->_SpawnPointArray._Size != 0 && g_HUDRadar->_spawnCharacterList.count > 0;
}

bool PlayerInfoVisible(unsigned int dt, CUIControl *pControl) {
    return IsLoggedIn() && IsLegend({eLobbyPlayerHostLegends, eLobbyPlayerClientLegends});
}

bool RefreshVisible(unsigned int dt, CUIControl *pControl) {
    return GetLegend() == eAcceptRefreshBack;
}

bool CloudUploadVisible(unsigned int dt, CUIControl *pControl) {
    return CNetState::Get().GetState() == NETSTATE_PROFILESELECTION && IsLegend({eYXAB, eYXA});  // not for NEW PROFILE
}

bool CloudDownloadVisible(unsigned int dt, CUIControl *pControl) {
    return CNetState::Get().GetState() == NETSTATE_PROFILESELECTION;
}

}  // namespace fswth
