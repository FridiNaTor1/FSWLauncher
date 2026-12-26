#include "fswth/script/debugmenu/CTextFrame.h"

#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector2.h"
#include "fswth/runtime/strings.h"

namespace fswth {

static const CRC CONSOLE_FONT("CONSOLE");

CTextFrame::CTextFrame() : _textColor(0xffffffff), _iFlags(0), _eAlignment(CENTER), _cFontName(CONSOLE_FONT) {
    _textArray[0] = 0;
}

CTextFrame::~CTextFrame() {}

void CTextFrame::Render(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) {
    CFrame::Render(pCamera, mParentMatrix);
    CUIFont *pFont = CUIFont::GetFont(_cFontName);
    if (!pCamera || !pFont)
        return;
    const ZeroVector2 vPosition = GetTextPosition();
    ZeroMatrix mPosition = GetIdentityMatrix();
    mPosition.posit___ = ZeroVector4(vPosition.x, vPosition.y, 0.0f, 1.0f);
    mPosition = mPosition * mParentMatrix;
    pFont->Draw(_textArray, mPosition.posit___.x, mPosition.posit___.y, _textColor, _iFlags, ZeroColor(0, 0, 0, 0), -1);
}

void CTextFrame::Update(float fElapsedTime) {}

void CTextFrame::SetUnderline(bool bUnderline) {
    _iFlags = bUnderline ? _iFlags | CUIFont::FONT_UNDERLINE : _iFlags & ~CUIFont::FONT_UNDERLINE;
}

void CTextFrame::SetShadow(bool bShadow) {
    _iFlags = bShadow ? _iFlags | CUIFont::FONT_SHADOW : _iFlags & ~CUIFont::FONT_SHADOW;
}

void CTextFrame::SetText(wchar *pText) {
    if (pText && str::Len(pText) < 128)
        str::Copy(_textArray, pText, 128);
}

void CTextFrame::SetTextColor(const ZeroColor &textColor) {
    _textColor = textColor;
}

void CTextFrame::SetTextAlignment(CTextFrame::TTextAlignment eAlignment) {
    _eAlignment = eAlignment;
}

ZeroVector2 CTextFrame::GetTextPosition() {
    ZeroVector2 vFontPosition = _vPosition;
    CUIFont *pFont = CUIFont::GetFont(_cFontName);
    if (!pFont)
        return vFontPosition;
    const float fWidth = static_cast<float>(pFont->GetWidth(_textArray, true, -1));
    const int iHeight = static_cast<int>(static_cast<float>(pFont->_header._nHeight) * CUIFont::s_FontScale);
    if (_eAlignment == LEFT)  // the text ends at the position; the names are as in the original
        vFontPosition.x -= fWidth;
    else if (_eAlignment == CENTER)
        vFontPosition.x -= fWidth * 0.5f;
    vFontPosition.y -= static_cast<float>(iHeight) * 0.5f;
    return vFontPosition;
}

float CTextFrame::GetWidth() {
    CUIFont *pFont = CUIFont::GetFont(_cFontName);
    return pFont ? static_cast<float>(pFont->GetWidth(_textArray, true, -1)) + _vSize.x : _vSize.x;
}

float CTextFrame::GetHeight() {
    const CUIFont *pFont = CUIFont::GetFont(_cFontName);
    if (!pFont)
        return _vSize.y;
    return static_cast<float>(static_cast<int>(static_cast<float>(pFont->_header._nHeight) * CUIFont::s_FontScale)) +
            _vSize.y;
}

void CTextFrame::SetSelected(bool bSelected) {}

}  // namespace fswth
