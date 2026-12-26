#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/HUDIcon.h"
#include "fswth/libraries/zero/ZeroArea.h"

namespace fswth {

enum eMeterMode : int {
    METERMODE_TOP_TO_BOTTOM, METERMODE_BOTTOM_TO_TOP, METERMODE_LEFT_TO_RIGHT, METERMODE_RIGHT_TO_LEFT,
};

class HUDMeterIcon {
public:
    HUDMeterIcon();
    ~HUDMeterIcon();
    bool Setup(CRC, CRC, CRC);
    bool Setup(TIconDisplayType meter, TIconDisplayType back, TIconDisplayType empty);
    void Cleanup();
    void Submit();
    void SetDisplayType(TIconDisplayType meter, TIconDisplayType back, TIconDisplayType empty);
    void SetWorldPos(const ZeroVector3 &pos);
    void SetScreenOffset(const ZeroPoint<float> &);
    void SetClampIconToScreen(bool);
    void SetScreenPos(const ZeroPoint<float> &pos);
    void SetScreenDims(const ZeroPoint<float> &dims);
    void SetOrientation(float orientation);
    void SetJustifyFlags(int flags);
    void SetColor(const ZeroColor &color);
    void SetAlpha(float fAlpha);
    void SetVisible(bool bVis);
    void SetOffScreen(bool bVis);
    void SetRenderOrder(int order);
    void SetMeterMode(eMeterMode meterMode);
    void SetMeterColor(const ZeroColor &color);
    void SetMeterPercentage(float percent);
    void UpdateIcons();

    ZeroPoint<float> _ScreenOffset;
    bool _bClampToScreen;
    bool _bOffScreen;
    ZeroPoint<float> _Pos;
    ZeroPoint<float> _Dims;
    HUDIcon _Meter;
    HUDIcon _Back;
    HUDIcon _Empty;
    int _JustifyFlags;
    eMeterMode _MeterMode;
    float _Percentage;
};

}  // namespace fswth
