#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/debugmenu/CFrame.h"

namespace fswth {

class CNavigationMenu : public CFrame {
public:
    enum TNavMenuState : int {
        NAV_CORE_LIST_ROOT, NAV_FACTION_LIST, NAV_SLOT_LIST, NAV_GROUP_LIST, NAV_CORE_LIST, NAV_PLAYER_LIST,
        NAV_FACTION_CORE_LIST, NAV_SLOT_CORE_LIST, NAV_GROUP_CORE_LIST, NAV_CORE_COMMANDS, NAV_PLAYER_CORE_LIST,
        NAV_STATES,
    };

    CNavigationMenu(const CNavigationMenu &) = default;
    CNavigationMenu();
    virtual ~CNavigationMenu();
    virtual void Render(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) override;
    virtual void Update(float fElapsedTime) override;
    virtual void HandleKeyEvent(InputKeyEvent &Event) override;
    void SetState(CNavigationMenu::TNavMenuState eNewState);
    void LoadItemListData(CNavigationMenu::TNavMenuState eState);
    CNavigationMenu &operator=(const CNavigationMenu &) = default;

    CNavigationMenu::TNavMenuState _eCurrentState;
    CNavigationMenu::TNavMenuState _ePreviousState;
    CItemListFrame *_pNavBar;
    CCoreDataFrame *_pCoreDataDisplay;
    CRC _cSelectedGroup;
    CRC _cSelectedSlot;
    CRC _cSelectedFaction;
    CPlayer *_pSelectedPlayer;
    int _iLastIndex[11];
};

}  // namespace fswth
