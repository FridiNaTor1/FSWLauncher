#include "fswth/ui/menusystem/VisibleFunctionRepository_PC.h"

#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/ui/menusystem/VisibleFunctionRepository.h"

namespace fswth {

CUIDataRegistryObj g_RegistryLANGameVisible("LANGameVisible", reinterpret_cast<void *>(LANGameVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLANScrollVisible("LANScrollVisible", reinterpret_cast<void *>(LANScrollVisible),
        eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLANGameUnLockVisible("LANGameUnLockVisible",
        reinterpret_cast<void *>(LANUnLockVisible), eRegVisibleFunction);
CUIDataRegistryObj g_RegistryLANGameLockVisible("LANGameLockVisible", reinterpret_cast<void *>(LANLockVisible),
        eRegVisibleFunction);

// The game in whose row the icon is
static const CNetGameSearchResult *GameOfIcon(CUIControl *icon) {
    CUIControl *row = icon ? icon->_pParent->_pParent : nullptr;
    const CNetGameSearch *search = static_cast<const CNetGameSearch *>(CNetState::Get()._Flow->_pData);
    if (!row || !search)
        return nullptr;
    const unsigned int index = row->GetIndex() - 1;
    return index < search->_Count ? &search->_Result[index] : nullptr;
}

bool LANGameVisible(unsigned int dt, CUIControl *pControl) {
    const int index = pControl->GetIndex();
    const CNetGameSearch *search = static_cast<const CNetGameSearch *>(CNetState::Get()._Flow->_pData);
    if (!search)
        return index == 0;
    return index < static_cast<int>(search->_Count + 1) &&
            ListItemVisible(index, static_cast<CUIMenuItemList *>(pControl->_pParent)->GetSelectedItemIndex(), 7);
}

bool LANScrollVisible(unsigned int dt, CUIControl *pControl) {
    const CNetGameSearch *search = static_cast<const CNetGameSearch *>(CNetState::Get()._Flow->_pData);
    return search && search->_Count > 7;
}

bool LANLockVisible(unsigned int dt, CUIControl *pControl) {
    const CNetGameSearchResult *game = GameOfIcon(pControl);
    return game && game->_bLocked;
}

bool LANUnLockVisible(unsigned int dt, CUIControl *pControl) {
    const CNetGameSearchResult *game = GameOfIcon(pControl);
    return game && !game->_bLocked;
}

}  // namespace fswth
