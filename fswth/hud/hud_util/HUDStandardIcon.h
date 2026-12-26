#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/HUDIcon.h"
#include "fswth/libraries/zero/ZeroArea.h"

namespace fswth {

class HUDStandardIcon {
public:
    HUDStandardIcon();
    ~HUDStandardIcon();
    bool Setup(TIconDisplayType icon, bool bManaged);
    bool Setup(CRC, bool);
    void Submit();
    void Cleanup();
    void SetDisplayType(TIconDisplayType icon);
    void SetWorldPos(ZeroVector3);
    void SetScreenOffset(ZeroPoint<float>);
    void SetClampIconToScreen(bool);
    void SetScreenPos(ZeroPoint<float>);
    void SetScreenDims(ZeroPoint<float>);
    void SetOrientation(float);
    void SetJustifyFlags(int);
    void SetColor(ZeroColor, bool);
    void SetAlpha(float fAlpha);
    void SetVisible(bool);
    void SetOffScreen(bool);
    void SetRenderOrder(unsigned char);
    void SetUseTextLabel(bool);
    void SetTextLabel(const char *pLabel, CRC);
    void SetTextLabel(const wchar *pLabel, CRC);
    void SetManagedIcon(bool bManaged);
    void SetUVs(ZeroPoint<float> *uvs, bool bSquare);
    void SetBorder(bool);
    void SetShadow(bool);
    void SetShadowDist(int);
    int GetTextWidth();
    const ZeroPoint<float> &GetScreenPos();
    const ZeroPoint<float> &GetScreenDims();
    ZeroColor &GetColor();
    void MirrorUVsHorizontally();

    ZeroPoint<float> _ScreenOffset;
    bool _bClampToScreen;
    wchar *_pTextBuffer;
    unsigned int _textBufferSize;
    HUDIcon _Icon;
};

}  // namespace fswth
