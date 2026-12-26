#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"

namespace fswth {

class CUIIcon {
public:
    enum TFlags : int {
        NO_UICFLG, DISPLAY_ACTUAL_SIZE_UICFLG, CENTER_HORIZ_UICFLG, CENTER_VERT_UICFLG = 4, CORNER_SWAP = 8,
    };

    CUIIcon(const CUIIcon &x) : _pUIIconImage(nullptr) { CopyFrom(x); }
    CUIIcon(CRC);
    CUIIcon();
    void Load(CRC);
    void Cleanup();
    virtual ~CUIIcon();
    bool IsValid() const;
    virtual void CopyFrom(const CUIIcon &x);
    void SetPos(float, float);
    void SetDimensions(float, float);
    void SetColor(ZeroColor);
    void Submit(ZeroCamera *pCam, float u0, float u1, float v0, float v1, bool cornerSwap);
    void Submit(ZeroCamera *pCam);
    void SetFlags(int);
    void ClearFlags(int);
    bool IsSet(CUIIcon::TFlags) const;
    void SetAlpha(unsigned char);
    float GetImagePixWidth();
    float GetImagePixHeight();
    float GetXPos();
    float GetYPos();
    float GetWidth();
    float GetHeight();
    static void SetHDTVCorrectAR(bool);
    static bool IsHDTVCorrectAR();
    CUIIcon &operator=(const CUIIcon &x) {
        CopyFrom(x);
        return *this;
    }

    float _x;
    float _y;
    float _Width;
    float _Height;
    ZeroColor _Color;
    int _Flags;
    float _u0;
    float _u1;
    float _v0;
    float _v1;
    CUIIconImage *_pUIIconImage;
    static bool _bHDTVCorrectAR;
};

}  // namespace fswth
