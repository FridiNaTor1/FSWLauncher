#include "fswth/libraries/menu/controls/CUIButton.h"

#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/menu/menu/CUIMenuManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"

namespace fswth {

CUIButton::CUIButton() : _nextMenuCRC("DONOTHING") {
    _type = 7;
}

CUIButton::~CUIButton() {}

void CUIButton::DuplicateMembers(CUIControl *pControl) {
    CUIControl::DuplicateMembers(pControl);
    static_cast<CUIButton *>(pControl)->_nextMenuCRC = _nextMenuCRC;
    pControl->_type = _type;
}

void CUIButton::SetNextMenuCRC(CRC crc) {
    _nextMenuCRC = crc;
}

CRC CUIButton::GetNextMenuCRC() {
    return _nextMenuCRC;
}

void CUIButton::Update(unsigned int dt) {
    CUIControl::Update(dt);
    if (!_bSelected || _nextMenuCRC == CRC("DONOTHING"))
        return;
    CUIInputSystem &input = CUIInputSystem::Get();
    if (!input.QueryAndClearEvent(CUIInputSystem::eAction) && !input.QueryAndClearEvent(CUIInputSystem::eStart))
        return;
    if (_nextMenuCRC == CRC("Back"))
        CUIMenuManager::Get().GoBack();
    else
        CUIMenuManager::Get().LaunchMenu(_nextMenuCRC);
}

void CUIButton::Load(ZeroFile *file, CUIControl *pParent) {
    file->Read32(&_nextMenuCRC, 4, 1);
    CUIControl::Load(file, pParent);
}

}  // namespace fswth
