#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroArea.h"

namespace fswth {

class CHUDText {
public:
    enum : int {
        MAX_TEXT_LEN = 127,
    };
    typedef ZeroPoint<int> Point;

    CHUDText(const CHUDText &) = default;
    CHUDText();
    ~CHUDText() = default;
    void Clear();
    void Update(float);
    void Submit(ZeroCamera *pCam, CUIFont *pFont, ZeroColor);
    void SetPos(ZeroPoint<int>);
    void SetAlpha(float);
    void SetAlpha(float, float);
    float GetAlpha();
    void SetText(const wchar *);
    const wchar *GetText();
    CHUDText &operator=(const CHUDText &) = default;

    ZeroPoint<int> _Pos;
    float _Alpha;
    float _AlphaTarget;
    float _AlphaSpeed;
    wchar _Text[128];
};

}  // namespace fswth
