#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

class CUIStaticTextControl : public CUIControl {
public:
    CUIStaticTextControl(const CUIStaticTextControl &) = default;
    CUIStaticTextControl();
    virtual ~CUIStaticTextControl();
    void SetKeyCRC(CRC);
    void SetFont(CRC);
    void SetTextCallback(const wchar *(*textCallBack)(CRC));
    void SetUnderLineFlag(bool flag);
    void SetNeverUnderlineFlag(bool flag);
    void SetShadow(int flag);
    void SetOverrideAlphaFlag(int flag);
    void SetKeepFloat(bool flag);
    CRC GetKeyCRC();
    CRC GetFontCRC();
    const wchar *(*GetTextCallback())(CRC);
    bool GetUnderLineFlag();
    bool GetNeverUnderlineFlag();
    int GetShadow();
    int GetOverrideAlphaFlag();
    bool GetKeepFloat();
    virtual float GetWidth() override;
    virtual float GetHeight() override;
    bool GetTextWrapFlag();
    void SetTextWrapFlag(bool flag);
    int GetMaxPixelsOnALine();
    void SetMaxPixelsOnALine(int pixels);
    virtual void Render(ZeroCamera *pCam, ZeroMatrix &parentMatrix) override;
    void UpdateFlags(int &flags);
    void Draw(const wchar *text, ZeroMatrix &parentMatrix, int length);
    void RenderDebug(ZeroMatrix &parentMatrix);
    virtual void Load(ZeroFile *file, CUIControl *pParent) override;
    virtual void DuplicateMembers(CUIControl *pControl) override;
    CUIStaticTextControl &operator=(const CUIStaticTextControl &) = default;

    CRC _fontCRC;
    CRC _textKeyCRC;
    const wchar *(*_textCallBack)(CRC);
    int _maxPixelsOnALine;
    int _bShadow;
    int _bOverrideAlpha;
    bool _bUnderLine : 1;
    bool _bTextWrap : 1;
    bool _bNeverUnderline : 1;
    bool _bKeepFloat : 1;
};

}  // namespace fswth
