#include "fswth/libraries/menu/menu/CUIMenuManager.h"

#include "fswth/libraries/menu/controls/CUIButton.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/menu/controls/CUIImageControl.h"
#include "fswth/libraries/menu/controls/CUILineControl.h"
#include "fswth/libraries/menu/controls/CUIRectangle.h"
#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/menu/controls/CUITextEditControl.h"
#include "fswth/libraries/menu/controls/CUITextEntryControl.h"
#include "fswth/libraries/menu/controls/CUIVariableTextControl.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

local_players::PerShell<CUIMenuManager *> CUIMenuManager::s_pMenuManager;

CUIMenuManager &CUIMenuManager::Get() {
    return **s_pMenuManager;
}

void CUIMenuManager::Init() {
    delete *s_pMenuManager;
    *s_pMenuManager = new CUIMenuManager;
}

void CUIMenuManager::Cleanup() {
    delete *s_pMenuManager;
    *s_pMenuManager = nullptr;
}

bool CUIMenuManager::LaunchMenu(CRC menuNameCRC) {
    int menuIndex = 0;
    for (auto it = _Menus.GetHead(); it; ++it, menuIndex++) {
        if ((*it)->_nameCRC != menuNameCRC)
            continue;
        if ((*it)->_backMenu == CRC("CLEAR_STACK"))
            ClearMenuStack();
        return LaunchMenu(menuIndex);
    }
    return false;
}

bool CUIMenuManager::LaunchMenu(int menuIndex) {
    auto *entry = _MenuStack.first;
    while (entry && entry->info != menuIndex)
        entry = entry->next;
    if (entry) {
        while (_MenuStack.last != entry)
            _MenuStack.Remove(_MenuStack.last);
    } else {
        _MenuStack.Append(menuIndex);
        _currentMenu = _MenuStack.count - 1;
    }
    if (CUIMenu *pMenu = GetTopMenu())
        pMenu->ResetTimes();
    return true;
}

void CUIMenuManager::ClearMenuStack() {
    _MenuStack.RemoveAll();
    _currentMenu = 0;
}

void CUIMenuManager::ClearErrorMenuStack() {
    _ErrorMenuStack.RemoveAll();
    _currentErrorMenu = 0;
}

void CUIMenuManager::AddMenu(CUIMenu *pMenu) {
    _Menus.Append(pMenu);
}

void CUIMenuManager::GoBack() {
    CUIMenu *pMenu = GetTopMenu();
    if (!pMenu)
        return;
    const CRC backMenu = pMenu->_backMenu;
    if (backMenu == CRC("DONOTHING"))
        return;
    if (backMenu == CRC("BACK")) {
        _MenuStack.Remove(_MenuStack.last);
        if (_MenuStack.last)
            LaunchMenu(_MenuStack.last->info);
    } else if (backMenu != CRC("CLEAR_STACK")) {
        LaunchMenu(backMenu);
    }
}

bool CUIMenuManager::MenuItemHasFocus() {
    CUIMenu *pMenu = GetTopMenu();
    CUIMenuItemList *pList = pMenu ? pMenu->GetMenuItemList() : nullptr;
    return pList && pList->AnyControlHasFocus();
}

int CUIMenuManager::GetMenuCount() {
    return _MenuStack.count;
}

int CUIMenuManager::GetErrorMenuCount() {
    return _ErrorMenuStack.count;
}

// Controls are placed in the 640 x 480 of the menu, the tree's matrices are in pixels of the screen.
void CUIMenuManager::Update(unsigned int dt) {
    CUIMenu *pMenu = GetTopMenu();
    if (!pMenu)
        return;
    const float x = static_cast<float>(ZeroVideo::GetVideo()->GetWidth()) / pMenu->GetWidth();
    const float y = static_cast<float>(ZeroVideo::GetVideo()->GetHeight()) / pMenu->GetHeight();
    ZeroMatrix matrix = GetIdentityMatrix();
    matrix.front___.x *= x;
    matrix.front___.y *= x;
    matrix.front___.z *= x;
    matrix.up___.x *= y;
    matrix.up___.y *= y;
    matrix.up___.z *= y;
    pMenu->UpdateHeirarchy(dt, matrix, 0.0f, true);
    pMenu->Update(dt);
    pMenu->UpdateHeirarchy(0, matrix, 0.0f, false);
}

void CUIMenuManager::Render(ZeroCamera *pCam) {
    if (!_isMenuRenderable) {
        _isMenuRenderable = true;
        return;
    }
    if (CUIMenu *pMenu = GetTopMenu())
        pMenu->RenderHeirarchy(pCam, false);
}

CUIMenu *CUIMenuManager::GetTopMenu() {
    if (!_MenuStack.last)
        return nullptr;
    auto *node = _Menus.GetNth(_MenuStack.last->info);
    return node ? node->info : nullptr;
}

CUIMenuManager::CUIMenuManager() : _poolsize(0), _currentMenu(0), _currentErrorMenu(0), _isMenuRenderable(true) {}

CUIMenuManager::~CUIMenuManager() {
    for (auto it = _Menus.GetHead(); it; ++it)
        delete *it;
    _Menus.RemoveAll();
}

CUIControl *CUIMenuManager::CreateControl(unsigned char type) {
    switch (type) {
    case 0:
        return new CUIControl;
    case 1:
        return new CUIStaticTextControl;
    case 2:
        return new CUIImageControl;
    case 3:
        return new CUIMenu;
    case 5:
        return new CUIMenuItemList;
    case 6:
        return new CUIVariableTextControl;
    case 7:
        return new CUIButton;
    case 8:
        return new CUITextEntryControl;
    case 9:
        return new CUILineControl;
    case 10:
        return new CUIRectangle;
    case 12:
        return new CUITextEditControl;
    }
    return nullptr;
}

bool CUIMenuManager::LoadControls(ZeroFile *file) {
    if (!file)
        return false;
    int major = 0, minor = 0, count = 0;
    file->Read32(&major, 4, 1);
    file->Read32(&minor, 4, 1);
    if (major != 0 || minor != 13)
        return false;
    file->Read32(&count, 4, 1);
    for (int i = 0; i < count; i++) {
        auto *pMenu = new CUIMenu;
        pMenu->Load(file, nullptr);
        _Menus.Append(pMenu);
    }
    return true;
}

void CUIMenuManager::LoadStrings(char *filename) {}

}  // namespace fswth
