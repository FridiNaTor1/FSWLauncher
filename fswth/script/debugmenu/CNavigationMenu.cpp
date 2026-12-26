#include "fswth/script/debugmenu/CNavigationMenu.h"

#include "fswth/libraries/zero/ZeroVector2.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/runtime/debug_commands.h"
#include "fswth/runtime/debug_names.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/debugmenu/CCoreDataFrame.h"
#include "fswth/script/debugmenu/CItemListFrame.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/menusystem/CMenuSystem.h"

namespace fswth {

// The original looks for "Heal" too, but does not list it.
static const char *const kCommands[] = {"Teleport to Cursor", "Kill", "Immobilize", "Heal", "Spawn", "Run to Despawn",
        "InstDespawnCore", "SetViewedCore", "KillScriptActions", "KillAIActions", "Restart Order"};
static const char *const kLists[] = {"Factions", "Slots", "Groups", "All Cores", "Players"};

static void Place(CFrame *pFrame, const ZeroVector2 &vPosition, const ZeroVector2 &vSize) {
    pFrame->SetPositionAtUpperLeft(true);
    pFrame->_vPosition = vPosition;
    pFrame->_vSize = vSize;
    pFrame->SetBackgroundTopColor(ZeroColor(0, 0, 0, 200));
    pFrame->SetBackgroundBottomColor(ZeroColor(0, 0, 0, 130));
}

CNavigationMenu::CNavigationMenu()
    : _eCurrentState(NAV_CORE_LIST_ROOT), _ePreviousState(NAV_CORE_LIST_ROOT), _pNavBar(new CItemListFrame),
      _pCoreDataDisplay(new CCoreDataFrame), _cSelectedGroup(0), _cSelectedSlot(0), _cSelectedFaction(0),
      _pSelectedPlayer(nullptr), _iLastIndex() {
    Place(_pNavBar, ZeroVector2(32.0f, 24.0f), ZeroVector2(192.0f, 432.0f));
    const float fLeftPos = _pNavBar->GetCenter().x + _pNavBar->GetWidth() * 0.5f + 5.0f;
    Place(_pCoreDataDisplay, ZeroVector2(ConvertAbsXToScreen(fLeftPos), 24.0f),
            ZeroVector2(ConvertAbsXToScreen(250.0f), ConvertAbsYToScreen(220.0f)));
    SetState(NAV_CORE_LIST_ROOT);
}

CNavigationMenu::~CNavigationMenu() {
    delete _pNavBar;
    delete _pCoreDataDisplay;
}

void CNavigationMenu::Render(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) {
    CFrame::Render(pCamera, mParentMatrix);
    if (!pCamera)
        return;
    _pNavBar->Render(pCamera, mParentMatrix);
    if (_eCurrentState == NAV_CORE_LIST ||
            (_eCurrentState >= NAV_FACTION_CORE_LIST && _eCurrentState <= NAV_PLAYER_CORE_LIST))
        _pCoreDataDisplay->Render(pCamera, mParentMatrix);
}

void CNavigationMenu::Update(float fElapsedTime) {
    const int iIndex = _pNavBar->GetSelectedIndex(), iTop = _pNavBar->_iLastTopItem;
    LoadItemListData(_eCurrentState);
    _pNavBar->SetSelectedIndex(iIndex);
    _pNavBar->_iLastTopItem = iTop;  // the original starts at the top again each time, so that the list jumps
    _pNavBar->Update(fElapsedTime);
    switch (_eCurrentState) {
    case NAV_CORE_LIST:
    case NAV_FACTION_CORE_LIST:
    case NAV_SLOT_CORE_LIST:
    case NAV_GROUP_CORE_LIST:
    case NAV_PLAYER_CORE_LIST: {
        CItemListNode *pItem = _pNavBar->GetSelectedItem();
        _pCoreDataDisplay->SetCore(pItem ? pItem->GetCore() : nullptr);
        _pCoreDataDisplay->Update(fElapsedTime);
        break;
    }
    default:
        break;
    }
}

void CNavigationMenu::HandleKeyEvent(InputKeyEvent &Event) {
    bool bBack = false, bSelect = false;
    if (Event._Type == INPUT_KEY_EVENT_DOWN) {
        switch (Event._VirtualKey) {
        case 0x08:  // backspace
        case 0x25:  // left
        case 0x64:  // numpad 4
            bBack = true;
            break;
        case 0x0d:  // enter
        case 0x27:  // right
        case 0x66:  // numpad 6
        case 0x6c:
            bSelect = true;
            break;
        }
    }
    CItemListNode *pItem = _pNavBar->GetSelectedItem();
    const char *pText = pItem ? pItem->GetText() : nullptr;
    const auto choose = [&](CRC &cSelected, TNavMenuState eState) {
        if (bBack) {
            SetState(NAV_CORE_LIST_ROOT);
        } else if (bSelect && pText) {
            cSelected = debug_names::Value(pText);
            SetState(eState);
        }
    };
    const auto coreList = [&](TNavMenuState eBack) {
        if (bBack)
            SetState(eBack);
        else if (bSelect && _pCoreDataDisplay->GetCore())
            SetState(NAV_CORE_COMMANDS);
    };
    switch (_eCurrentState) {
    case NAV_CORE_LIST_ROOT: {
        if (!bSelect || !pText)
            break;
        static const TNavMenuState eStates[] = {NAV_FACTION_LIST, NAV_SLOT_LIST, NAV_GROUP_LIST, NAV_CORE_LIST,
                NAV_PLAYER_LIST};
        for (int i = 0; i < 5; i++) {
            if (!str::Compare(pText, kLists[i])) {
                SetState(eStates[i]);
                break;
            }
        }
        break;
    }
    case NAV_FACTION_LIST:
        choose(_cSelectedFaction, NAV_FACTION_CORE_LIST);
        break;
    case NAV_SLOT_LIST:
        choose(_cSelectedSlot, NAV_SLOT_CORE_LIST);
        break;
    case NAV_GROUP_LIST:
        choose(_cSelectedGroup, NAV_GROUP_CORE_LIST);
        break;
    case NAV_PLAYER_LIST:
        if (bBack) {
            SetState(NAV_CORE_LIST_ROOT);
        } else if (bSelect && pText) {
            _pSelectedPlayer = pItem->GetPlayer();
            SetState(NAV_PLAYER_CORE_LIST);
        }
        break;
    case NAV_CORE_LIST:
        coreList(NAV_CORE_LIST_ROOT);
        break;
    case NAV_FACTION_CORE_LIST:
        coreList(NAV_FACTION_LIST);
        break;
    case NAV_SLOT_CORE_LIST:
        coreList(NAV_SLOT_LIST);
        break;
    case NAV_GROUP_CORE_LIST:
        coreList(NAV_GROUP_LIST);
        break;
    case NAV_PLAYER_CORE_LIST:
        coreList(NAV_PLAYER_LIST);
        break;
    case NAV_CORE_COMMANDS:
        if (bBack)
            SetState(_ePreviousState);
        else if (bSelect && pText && _pCoreDataDisplay->GetCore())
            debug_commands::ExecuteOnCore(_pCoreDataDisplay->GetCore(), pText);
        break;
    default:
        break;
    }
    _pNavBar->HandleKeyEvent(Event);
}

void CNavigationMenu::SetState(CNavigationMenu::TNavMenuState eNewState) {
    if (_eCurrentState >= 0 && _eCurrentState < NAV_STATES)
        _iLastIndex[_eCurrentState] = _pNavBar->GetSelectedIndex();
    _ePreviousState = _eCurrentState;
    _eCurrentState = eNewState;
    LoadItemListData(eNewState);
    if (_eCurrentState >= 0 && _eCurrentState < NAV_STATES)
        _pNavBar->SetSelectedIndex(_iLastIndex[_eCurrentState]);
}

void CNavigationMenu::LoadItemListData(CNavigationMenu::TNavMenuState eState) {
    if (eState < 0 || eState >= NAV_STATES)
        return;
    _pNavBar->ClearItems();
    const auto add = [this](const ZeroList<CCore *> &cores) {
        for (auto *pNode = cores.GetFirst(); pNode; pNode = pNode->next)
            _pNavBar->AddItem(pNode->info);
    };
    const auto addGroup = [&](CRC cName) {
        if (const CGroupDefinition *pGroup = CGroupManager::Get().GetGroupDefinition(cName))
            add(pGroup->_coreList);
    };
    CFactionManager &factions = CFactionManager::Get();
    switch (eState) {
    case NAV_CORE_LIST_ROOT:
        for (const char *pName : kLists) {
            debug_names::Learn(pName);
            _pNavBar->AddItem(CRC(pName));
        }
        break;
    case NAV_FACTION_LIST:
        for (auto *pNode = factions._factionList.GetFirst(); pNode; pNode = pNode->next)
            _pNavBar->AddItem(pNode->info->_crcFactionName);
        break;
    case NAV_SLOT_LIST:
        for (auto *pNode = factions._slotList.GetFirst(); pNode; pNode = pNode->next)
            _pNavBar->AddItem(pNode->info->_crcSlotName);
        break;
    case NAV_GROUP_LIST:
        for (auto *pNode = CGroupManager::Get()._groupDefList.GetFirst(); pNode; pNode = pNode->next)
            _pNavBar->AddItem(pNode->info->_crcGroupName);
        break;
    case NAV_CORE_LIST:
        add(CSpawnManager::Get()._CoreList);
        break;
    case NAV_PLAYER_LIST:
        for (auto *pNode = CPlayerManager::Get()._PlayerList.GetFirst(); pNode; pNode = pNode->next)
            _pNavBar->AddItem(pNode->info);
        break;
    case NAV_FACTION_CORE_LIST:
        for (auto *pNode = CSpawnManager::Get()._CoreList.GetFirst(); pNode; pNode = pNode->next)
            if (pNode->info->_cFaction == _cSelectedFaction)
                _pNavBar->AddItem(pNode->info);
        break;
    case NAV_SLOT_CORE_LIST:
        if (const CSlot *pSlot = factions.GetSlot(_cSelectedSlot))
            for (auto *pNode = pSlot->_GroupNames.GetFirst(); pNode; pNode = pNode->next)
                addGroup(pNode->info);
        break;
    case NAV_GROUP_CORE_LIST:
        addGroup(_cSelectedGroup);
        break;
    case NAV_CORE_COMMANDS:
        for (const char *pName : kCommands) {
            debug_names::Learn(pName);
            _pNavBar->AddItem(CRC(pName));
        }
        break;
    case NAV_PLAYER_CORE_LIST:
        if (_pSelectedPlayer)
            add(_pSelectedPlayer->_controlledCoreList);
        break;
    default:
        break;
    }
}

}  // namespace fswth
