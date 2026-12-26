#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/script/debugmenu/CFrame.h"

namespace fswth {

class CTextFrame : public CFrame {
public:
    enum TTextAlignment : int {
        LEFT, CENTER, RIGHT,
    };

    CTextFrame(const CTextFrame &) = default;
    CTextFrame();
    virtual ~CTextFrame();
    virtual void Render(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) override;
    virtual void Update(float fElapsedTime) override;
    virtual float GetWidth() override;
    virtual float GetHeight() override;
    void SetText(wchar *pText);
    void SetUnderline(bool bUnderline);
    void SetSelected(bool bSelected);
    void SetShadow(bool bShadow);
    void SetTextColor(const ZeroColor &textColor);
    void SetTextAlignment(CTextFrame::TTextAlignment eAlignment);
    ZeroVector2 GetTextPosition();
    CTextFrame &operator=(const CTextFrame &) = default;

    wchar _textArray[128];
    ZeroColor _textColor;
    int _iFlags;
    CTextFrame::TTextAlignment _eAlignment;
    CRC _cFontName;
};

}  // namespace fswth
