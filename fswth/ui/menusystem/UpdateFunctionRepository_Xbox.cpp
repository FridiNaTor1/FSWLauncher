#include "fswth/ui/menusystem/UpdateFunctionRepository_Xbox.h"

#include "fswth/input/InputSysPort.h"
#include "fswth/libraries/menu/controls/CUITextEntryControl.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/ui/menusystem/UpdateFunctionRepository.h"
#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/CNetStateXbox.h"
#include "fswth/network/live/CLiveMessage.h"
#include "fswth/script/debugmenu/CReplayMenu.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

bool g_bShowLogo = true;
wchar gamename[41];
CUIDataRegistryObj g_RegistryDownloadedCamFileCorruptUpdate("DownloadedCamFileCorruptUpdate",
        reinterpret_cast<void *>(DownloadedCamFileCorruptUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryControllerLostUpdate("ControllerLostUpdate",
        reinterpret_cast<void *>(XBControllerLostUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryChooseAccountsListUpdate("ChooseAccountsListUpdate",
        reinterpret_cast<void *>(XBChooseAccountsListUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryXboxPasscodeEntryUpdate("XboxPasscodeEntryUpdate",
        reinterpret_cast<void *>(XboxPasscodeEntryUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryXBCrossGameInviteMsgUpdate("XBCrossGameInviteMsgUpdate",
        reinterpret_cast<void *>(XBCrossGameInviteMsgUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryXBCrossInviteDiskWarningUpdate("XBCrossInviteDiskWarningUpdate",
        reinterpret_cast<void *>(XBCrossInviteDiskWarningUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryXBCrossInviteInsertMsgUpdate("XBCrossInviteInsertMsgUpdate",
        reinterpret_cast<void *>(XBCrossInviteInsertMsgUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryVoiceRecorderSliderUpdate("VoiceRecorderSliderUpdate",
        reinterpret_cast<void *>(VoiceRecorderSliderUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryVoiceRecordingSliderUpdate("VoiceRecordingSliderUpdate",
        reinterpret_cast<void *>(VoiceRecordingSliderUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryVoiceReplayerSliderUpdate("VoiceReplayerSliderUpdate",
        reinterpret_cast<void *>(VoiceReplayerSliderUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryCacheLoadingUpdate("CacheLoadingUpdate", reinterpret_cast<void *>(CacheLoadingUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryXboxMessageListUpdate("XboxMessageListUpdate",
        reinterpret_cast<void *>(XboxMessageListUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryXboxMsgSummaryUpdate("XboxMsgSummaryUpdate",
        reinterpret_cast<void *>(XboxMsgSummaryUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryLiveMessageSend("LiveMessageSend", reinterpret_cast<void *>(LiveMessageSend),
        eRegCallback);

void DownloadedCamFileCorruptUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (pControl && times == 0)
        CUIDataRegistry::Get().UIRegisterUnicodeString("DownloadedCamFileCorrupt",
                CCampaignManager::Get().GetDLError()->_buf);
}

void XBControllerLostUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    globals.InitControllerLostMsg();
    globals.SetControllerLostMsg(g_InputSysPort->_PrimaryPort);
}

void XBChooseAccountsListUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0)
        return;
    const int selected = static_cast<CUIMenuItemList *>(pControl)->GetSelectedItemIndex();
    globals.InitLiveAccounts();
    const CLiveAccounts *pAccounts = static_cast<const CLiveAccounts *>(CNetState::Get()._Flow->_pData);
    if (!pAccounts)
        return;
    const int count = static_cast<int>(pAccounts->_usersCount);
    for (int i = 0; i < count; i++)
        globals.SetLiveAccount(i, pAccounts->_Users[i].szGamertag);
    if (count == 0)
        static_cast<CUIMenuItemList *>(pControl)->SetSelectedItem(0);
    else if (times == 1 || selected - 1 >= count)
        static_cast<CUIMenuItemList *>(pControl)->SetSelectedItem(1);
}

void XboxPasscodeEntryUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0)
        globals.ClearPassword();
    else if (globals._bytes > 3)
        return;
    const unsigned char key = CUIInputSystem::Get().GetPasscodeByte();
    if (key)
        globals.AddPasswordByte(key);
}

void XBCrossGameInviteMsgUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    CLiveManager &live = CLiveManager::Get();
    const char *player1 = live.GetLatestAcceptedUserGamertag();
    const char *player2 = live.GetLatestInvitingUserGamertag();
    if (player1 && player2)
        globals.SetCrossGameInviteMsg(player1, player2);
    else
        globals.SetCrossGameInviteMsg("", "");
}

void XBCrossInviteDiskWarningUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    CNetStateXbox &state = static_cast<CNetStateXbox &>(CNetState::Get());
    state.IsFriendPlaying(state.GetFriendIndex(globals._selectedFriendUserID), gamename, 40);
    globals.SetCrossGameWarning(gamename);
    CUIMenu *pMenu = pControl && pControl->_pParent ? static_cast<CUIMenu *>(pControl->_pParent->_pParent) : nullptr;
    if (pMenu)
        pMenu->GetMenuItemList()->SetSelectedItem(1);
}

void XBCrossInviteInsertMsgUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0)
        globals.SetCrossGameInsertDiskMsg(gamename);
}

void VoiceRecorderSliderUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times == 0)
        pControl->SetPosition(GetSliderPos(0.0f));
}

void VoiceRecordingSliderUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    pControl->SetPosition(GetSliderPos(CNetState::Get().GetStateProgress()));
}

void VoiceReplayerSliderUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    pControl->SetPosition(GetSliderPos(CNetState::Get().GetStateProgress()));
}

void XboxMessageListUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    globals.InitMessageList();
    CLiveMessage &messages = CLiveManager::Get()._Messages;
    for (uint32_t i = 0; i < messages._NumMessages; i++) {
        unsigned short summary[64] = {};
        messages.GetSummary(i, summary, 64);
        globals.SetMessageHeading(static_cast<int>(i), reinterpret_cast<const wchar *>(summary));
    }
}

void LiveMessageSend() {
    globals._bMessageSend = true;
}

void CacheLoadingUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    static wchar tempstr[64];
    static const wchar *const ELLIPSIS[] = {u".  ", u".. ", u"...", u"   "};
    const wchar *dots = ELLIPSIS[ZeroTime::GetRealTimeMs() % 2000 / 500];
    LocationFormatStringArray(tempstr, 64, LocationGetString("UI.Shell.StartMenu.CacheLoading"), &dots, 1);
    CUIDataRegistry::Get().UIRegisterUnicodeString("CacheLoadingEllipsis", tempstr);
    pControl->_pParent->GetChild(0)->_visibleFlag = g_bShowLogo ? 0 : 2;
}

void XboxMsgSummaryUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (times != 0)
        return;
    globals.InitMessageSummary();
    globals._bMessageSend = false;
    if (pControl)
        static_cast<CUITextEntryControl *>(pControl)->SetFirstTimeFlag(true);
}

}  // namespace fswth
