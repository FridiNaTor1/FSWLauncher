#pragma once
#include "fswth/fwd.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

namespace CLegendsUI {

void Init();
void CreateTexts();
void Cleanup();
void UpdateHeirarchy(unsigned int dt, const ZeroMatrix &parentMatrix, float currentChildOffset, bool bCallBack);
void Render(ZeroCamera *pCam, ZeroMatrix &mat);

}  // namespace CLegendsUI

void LegendUpdate();
bool BackVisible(unsigned int dt, CUIControl *pControl);
bool AcceptVisible(unsigned int dt, CUIControl *pControl);
bool ProceedVisible(unsigned int dt, CUIControl *pControl);
bool DeleteVisible(unsigned int dt, CUIControl *pControl);
bool FriendLegendVisible(unsigned int dt, CUIControl *pControl);
bool SelectVisible(unsigned int dt, CUIControl *pControl);
bool RestoreVisible(unsigned int dt, CUIControl *pControl);
bool RecordVisible(unsigned int dt, CUIControl *pControl);
bool PrioritiesVisible(unsigned int dt, CUIControl *pControl);
bool SelectSlotVisible(unsigned int dt, CUIControl *pControl);
bool SelectSlotsVisible(unsigned int dt, CUIControl *pControl);
bool SelectFactionVisible(unsigned int dt, CUIControl *pControl);
bool ObjectivesVisible(unsigned int dt, CUIControl *pControl);
bool ReportingLegendVisible(unsigned int dt, CUIControl *pControl);
bool FilterLegendVisible(unsigned int dt, CUIControl *pControl);
bool InfoLegendVisible(unsigned int dt, CUIControl *pControl);
bool VoiceMsgVisible(unsigned int dt, CUIControl *pControl);
bool RecentPlayersVisible(unsigned int dt, CUIControl *pControl);
bool RFriendsVisible(unsigned int dt, CUIControl *pControl);
bool MoveMapVisible(unsigned int dt, CUIControl *pControl);
bool ZoomVisible(unsigned int dt, CUIControl *pControl);
bool SelectTeamVisible(unsigned int dt, CUIControl *pControl);
bool SelectSpawnVisible(unsigned int dt, CUIControl *pControl);
bool SelectSpawnCharacterVisible(unsigned int dt, CUIControl *pControl);
bool PlayerInfoVisible(unsigned int dt, CUIControl *pControl);
bool RefreshVisible(unsigned int dt, CUIControl *pControl);
bool CloudUploadVisible(unsigned int dt, CUIControl *pControl);  // the port's, on the PROFILES page
bool CloudDownloadVisible(unsigned int dt, CUIControl *pControl);

// Of a shell
struct Legends {
    CUIControl *LegendControl;
    CUIStaticTextControl *AcceptText;
    CUIStaticTextControl *ProceedText;
    CUIStaticTextControl *ActionText;
    CUIStaticTextControl *BackText;
    CUIStaticTextControl *DeleteText;
    CUIStaticTextControl *FriendsText;
    CUIStaticTextControl *SelectText;
    CUIStaticTextControl *RestoreText;
    CUIStaticTextControl *RecordText;
    CUIStaticTextControl *PrioritiesText;
    CUIStaticTextControl *SelectSlotText;
    CUIStaticTextControl *SelectFactionText;
    CUIStaticTextControl *ObjectivesText;
    CUIStaticTextControl *ReportingText;
    CUIStaticTextControl *FilterText;
    CUIStaticTextControl *InfoText;
    CUIStaticTextControl *VoiceMsgText;
    CUIStaticTextControl *RecentPlayersText;
    CUIStaticTextControl *RFriendsText;
    CUIStaticTextControl *MoveMapText;
    CUIStaticTextControl *ZoomText;
    CUIStaticTextControl *SelectTeamText;
    CUIStaticTextControl *SelectSpawnCharacterText;
    CUIStaticTextControl *SelectSpawnText;
    CUIStaticTextControl *PlayerInfoText;
    CUIStaticTextControl *RefreshText;
    CUIStaticTextControl *SelectSlotsText;
    CUIStaticTextControl *BackToFaction;
    CUIStaticTextControl *Priority;
    CUIStaticTextControl *CloudUploadText;
    CUIStaticTextControl *CloudDownloadText;
};
extern local_players::PerShell<Legends> g_Legends;
extern CRC s_AcceptTextCRC;
extern CRC s_ProceedTextCRC;
extern CRC s_SelectTextCRC;
extern CRC s_BackTextCRC;
extern CRC s_DeleteTextCRC;
extern CRC s_FriendsTextCRC;
extern CRC s_RestoreTextCRC;
extern CRC s_RecordCRC;
extern CRC s_PrioritiesCRC;
extern CRC s_SelectSlotCRC;
extern CRC s_SelectFactionCRC;
extern CRC s_ObjectivesCRC;
extern CRC s_ReportingCRC;
extern CRC s_FilterCRC;
extern CRC s_InfoCRC;
extern CRC s_VoiceMsgCRC;
extern CRC s_RecentPlayersCRC;
extern CRC s_RFriendsTextCRC;
extern CRC s_MoveMapTextCRC;
extern CRC s_ZoomTextCRC;
extern CRC s_SelectTeamTextCRC;
extern CRC s_SelectSpawnTextCRC;
extern CRC s_SelectSpawnCharacterTextCRC;
extern CRC s_PlayerInfoCRC;
extern CRC s_RefreshTextCRC;
extern CRC s_SelectSlotsTextCRC;
extern CRC s_BackToFactionCRC;
extern CRC g_ProceedVisibleCRC;
extern CRC g_AcceptVisibleCRC;
extern CRC g_BackVisibleCRC;
extern CRC g_DeleteVisibleCRC;
extern CRC FriendLegendVisibleCRC;
extern CRC g_SelectVisibleCRC;
extern CRC g_RestoreVisibleCRC;
extern CRC g_RecordVisibleCRC;
extern CRC g_PrioritiesVisibleCRC;
extern CRC g_SelectSlotVisibleCRC;
extern CRC g_SelectFactionVisibleCRC;
extern CRC g_ObjectivesVisibleCRC;
extern CRC g_ReportingLegendVisibleCRC;
extern CRC g_FilterVisibleCRC;
extern CRC g_InfoVisibleCRC;
extern CRC g_VoiceMsgVisibleCRC;
extern CRC g_RecentPlayersVisibleCRC;
extern CRC g_RFriendsCRC;
extern CRC g_MoveMapVisibleCRC;
extern CRC g_ZoomVisibleCRC;
extern CRC g_SelectTeamVisibleCRC;
extern CRC g_SelectSpawnVisibleCRC;
extern CRC g_SelectSpawnCharacterVisibleCRC;
extern CRC g_PlayerInfoVisibleCRC;
extern CRC g_RefreshVisibleCRC;
extern CRC g_SelectSlotsVisibleCRC;
extern CRC s_FontCRC;
extern CUIDataRegistryObj g_RegistryProceedVisible;
extern CUIDataRegistryObj g_RegistryAcceptVisible;
extern CUIDataRegistryObj g_RegistryBackVisible;
extern CUIDataRegistryObj g_RegistryDeleteVisible;
extern CUIDataRegistryObj g_RegistryFriendLegendVisible;
extern CUIDataRegistryObj g_RegistrySelectVisible;
extern CUIDataRegistryObj g_RegistryRestoreVisible;
extern CUIDataRegistryObj g_RegistryRecordVisible;
extern CUIDataRegistryObj g_RegistryPrioritiesVisible;
extern CUIDataRegistryObj g_RegistrySelectSlotVisible;
extern CUIDataRegistryObj g_RegistrySelectFactionVisible;
extern CUIDataRegistryObj g_RegistryObjectivesVisible;
extern CUIDataRegistryObj g_RegistryReportingLegendVisible;
extern CUIDataRegistryObj g_RegistryFilterLegendVisible;
extern CUIDataRegistryObj g_RegistryInfoLegendVisible;
extern CUIDataRegistryObj g_RegistryVoiceMsgVisible;
extern CUIDataRegistryObj g_RegistryRecentPlayersVisible;
extern CUIDataRegistryObj g_RegistryRFriendsVisible;
extern CUIDataRegistryObj g_RegistryMoveMapVisible;
extern CUIDataRegistryObj g_RegistryZoomVisible;
extern CUIDataRegistryObj g_RegistryPlayerInfoVisible;
extern CUIDataRegistryObj g_RegistrySelectTeamVisible;
extern CUIDataRegistryObj g_RegistrySelectSpawnVisible;
extern CUIDataRegistryObj g_RegistrySelectSpawnCharacterVisible;
extern CUIDataRegistryObj g_RegistryRefreshVisible;
extern CUIDataRegistryObj g_RegistrySelectSlotsVisible;

}  // namespace fswth
