#include "fswth/libraries/menu/menu/CUIMenu.h"

#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/libraries/menu/menu/CUIMenuManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/runtime/unported.h"

namespace fswth {

CUIMenu::CUIMenu() : _backMenu("DONOTHING"), _directory("none") {
    _type = 3;
}

CUIMenu::~CUIMenu() {}

void CUIMenu::SetBackMenuNameCRC(CRC name) {
    _backMenu = name;
}

void CUIMenu::AddMenuItem(CUIControl *menuItem) {
    if (CUIMenuItemList *pList = GetMenuItemList())
        pList->AddChild(menuItem);
}

CRC CUIMenu::GetBackMenuName() {
    return _backMenu;
}

void CUIMenu::Update(unsigned int dt) {
    for (auto it = _ControlList.GetHead(); it; ++it)
        if (*it)
            (*it)->Update(dt);
}

void CUIMenu::Render(ZeroCamera *pCam, ZeroMatrix &parentMatrix) {}

void CUIMenu::Load(ZeroFile *file, CUIControl *pParent) {
    file->Read32(&_backMenu, 4, 1);
    CUIControl::Load(file, pParent);
}

void CUIMenu::DuplicateMembers(CUIControl *pControl) {
    CUIControl::DuplicateMembers(pControl);
    static_cast<CUIMenu *>(pControl)->_backMenu = _backMenu;
}

void CUIMenu::GoBack() {
    if (CUIInputSystem::Get().QueryAndClearEvent(CUIInputSystem::eBack))
        CUIMenuManager::Get().GoBack();
}

int CUIMenu::GetSelectedControlIndex() {
    CUIMenuItemList *pList = GetMenuItemList();
    return pList ? std::max(0, pList->GetSelectedItemIndex()) : 0;
}

CUIMenuItemList *CUIMenu::GetMenuItemList() {
    for (auto it = _ControlList.GetHead(); it; ++it)
        if (*it && (*it)->_type == 5)
            return static_cast<CUIMenuItemList *>(*it);
    return nullptr;
}

bool CUIMenu::Create() {
    UNPORTED_RETURN("CUIMenu::Create", bool);  // no menu is made this way
}

bool CUIMenu::Create(void *ptr) {
    UNPORTED_RETURN("CUIMenu::Create", bool);  // no menu is made this way
}

bool CUIMenu::Load() {
    UNPORTED_RETURN("CUIMenu::Load", bool);  // no menu is made this way
}

void CUIMenu::MoveNext() {}

void CUIMenu::MovePrev() {}

void CUIMenu::SetDirectory(CRC value) {
    _directory = value;  // inlined
}

CRC CUIMenu::GetDirectory() {
    return _directory;  // inlined
}

}  // namespace fswth
