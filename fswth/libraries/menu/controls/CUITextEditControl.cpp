#include "fswth/libraries/menu/controls/CUITextEditControl.h"

#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/runtime/strings.h"

namespace fswth {

// The texts the player writes are registered as constant strings, but they are the player's buffers.
static wchar *GetEditedText(CRC dataKeyCRC) {
    return const_cast<wchar *>(CUIDataRegistry::Get().GetUnicodeString(dataKeyCRC));
}

CUITextEditControl::CUITextEditControl()
    : _enterCallback(nullptr), _enterCallbackCRC("none"), _dataKeyCRC("none"), _dataLength(16), _bFirstTime(true) {
    _type = 12;
}

CUITextEditControl::~CUITextEditControl() {}

void CUITextEditControl::UpdateHeirarchy(unsigned int dt, const ZeroMatrix &parentMatrix, float currentChildOffset,
        bool bCallBack) {
    CUIControl::UpdateHeirarchy(dt, parentMatrix, currentChildOffset, bCallBack);
}

void CUITextEditControl::Render(ZeroCamera *pCam, ZeroMatrix &Matrix) {}

void CUITextEditControl::Update(unsigned int dt) {
    CUIInputSystem &input = CUIInputSystem::Get();
    if (_bSelected) {
        const bool charDown = !input._bUsed[CUIInputSystem::eCharDown] && CUIInputSystem::Get()._bEvents[CUIInputSystem::eCharDown];
        if (charDown) {
            // The first letter replaces what is there.
            if (_bFirstTime) {
                if (wchar *text = GetEditedText(_dataKeyCRC))
                    text[0] = 0;
                _bFirstTime = false;
            }
            AddChar();
            input.ClearEvents();
        }
        if (input.QueryAndClearEvent(CUIInputSystem::eErase)) {
            wchar *text = GetEditedText(_dataKeyCRC);
            const int length = text ? str::Len(text) : 0;
            if (length > 0)
                text[length - 1] = 0;
            input.ClearEvents();
        }
        if (!input._bUsed[CUIInputSystem::eAction] && CUIInputSystem::Get()._bEvents[CUIInputSystem::eAction] && _enterCallback)
            _enterCallback();
    }
    CUIControl::Update(dt);
}

void CUITextEditControl::AddChar() {
    CUIInputSystem &input = CUIInputSystem::Get();
    if (!input.QueryAndClearEvent(CUIInputSystem::eCharDown))
        return;
    wchar *text = GetEditedText(_dataKeyCRC);
    if (!text)
        return;
    const int length = str::Len(text);
    if (length < _dataLength) {
        text[length] = input._szChar;
        text[length + 1] = 0;
    }
}

void CUITextEditControl::SetEnterCallback(void (*callback)()) {
    _enterCallback = callback;
}

void CUITextEditControl::SetEnterCallbackCRC(CRC crc) {
    _enterCallbackCRC = crc;
}

void CUITextEditControl::SetDataKeyCRC(CRC crc) {
    _dataKeyCRC = crc;
}

void CUITextEditControl::SetDataLength(int len) {
    _dataLength = len;
}

void CUITextEditControl::SetFont(CRC fontCRC) {
    _fontCRC = fontCRC;
}

void CUITextEditControl::SetFirstTimeFlag(bool flag) {
    _bFirstTime = flag;
}

void CUITextEditControl::SetCursorCRC(CRC cursorCRC) {
    _cursor.SetTexture(cursorCRC);
}

void (*CUITextEditControl::GetEnterCallback())() {
    return _enterCallback;
}

CRC CUITextEditControl::GetEnterCallbackCRC() {
    return _enterCallbackCRC;
}

CRC CUITextEditControl::GetDataKeyCRC() {
    return _dataKeyCRC;
}

int CUITextEditControl::GetDataLength() {
    return _dataLength;
}

CRC CUITextEditControl::GetFont() {
    return _fontCRC;
}

CRC CUITextEditControl::GetCursor() {
    return _cursor._filename;
}

void CUITextEditControl::DuplicateMembers(CUIControl *pControl) {
    CUIControl::DuplicateMembers(pControl);
    auto *pEdit = static_cast<CUITextEditControl *>(pControl);
    pEdit->_fontCRC = _fontCRC;
    pEdit->_dataKeyCRC = _dataKeyCRC;
    pEdit->_dataLength = _dataLength;
    pEdit->_enterCallbackCRC = _enterCallbackCRC;
    pEdit->_enterCallback = _enterCallback;
    pEdit->_cursor.SetTexture(_cursor._filename);
    pEdit->_bFirstTime = _bFirstTime;
}

void CUITextEditControl::Load(ZeroFile *file, CUIControl *pParent) {
    _fontCRC = ReadUIName(file);
    file->Read32(&_dataKeyCRC, 4, 1);
    file->Read32(&_dataLength, 4, 1);
    file->Read32(&_enterCallbackCRC, 4, 1);
    if (_enterCallbackCRC != CRC("none"))
        _enterCallback = CUIDataRegistry::Get().GetCallback(_enterCallbackCRC);
    _cursor.SetTexture(ReadUIName(file));
    CUIControl::Load(file, pParent);
}

void CUITextEditControl::GetCursorPosition() {}

}  // namespace fswth
