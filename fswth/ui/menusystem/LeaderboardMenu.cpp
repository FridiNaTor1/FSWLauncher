#include "fswth/ui/menusystem/LeaderboardMenu.h"

#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/network/leaderboards.h"
#include "fswth/ui/menusystem/PortMenus.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

static const wchar *EmptyText(CRC key) {
    switch (leaderboards::GetState()) {
    case leaderboards::State::NoServer: return LocationGetString("ui.port.leaderboards.noserver");
    case leaderboards::State::NotThere: return LocationGetString("ui.port.leaderboards.none");
    default: return LocationGetString(key);
    }
}

static void SetEmptyText(CUIControl *pControl) {
    for (int i = 0; i < pControl->_ControlList.count; i++) {
        CUIControl *pChild = pControl->GetChild(i);
        if (auto *pText = dynamic_cast<CUIStaticTextControl *>(pChild); pText && pText->GetKeyCRC() == CRC("ui.shell.leaderboards.empty"))
            pText->SetTextCallback(EmptyText);
        SetEmptyText(pChild);
    }
}

void AddLeaderboardMenu() {
    if (CUIMenu *pMenu = FindMenu(CRC("LeaderBoardsDisplayListUI")))
        SetEmptyText(pMenu);
}

}  // namespace fswth
