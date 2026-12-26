#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"

#include "fswth/libraries/menu/controls/CUIDefaultCallbacks.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

// Text widths are in screen pixels, controls in the 640 x 480 of the menus.
static int ToMenuWidth(int pixels) {
    return static_cast<int>(640.0 / ZeroVideo::GetVideo()->GetWidth() * pixels);
}

CUIStaticTextControl::CUIStaticTextControl()
    : _fontCRC("none"), _textKeyCRC("none"), _textCallBack(CUIDefaultCallbacks::DefaultTextCallBack),
      _maxPixelsOnALine(50), _bShadow(0), _bOverrideAlpha(0), _bUnderLine(false), _bTextWrap(false),
      _bNeverUnderline(false), _bKeepFloat(false) {
    _type = 1;
    _horizJustification = 1;
}

void CUIStaticTextControl::SetKeyCRC(CRC keyCRC) {
    _textKeyCRC = keyCRC;
}

void CUIStaticTextControl::SetFont(CRC fontCRC) {
    _fontCRC = fontCRC;
}

void CUIStaticTextControl::SetTextCallback(const wchar *(*textCallBack)(CRC)) {
    _textCallBack = textCallBack;
}

void CUIStaticTextControl::SetUnderLineFlag(bool flag) {
    _bUnderLine = flag;
}

void CUIStaticTextControl::SetNeverUnderlineFlag(bool flag) {
    _bNeverUnderline = flag;
}

void CUIStaticTextControl::SetShadow(int flag) {
    _bShadow = flag;
}

void CUIStaticTextControl::SetOverrideAlphaFlag(int flag) {
    _bOverrideAlpha = flag;
}

void CUIStaticTextControl::SetKeepFloat(bool flag) {
    _bKeepFloat = flag;
}

CRC CUIStaticTextControl::GetKeyCRC() {
    return _textKeyCRC;
}

CRC CUIStaticTextControl::GetFontCRC() {
    return _fontCRC;
}

const wchar *(*CUIStaticTextControl::GetTextCallback())(CRC) {
    return _textCallBack;
}

bool CUIStaticTextControl::GetUnderLineFlag() {
    return _bUnderLine;
}

bool CUIStaticTextControl::GetNeverUnderlineFlag() {
    return _bNeverUnderline;
}

int CUIStaticTextControl::GetOverrideAlphaFlag() {
    return _bOverrideAlpha;
}

bool CUIStaticTextControl::GetKeepFloat() {
    return _bKeepFloat;
}

int CUIStaticTextControl::GetShadow() {
    return _bShadow;
}

float CUIStaticTextControl::GetWidth() {
    CUIFont *pFont = CUIFont::GetFont(_fontCRC);
    if (!pFont || !_textCallBack || _textKeyCRC == CRC("none"))
        return 0.0f;
    const wchar *text = _textCallBack(_textKeyCRC);
    int width = text ? ToMenuWidth(pFont->GetWidth(text, true, -1)) : 0;
    if (_bTextWrap) {
        if (width >= _maxPixelsOnALine)
            width = _maxPixelsOnALine;
        int flags = 0, height = 0;
        UpdateFlags(flags);
        if (text)
            pFont->CalcArea(text, width, height, flags, -1);
    }
    return static_cast<float>(width);
}

float CUIStaticTextControl::GetHeight() {
    CUIFont *pFont = CUIFont::GetFont(_fontCRC);
    if (!pFont || !_textCallBack || _textKeyCRC == CRC("none"))
        return 0.0f;
    return static_cast<float>(pFont->_header._nHeight) * CUIFont::s_FontScale * (480.0f / static_cast<float>(ZeroVideo::GetVideo()->GetHeight()));
}

bool CUIStaticTextControl::GetTextWrapFlag() {
    return _bTextWrap;
}

void CUIStaticTextControl::SetTextWrapFlag(bool flag) {
    _bTextWrap = flag;
}

int CUIStaticTextControl::GetMaxPixelsOnALine() {
    return _maxPixelsOnALine;
}

void CUIStaticTextControl::SetMaxPixelsOnALine(int pixels) {
    _maxPixelsOnALine = pixels;
}

void CUIStaticTextControl::RenderDebug(ZeroMatrix &parentMatrix) {
    ZeroVideo::GetVideo()->EasyScreenPoly(nullptr, parentMatrix.posit___.x - 2.0f, parentMatrix.posit___.y - 2.0f, 4.0f, 4.0f, ZeroColor(0xffff0000));
}

void CUIStaticTextControl::Render(ZeroCamera *pCam, ZeroMatrix &parentMatrix) {
    if (!pCam || !_textCallBack)
        return;
    if (const wchar *text = _textCallBack(_textKeyCRC))
        Draw(text, parentMatrix, -1);
}

void CUIStaticTextControl::UpdateFlags(int &flags) {
    flags = 0;
    if (_bUnderLine && !_bNeverUnderline)
        flags = CUIFont::FONT_UNDERLINE;
    if (_bSelected) {
        if (!_bNeverUnderline)
            flags |= CUIFont::FONT_UNDERLINE;
        flags |= CUIFont::FONT_BLUR;
    }
    if (_bShadow)
        flags |= CUIFont::FONT_SHADOW;
    if (!_bTextWrap)
        return;
    flags |= CUIFont::FONT_WRAP;
    if (_horizJustification == 0)
        flags |= CUIFont::FONT_CENTER;
    else if (_horizJustification == 2)
        flags |= CUIFont::FONT_RIGHT;
    if (_vertJustification == 0)
        flags |= CUIFont::FONT_VCENTER;
    else if (_vertJustification == 2)
        flags |= CUIFont::FONT_BOTTOM;
}

void CUIStaticTextControl::Draw(const wchar *text, ZeroMatrix &parentMatrix, int length) {
    CUIFont *pFont = CUIFont::GetFont(_fontCRC);
    if (!pFont || !text)
        return;
    ZeroColor color = _color;
    if (!_bOverrideAlpha && _bSelected)
        color.a = 0xff;
    int flags = 0;
    UpdateFlags(flags);
    float x = parentMatrix.posit___.x;
    float y = parentMatrix.posit___.y;
    if (!_bKeepFloat) {
        x = static_cast<float>(static_cast<int>(x + 0.5f));
        y = static_cast<float>(static_cast<int>(y + 0.5f));
    }
    if (_bTextWrap) {
        int width = static_cast<int>(static_cast<double>(ZeroVideo::GetVideo()->GetWidth()) * _maxPixelsOnALine * (1.0f / 640.0f));
        int height = 0;
        pFont->CalcArea(text, width, height, flags, -1);
        pFont->DrawEx(text, x, y, width, height, color, flags, ZeroColor(0u), length);
        return;
    }
    pFont->Draw(text, x, y, color, flags, ZeroColor(0u), length);
}

void CUIStaticTextControl::Load(ZeroFile *file, CUIControl *pParent) {
    _fontCRC = ReadUIName(file);
    file->Read32(&_textKeyCRC, 4, 1);
    file->Read32(&_bShadow, 4, 1);
    file->Read32(&_bOverrideAlpha, 4, 1);
    unsigned char flags = 0;
    file->Read8(&flags, 1, 1);
    _bUnderLine = flags & 1;
    _bTextWrap = flags & 2;
    _bNeverUnderline = flags & 4;
    _bKeepFloat = flags & 8;
    file->Read32(&_maxPixelsOnALine, 4, 1);
    CUIControl::Load(file, pParent);
}

void CUIStaticTextControl::DuplicateMembers(CUIControl *pControl) {
    CUIControl::DuplicateMembers(pControl);
    auto *pText = static_cast<CUIStaticTextControl *>(pControl);
    pText->_fontCRC = _fontCRC;
    pText->_textKeyCRC = _textKeyCRC;
    pText->_textCallBack = _textCallBack;
    pText->_bUnderLine = _bUnderLine;
    pText->_bTextWrap = _bTextWrap;
    pText->_maxPixelsOnALine = _maxPixelsOnALine;
    pText->_bNeverUnderline = _bNeverUnderline;
    pText->_bShadow = _bShadow;
    pText->_bOverrideAlpha = _bOverrideAlpha;
}

CUIStaticTextControl::~CUIStaticTextControl() {}

}  // namespace fswth
