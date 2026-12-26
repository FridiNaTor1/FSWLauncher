#pragma once
#include "fswth/fwd.h"

namespace fswth {

void DownloadedCamFileCorruptUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);
void XBControllerLostUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);
void XBChooseAccountsListUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);
void XboxPasscodeEntryUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);
void XBCrossGameInviteMsgUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);
void XBCrossInviteDiskWarningUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);
void XBCrossInviteInsertMsgUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);
void VoiceRecorderSliderUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);
void VoiceRecordingSliderUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);
void VoiceReplayerSliderUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);
void XboxMessageListUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);
void LiveMessageSend();
void CacheLoadingUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);
void XboxMsgSummaryUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);

extern bool g_bShowLogo;
extern wchar gamename[41];
extern CUIDataRegistryObj g_RegistryDownloadedCamFileCorruptUpdate;
extern CUIDataRegistryObj g_RegistryControllerLostUpdate;
extern CUIDataRegistryObj g_RegistryChooseAccountsListUpdate;
extern CUIDataRegistryObj g_RegistryXboxPasscodeEntryUpdate;
extern CUIDataRegistryObj g_RegistryXBCrossGameInviteMsgUpdate;
extern CUIDataRegistryObj g_RegistryXBCrossInviteDiskWarningUpdate;
extern CUIDataRegistryObj g_RegistryXBCrossInviteInsertMsgUpdate;
extern CUIDataRegistryObj g_RegistryVoiceRecorderSliderUpdate;
extern CUIDataRegistryObj g_RegistryVoiceRecordingSliderUpdate;
extern CUIDataRegistryObj g_RegistryVoiceReplayerSliderUpdate;
extern CUIDataRegistryObj g_RegistryCacheLoadingUpdate;
extern CUIDataRegistryObj g_RegistryXboxMessageListUpdate;
extern CUIDataRegistryObj g_RegistryXboxMsgSummaryUpdate;
extern CUIDataRegistryObj g_RegistryLiveMessageSend;

}  // namespace fswth
