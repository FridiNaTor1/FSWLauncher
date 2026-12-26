#include "fswth/libraries/menu/controls/CUITextEntryControl.h"

#include "fswth/libraries/menu/controls/CUIDefaultCallbacks.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/runtime/strings.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

CUITextItem::CUITextItem(CRC textCRC) {
    _image._bUseDimensions = true;
    _notselectedimage._bUseDimensions = true;
    _image._visibleFlag = 2;
    _notselectedimage._visibleFlag = 3;
    _text._visibleFlag = 0;
    _text._textKeyCRC = textCRC;
    _text._textCallBack = CUIDefaultCallbacks::DefaultTextCallBack;
    for (CUIControl *pChild : {static_cast<CUIControl *>(&_image), static_cast<CUIControl *>(&_notselectedimage), static_cast<CUIControl *>(&_text)}) {
        pChild->_pParent = this;
        _ControlList.Append(pChild);
    }
}

// The three controls are members: the list must not delete them.
CUITextItem::~CUITextItem() {
    _ControlList.RemoveAll();
}

void CUITextItem::UpdateHeirarchy(unsigned int dt, const ZeroMatrix &parentMatrix, float currentChildOffset,
        bool bCallBack) {
    _ModelToScreen = _mat;
    ZeroVector3 position = _ModelToScreen.posit___;
    HandleJustification(position, parentMatrix);
    _ModelToScreen.posit___ = ZeroVector4(position, 1.0f);
    CUIControl::UpdateHeirarchy(dt, _ModelToScreen * parentMatrix, currentChildOffset, bCallBack);
}

void CUITextItem::Render(ZeroCamera *pCam, ZeroMatrix &parentMatrix) {
    if (!Visible(0, true) || !pCam)
        return;
    for (auto it = _ControlList.GetHead(); it; ++it)
        if (*it)
            (*it)->RenderHeirarchy(pCam, false);
}

void CUITextItem::SetPosition(ZeroVector3 &position) {
    _image.SetPosition(position);
    _notselectedimage.SetPosition(position);
    const float width = _text.GetWidth(), height = _text.GetHeight();
    ZeroVector3 middle(_width * 0.5f - width * 0.5f + position.x, _height * 0.5f - height * 0.5f + position.y, position.z);
    _text.SetPosition(middle);
}

void CUITextItem::SetDimensions(float width, float height) {
    for (auto it = _ControlList.GetHead(); it; ++it) {
        if (*it) {
            (*it)->SetWidth(width);
            (*it)->SetHeight(height);
        }
    }
    _width = width;
    _height = height;
}

void CUITextItem::SetSelectedTexture(CRC textureCRC) {
    _image.SetTexture(textureCRC);
}

void CUITextItem::SetNotSelectedTexture(CRC textureCRC) {
    _notselectedimage.SetTexture(textureCRC);
}

void CUITextItem::SetTextCRC(CRC crc) {
    _text._textKeyCRC = crc;
}

void CUITextItem::SetFont(CRC fontCRC) {
    _text._fontCRC = fontCRC;
}

void CUITextItem::SetTextCallback(const wchar *(*textCallBack)(CRC)) {
    _text._textCallBack = textCallBack;
}

void CUITextItem::DuplicateMembers(CUIControl *pControl) {
    CUIControl::DuplicateMembers(pControl);
}

CRC CUITextItem::GetSelectedTexture() {
    return _image._filename;
}

CRC CUITextItem::GetNotSelectedTexture() {
    return _notselectedimage._filename;
}

CRC CUITextItem::GetFont() {
    return _text._fontCRC;
}

CUITextEntryControl::CUITextEntryControl() {
    _type = 8;
    _bFirstTime = false;
    Initialise();
    _noOfColumns = 7;
}

CUITextEntryControl::~CUITextEntryControl() {}

void CUITextEntryControl::SetColumnCount(int cols) {
    _noOfColumns = cols;
}

void CUITextEntryControl::SetSelectedTexture(CRC textureName) {
    for (CUITextItem &item : _items)
        item.SetSelectedTexture(textureName);
}

void CUITextEntryControl::SetNotSelectedTexture(CRC textureName) {
    for (CUITextItem &item : _items)
        item.SetNotSelectedTexture(textureName);
}

void CUITextEntryControl::SetSelected(bool flag, int x, int y) {
    _bSelected = flag;
}

void CUITextEntryControl::SetEnterCallback(void (*callback)()) {
    _enterCallback = callback;
}

void CUITextEntryControl::SetEnterCallbackCRC(CRC crc) {
    _enterCallbackCRC = crc;
}

void CUITextEntryControl::SetDataKeyCRC(CRC crc) {
    _dataKeyCRC = crc;
}

void CUITextEntryControl::SetDataLength(int length) {
    _dataLength = length;
}

void CUITextEntryControl::SetFont(CRC fontCRC) {
    for (CUITextItem &item : _items)
        item._text._fontCRC = fontCRC;
    SetChildrenPosition();
}

void CUITextEntryControl::SetTextCallback(const wchar *(*SetTextCallback)(CRC)) {
    for (CUITextItem &item : _items)
        item._text._textCallBack = SetTextCallback;
    SetChildrenPosition();
}

void CUITextEntryControl::SetWidth(float width) {
    _width = width;
    SetChildrenPosition();
}

void CUITextEntryControl::SetHeight(float height) {
    _height = height;
    SetChildrenPosition();
}

void CUITextEntryControl::SetPosition(ZeroVector3 &pos) {
    _mat.posit___ = ZeroVector4(pos, 1.0f);
    SetChildrenPosition();
}

void CUITextEntryControl::SetColor(ZeroColor &col) {
    _color = col;
    SetChildrenColor(col);
}

void CUITextEntryControl::SetChildrenColor(ZeroColor &col) {
    for (CUITextItem &item : _items)
        item.SetColor(col);
}

void CUITextEntryControl::SetFirstTimeFlag(bool flag) {
    _bFirstTime = flag;
    _items[_currentChar].SetSelected(false, 0, 0);
    _currentChar = eEnter;
    _items[_currentChar].SetSelected(true, 0, 0);
}

CRC CUITextEntryControl::GetSelectedTexture() {
    return _items[0]._image._filename;
}

CRC CUITextEntryControl::GetNotSelectedTexture() {
    return _items[0]._notselectedimage._filename;
}

void (*CUITextEntryControl::GetEnterCallback())() {
    return _enterCallback;
}

CRC CUITextEntryControl::GetEnterCallbackCRC() {
    return _enterCallbackCRC;
}

CRC CUITextEntryControl::GetDataKeyCRC() {
    return _dataKeyCRC;
}

int CUITextEntryControl::GetDataLength() {
    return _dataLength;
}

CRC CUITextEntryControl::GetFont() {
    return _items[0]._text._fontCRC;
}

int CUITextEntryControl::GetColumnCount() {
    return _noOfColumns;
}

void CUITextEntryControl::UpdateHeirarchy(unsigned int dt, const ZeroMatrix &parentMatrix, float currentChildOffset,
        bool bCallBack) {
    CUIControl::UpdateHeirarchy(dt, parentMatrix, currentChildOffset, bCallBack);
    for (CUITextItem &item : _items)
        item.UpdateHeirarchy(dt, _ModelToScreen, currentChildOffset, bCallBack);
}

void CUITextEntryControl::Render(ZeroCamera *pCam, ZeroMatrix &parentMatrix) {
    if (!pCam)
        return;
    for (CUITextItem &item : _items)
        item.Render(pCam, parentMatrix);
}

void CUITextEntryControl::Update(unsigned int dt) {
    const CUIInputSystem &input = CUIInputSystem::Get();
    if (_bFirstTime && !input._bUsed[CUIInputSystem::eAction] && CUIInputSystem::Get()._bEvents[CUIInputSystem::eAction]) {
        // The first letter replaces what is there.
        wchar *text = const_cast<wchar *>(CUIDataRegistry::Get().GetUnicodeString(_dataKeyCRC));
        if (text && text[0] && _currentChar != eEnter)
            text[0] = 0;
        _bFirstTime = false;
    }
    if (_bSelected) {
        GetCursorPosition();
        AddChar();
    }
    CUIControl::Update(dt);
}

void CUITextEntryControl::GetCursorPosition() {
    static CUIPoint oldMouseP;
    CUIInputSystem &input = CUIInputSystem::Get();
    const int previous = _currentChar;
    if (oldMouseP != input._mousepos) {
        // (the original never keeps the position, so once the mouse was moved the pad was not asked any more)
        oldMouseP = input._mousepos;
        const ZeroVector3 position(static_cast<float>(input._mousepos.x), static_cast<float>(input._mousepos.y), 0.0f);
        for (int i = 0; i < eCharacterCount; i++) {
            if (_items[i].GetSelectedControl(position)) {
                _currentChar = i;
                break;
            }
        }
    } else {
        const int rows = eCharacterCount / _noOfColumns;
        const int rest = eCharacterCount % _noOfColumns;
        int row = _currentChar / _noOfColumns;
        int column = _currentChar % _noOfColumns;
        const bool lastRow = row == rows && eCharacterCount - rest <= _currentChar;
        // The last row has fewer and wider places.
        if (input.QueryAndClearEvent(CUIInputSystem::eDown)) {
            if (lastRow)
                column = _noOfColumns / rest * column + rest / 2;
            row = row < rows ? row + 1 : 0;
            if (row >= rows)
                column /= _noOfColumns / rest;
        }
        if (input.QueryAndClearEvent(CUIInputSystem::eUp)) {
            if (row == rows && eCharacterCount - rest <= _currentChar)
                column = _noOfColumns / rest * column + rest / 2;
            row = row < 1 ? (rest > 0 ? rows : rows - 1) : row - 1;
            if (row >= rows)
                column /= _noOfColumns / rest;
        }
        if (input.QueryAndClearEvent(CUIInputSystem::eLeft)) {
            if (column < 1) {
                column = _noOfColumns - 1;
                if (_noOfColumns * row + column >= eCharacterCount)
                    column = (eCharacterCount - 1) % _noOfColumns;
            } else {
                column--;
            }
        }
        if (input.QueryAndClearEvent(CUIInputSystem::eRight)) {
            column++;
            if (column >= _noOfColumns || _noOfColumns * row + column >= eCharacterCount)
                column = 0;
        }
        _currentChar = std::min(column + _noOfColumns * row, static_cast<int>(eCharacterCount) - 1);
    }
    _items[previous].SetSelected(false, 0, 0);
    _items[_currentChar].SetSelected(true, 0, 0);
}

void CUITextEntryControl::AddChar() {
    CUIInputSystem &input = CUIInputSystem::Get();
    TypeChar();
    const bool erase = input.QueryAndClearEvent(CUIInputSystem::eDelete);
    if (!input.QueryAndClearEvent(CUIInputSystem::eAction) && !input.QueryAndClearEvent(CUIInputSystem::eStart) && !erase)
        return;
    wchar *text = const_cast<wchar *>(CUIDataRegistry::Get().GetUnicodeString(_dataKeyCRC));
    if (!erase && _currentChar == eEnter) {
        if (text && text[0] && _enterCallback)
            _enterCallback();
        return;
    }
    if (_dataKeyCRC == CRC("none") || !text)
        return;
    const int length = str::Len(text);
    if (erase || _currentChar == eBackSpace) {
        if (length > 0)
            text[length - 1] = 0;
        return;
    }
    if (_currentChar == eSpace && length == 0)
        return;
    if (length < _dataLength) {
        text[length] = static_cast<wchar>(_currentChar == eSpace ? ' ' : _currentChar < e0 ? (_bSmall ? 'a' : 'A') + _currentChar : '0' + _currentChar - e0);
        text[length + 1] = 0;
    }
}

// The port's own: letters from the keyboard. The place on the grid goes to "Accept", so that Enter is that.
void CUITextEntryControl::TypeChar() {
    CUIInputSystem &input = CUIInputSystem::Get();
    const bool typed = input.QueryAndClearEvent(CUIInputSystem::eCharDown);
    const bool erase = input.QueryAndClearEvent(CUIInputSystem::eErase);
    wchar *text = _dataKeyCRC == CRC("none") ? nullptr : const_cast<wchar *>(CUIDataRegistry::Get().GetUnicodeString(_dataKeyCRC));
    if (!text || (!typed && !erase))
        return;
    int length = str::Len(text);
    if (erase && length > 0)
        text[--length] = 0;
    wchar c = input._szChar;
    const bool bSmall = c >= 'a' && c <= 'z';
    if (bSmall)
        c = static_cast<wchar>(c - 'a' + 'A');
    if (typed && ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ')) {
        if (_bFirstTime)
            text[length = 0] = 0;
        if (length < _dataLength && (c != ' ' || length > 0)) {
            text[length] = bSmall && _bBothCases ? static_cast<wchar>(c - 'A' + 'a') : c;
            text[length + 1] = 0;
        }
    }
    _bFirstTime = false;
    _items[_currentChar].SetSelected(false, 0, 0);
    _currentChar = eEnter;
    _items[_currentChar].SetSelected(true, 0, 0);
}

static const wchar *SmallLetter(CRC key) {
    static wchar letters[26][2];
    const wchar *text = LocationGetString(key);
    if (!text || text[0] < 'A' || text[0] > 'Z' || text[1])
        return text;
    wchar *small = letters[text[0] - 'A'];
    small[0] = static_cast<wchar>(text[0] - 'A' + 'a');
    return small;
}

void CUITextEntryControl::SetSmallLetters(bool bSmall) {
    _bBothCases = true;
    _bSmall = bSmall;
    for (int i = eA; i <= eZ; i++)
        _items[i].SetTextCallback(bSmall ? SmallLetter : CUIDefaultCallbacks::DefaultTextCallBack);
    SetChildrenPosition();
}

void CUITextEntryControl::DuplicateMembers(CUIControl *pControl) {
    auto *pEntry = static_cast<CUITextEntryControl *>(pControl);
    pEntry->_enterCallbackCRC = _enterCallbackCRC;
    pEntry->_dataKeyCRC = _dataKeyCRC;
    pEntry->_dataLength = _dataLength;
    pEntry->_enterCallback = _enterCallback;
    pEntry->_noOfColumns = _noOfColumns;
    pEntry->_currentChar = _currentChar;
    for (int i = 0; i < eCharacterCount; i++)
        _items[i].DuplicateMembers(&pEntry->_items[i]);
}

void CUITextEntryControl::Load(ZeroFile *file, CUIControl *pParent) {
    Initialise();
    file->Read32(&_enterCallbackCRC, 4, 1);
    if (_enterCallbackCRC != CRC("none"))
        _enterCallback = CUIDataRegistry::Get().GetCallback(_enterCallbackCRC);
    file->Read32(&_dataKeyCRC, 4, 1);
    file->Read32(&_dataLength, 4, 1);
    file->Read32(&_noOfColumns, 4, 1);
    file->Read32(&_currentChar, 4, 1);
    const CRC selected = ReadUIName(file);
    const CRC notSelected = ReadUIName(file);
    const CRC font = ReadUIName(file);
    SetSelectedTexture(selected);
    SetNotSelectedTexture(notSelected);
    SetFont(font);
    CUIControl::Load(file, pParent);
    SetChildrenPosition();
    ZeroColor color = _color;
    SetChildrenColor(color);
    _bFirstTime = true;
}

void CUITextEntryControl::Initialise() {
    const CRC root("ui.globals.chars.");
    const auto key = [&](const char *name) {
        CRC crc = root;
        crc.Append(name);
        return crc;
    };
    for (int i = 0; i < 36; i++) {
        const char name[2] = {static_cast<char>(i < 26 ? 'A' + i : '0' + i - 26), 0};
        _items[i]._text._textKeyCRC = key(name);
    }
    _items[eSpace]._text._textKeyCRC = key("Spc");
    _items[eBackSpace]._text._textKeyCRC = key("Del");
    _items[eEnter]._text._textKeyCRC = key("Acc");
    _dataKeyCRC = CRC("none");
    _currentChar = 0;
    _enterCallback = nullptr;
    _dataLength = 16;
    _enterCallbackCRC = CRC("none");
}

void CUITextEntryControl::SetChildrenPosition() {
    const int rows = eCharacterCount / _noOfColumns;
    const int rest = eCharacterCount % _noOfColumns;
    const float height = _height / static_cast<float>(rows + 1);
    int column = 0, row = 0;
    for (CUITextItem &item : _items) {
        // The second row is wider than the others.
        const float left = row == 1 ? -25.0f : 0.0f;
        const float width = (row == 1 ? _width + 50.0f : _width) / static_cast<float>(row < rows ? _noOfColumns : rest);
        item.SetDimensions(width, height);
        ZeroVector3 position(static_cast<float>(column) * width + left, static_cast<float>(row) * height, 0.0f);
        item.SetPosition(position);
        if (column == _noOfColumns - 1) {
            column = 0;
            row++;
        } else {
            column++;
        }
    }
}

}  // namespace fswth
