#include "fswth/ui/menusystem/VisibleFunctionRepository_Xbox.h"

#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/network/CLiveManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/ui/menusystem/VisibleFunctionRepository.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

CUIDataRegistryObj g_RegistryAccountVisible("AccountVisible", reinterpret_cast<void *>(AccountVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryChooseAccountUpArrowVisible("ChooseAccountUpArrowVisible",
        reinterpret_cast<void *>(UpArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryChooseAccountDownArrowVisible("ChooseAccountDownArrowVisible",
        reinterpret_cast<void *>(ChooseAccountDownArrowVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryAsianJewelVisible("AsianJewelVisible", reinterpret_cast<void *>(AsianJewelVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryRecordReplayVisible("RecordReplayVisible",
        reinterpret_cast<void *>(RecordReplayVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryReplayerPlayVisible("ReplayerPlayVisible",
        reinterpret_cast<void *>(ReplayerPlayVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryReplayerPauseVisible("ReplayerPauseVisible",
        reinterpret_cast<void *>(ReplayerPauseVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryXboxMessageVisible("XboxMessageVisible", reinterpret_cast<void *>(XboxMessageVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryXboxFriendsMessageVisible("XboxFriendsMessageVisible",
        reinterpret_cast<void *>(XboxFriendsMessageVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryXboxPasscodeOutlineVisible("XboxPasscodeOutlineVisible",
        reinterpret_cast<void *>(XboxPasscodeOutlineVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryXboxPasscodeOutlineSelectedVisible("XboxPasscodeOutlineSelectedVisible",
        reinterpret_cast<void *>(XboxPasscodeOutlineSelectedVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryXboxPasscodeVisible("XboxPasscodeVisible",
        reinterpret_cast<void *>(XboxPasscodeVisible), eRegVisibleFunction);

bool IsXbox() {
    return true;
}

bool IsPC() {
    return false;
}

bool AsianJewelVisible(unsigned int dt, CUIControl *pControl) {
    // was XGetGameRegion() == 2, Asia
    return LocationCurrLanguage() == LANGUAGE_JAPANESE || LocationCurrLanguage() == LANGUAGE_KOREAN ||
            LocationCurrLanguage() == LANGUAGE_CHINESE;
}

bool AccountVisible(unsigned int dt, CUIControl *pControl) {
    const int index = pControl->GetIndex();
    const CLiveAccounts *accounts = static_cast<const CLiveAccounts *>(CNetState::Get()._Flow->_pData);
    if (!accounts)
        return index == 0;
    return index < static_cast<int>(accounts->_usersCount + 1) &&
            ListItemVisible(index, static_cast<CUIMenuItemList *>(pControl->_pParent)->GetSelectedItemIndex(), 7);
}

bool ChooseAccountDownArrowVisible(unsigned int dt, CUIControl *pControl) {
    const CLiveAccounts *accounts = static_cast<const CLiveAccounts *>(CNetState::Get()._Flow->_pData);
    return accounts && DownArrowVisible(accounts->_usersCount, pControl, 7);
}

bool RecordReplayVisible(unsigned int dt, CUIControl *pControl) {
    return true;
}

bool ReplayerPlayVisible(unsigned int dt, CUIControl *pControl) {
    return true;
}

bool ReplayerPauseVisible(unsigned int dt, CUIControl *pControl) {
    return false;
}

bool XboxMessageVisible(unsigned int dt, CUIControl *pControl) {
    const unsigned int index = pControl->GetIndex();
    return index < CLiveManager::Get()._Messages._NumMessages &&
            ListItemVisible(index, static_cast<CUIMenuItemList *>(pControl->_pParent)->GetSelectedItemIndex(), 7);
}

bool XboxFriendsMessageVisible(unsigned int dt, CUIControl *pControl) {
    return true;
}

bool XboxPasscodeOutlineSelectedVisible(unsigned int dt, CUIControl *pControl) {
    return pControl && pControl->_pParent && pControl->_pParent->GetIndex() == globals._bytes;
}

bool XboxPasscodeOutlineVisible(unsigned int dt, CUIControl *pControl) {
    return !XboxPasscodeOutlineSelectedVisible(dt, pControl);
}

bool XboxPasscodeVisible(unsigned int dt, CUIControl *pControl) {
    return pControl && pControl->_pParent && pControl->_pParent->GetIndex() < globals._bytes;
}

}  // namespace fswth
