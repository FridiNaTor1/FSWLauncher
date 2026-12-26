#include "fswth/libraries/menu/controls/CUIVariableTextControl.h"

#include <cstdio>
#include <algorithm>

#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/runtime/strings.h"

namespace fswth {

CUIVariableTextControl::CUIVariableTextControl() : _datatype(eUnicodeString), _dataKeyCRC("none"), _data(), _length(-1) {
    _type = 6;
}

CUIVariableTextControl::~CUIVariableTextControl() {}

void CUIVariableTextControl::SetDataType(TVariableType type) {
    _datatype = type;
}

void CUIVariableTextControl::SetDataKey(CRC key) {
    _dataKeyCRC = key;
    SetDataFromCRC();
}

void CUIVariableTextControl::SetDataKeyOnly(CRC crc) {
    _dataKeyCRC = crc;
}

void CUIVariableTextControl::SetData(void *pData) {
    // ePtrUnicodeString: the original keeps the address of this argument, which no caller can use; the text itself is
    // what they hand over.
    _data._pIntData = static_cast<const int *>(pData);
}

void CUIVariableTextControl::SetLength(int length) {
    _length = length;
}

TVariableType CUIVariableTextControl::GetDataType() {
    return _datatype;
}

CRC CUIVariableTextControl::GetDataKey() {
    return _dataKeyCRC;
}

void *CUIVariableTextControl::GetData() {
    CUIDataRegistry &registry = CUIDataRegistry::Get();
    switch (_datatype) {
    case eInt:
    case eTime:
        return const_cast<int *>(registry.GetInt(_dataKeyCRC));
    case eFloat:
        return const_cast<float *>(registry.GetFloat(_dataKeyCRC));
    case eUnicodeString:
        return const_cast<wchar *>(registry.GetUnicodeString(_dataKeyCRC));
    case ePtrUnicodeString: {
        wchar **ppText = registry.GetPtrUnicodeString(_dataKeyCRC);
        return ppText ? *ppText : nullptr;
    }
    case eAsciiString:
        return registry.GetString(_dataKeyCRC);
    }
    return nullptr;
}

int CUIVariableTextControl::GetLength() {
    return _length;
}

void CUIVariableTextControl::GetDataString(ZeroWideStrT<1024> &data) {
    SetDataStringFromData(data);
}

void CUIVariableTextControl::Load(ZeroFile *file, CUIControl *pParent) {
    file->Read32(&_datatype, 4, 1);
    file->Read32(&_dataKeyCRC, 4, 1);
    SetDataFromCRC();
    CUIStaticTextControl::Load(file, pParent);
}

void CUIVariableTextControl::DuplicateMembers(CUIControl *pControl) {
    CUIStaticTextControl::DuplicateMembers(pControl);
    auto *pText = static_cast<CUIVariableTextControl *>(pControl);
    pText->_datatype = _datatype;
    pText->_dataKeyCRC = _dataKeyCRC;
    pText->SetDataFromCRC();
}

void CUIVariableTextControl::Render(ZeroCamera *pCam, ZeroMatrix &parentMatrix) {
    if (!pCam)
        return;
    ZeroWideStrT<1024> text;
    SetDataStringFromData(text);
    Draw(text, parentMatrix, _length);
}

float CUIVariableTextControl::GetWidth() {
    CUIFont *pFont = CUIFont::GetFont(_fontCRC);
    if (!pFont)
        return 0.0f;
    ZeroWideStrT<1024> text;
    SetDataStringFromData(text);
    int width = static_cast<int>(640.0 / ZeroVideo::GetVideo()->GetWidth() * pFont->GetWidth(text, true, -1));
    if (_bTextWrap) {
        if (width >= _maxPixelsOnALine)
            width = _maxPixelsOnALine;
        int flags = 0, height = 0;
        UpdateFlags(flags);
        pFont->CalcArea(text, width, height, flags, -1);
    }
    return static_cast<float>(width);
}

float CUIVariableTextControl::GetHeight() {
    CUIFont *pFont = CUIFont::GetFont(_fontCRC);
    if (!pFont)
        return 0.0f;
    ZeroWideStrT<1024> text;
    SetDataStringFromData(text);
    const float height = text.GetLength() < 1 ? 0.0f : static_cast<float>(pFont->_header._nHeight) * CUIFont::s_FontScale;
    return 480.0f / static_cast<float>(ZeroVideo::GetVideo()->GetHeight()) * height;
}

void CUIVariableTextControl::SetDataFromCRC() {
    _data._pIntData = nullptr;
    if (_dataKeyCRC == CRC())
        return;
    CUIDataRegistry &registry = CUIDataRegistry::Get();
    switch (_datatype) {
    case eInt:
    case eTime:
        _data._pIntData = registry.GetInt(_dataKeyCRC);
        break;
    case eFloat:
        _data._pFloatData = registry.GetFloat(_dataKeyCRC);
        break;
    case eUnicodeString:
        _data._pWideStrData = registry.GetUnicodeString(_dataKeyCRC);
        break;
    case ePtrUnicodeString:
        _data._pPtrWideStrData = registry.GetPtrUnicodeString(_dataKeyCRC);
        break;
    case eAsciiString:
        _data._pStrData = registry.GetString(_dataKeyCRC);
        break;
    }
}

void CUIVariableTextControl::SetDataStringFromData(ZeroWideStrT<1024> &dataString) {
    SetDataFromCRC();
    if (!_data._pIntData)
        return;
    char number[64];
    switch (_datatype) {
    case eInt:
        std::snprintf(number, sizeof number, "%d", *_data._pIntData);
        dataString.Set(number);
        break;
    case eFloat:
        std::snprintf(number, sizeof number, "%.2f", static_cast<double>(*_data._pFloatData));
        dataString.Set(number);
        break;
    case eTime: {
        // The original's idea of a time: the rest of the milliseconds only.
        const int rest = *_data._pIntData % 1000;
        std::snprintf(number, sizeof number, "%d:%d:%d", rest % 60 % 60, rest % 60, rest);
        dataString.Set(number);
        break;
    }
    case eUnicodeString: {
        wchar part[1024];
        str::Copy(part, _data._pWideStrData, _length == -1 ? 1024 : std::clamp(_length + 1, 1, 1024));
        dataString.Set(part);
        break;
    }
    case ePtrUnicodeString:
        if (*_data._pPtrWideStrData)
            dataString.Set(*_data._pPtrWideStrData);
        break;
    case eAsciiString: {
        char part[1024];
        str::Copy(part, _data._pStrData, _length == -1 ? 1024 : std::clamp(_length + 1, 1, 1024));
        dataString.Set(part);
        break;
    }
    }
}

}  // namespace fswth
