#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroArea.h"

namespace fswth {

class CHUDTextWordWrap {
public:
    enum : int {
        BUFFER_SIZE = 256,
    };
    typedef ZeroPoint<int> Point;
    typedef ZeroArea<int> Area;

    CHUDTextWordWrap(const CHUDTextWordWrap &) = default;
    CHUDTextWordWrap();
    ~CHUDTextWordWrap() = default;
    void Clear();
    void SetFont(CUIFont *);
    void SetLineLen(int);
    void Update(float);
    void Submit(ZeroColor);
    void SetPos(const ZeroPoint<int> &Pos);
    void SetFlags(int);
    void SetAlpha(float, float);
    void SetText(const wchar *Text);
    void ClearText();
    const ZeroArea<int> &GetArea() const;
    void UpdateArea();
    CHUDTextWordWrap &operator=(const CHUDTextWordWrap &) = default;

    CUIFont *_pFont;
    int _LineLen;
    ZeroPoint<int> _Pos;
    ZeroPoint<int> _Dims;
    int _FontFlags;
    ZeroArea<int> _Area;
    float _Alpha;
    float _AlphaTarget;
    float _AlphaSpeed;
    wchar _Buffer[256];
};

}  // namespace fswth
