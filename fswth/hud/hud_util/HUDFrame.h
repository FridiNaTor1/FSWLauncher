#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/HUDIcon.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"

namespace fswth {

class HUDFrame {
public:
    typedef ZeroPoint<float> Point;
    typedef ZeroArea<float> Area;

    HUDFrame(const HUDFrame &) = default;
    HUDFrame();
    ~HUDFrame() = default;
    void Setup(CRC, CRC, CRC);
    void Update(float dt);
    void SetArea(const ZeroArea<float> &A, float time);
    void SetAlpha(float, float);
    void SetBackColor(ZeroColor);
    void SetForeColor(ZeroColor);
    void Clear();
    HUDFrame &operator=(const HUDFrame &) = default;

    HUDIcon _Back;
    HUDIcon _LeftBack;
    HUDIcon _LeftFore;
    HUDIcon _RightBack;
    HUDIcon _RightFore;
    ZeroArea<float> _Area;
    ZeroArea<float> _AreaTarget;
    ZeroArea<float> _AreaSpeed;
    float _EndcapWidthRatio;
    float _Alpha;
    float _AlphaTarget;
    float _AlphaSpeed;
    ZeroColor _BackColor;
    ZeroColor _ForeColor;
};

}  // namespace fswth
