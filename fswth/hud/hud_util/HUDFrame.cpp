#include "fswth/hud/hud_util/HUDFrame.h"

#include <algorithm>
#include <cmath>

#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hud_util/HUDIconManager.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroSurface.h"

namespace fswth {

void HUDFrame::Setup(CRC BackTex, CRC EndcapBackTex, CRC EndcapForeTex) {
    _Back.Setup(BackTex, true);
    _LeftBack.Setup(EndcapBackTex, true);
    _LeftFore.Setup(EndcapForeTex, true);
    _RightBack.Setup(_LeftBack._pTexGroup);
    _RightFore.Setup(_LeftFore._pTexGroup);
    _EndcapWidthRatio = 1.0f;
    if (_LeftFore._pTexGroup) {
        const ZeroSurface *pSurface = _LeftFore._pTexGroup->_pTextures[0];
        if (pSurface && pSurface->heightInPixels > 0)
            _EndcapWidthRatio = static_cast<float>(pSurface->widthInPixels) / static_cast<float>(pSurface->heightInPixels);
    }
    _Back._RenderOrder = _LeftBack._RenderOrder = _RightBack._RenderOrder = 1;
    _LeftFore._RenderOrder = _RightFore._RenderOrder = 4;
    for (HUDIcon *pIcon : {&_Back, &_LeftBack, &_LeftFore, &_RightBack, &_RightFore}) {
        pIcon->_HUDJustifyFlags = 0;
        g_HUDIconManager->Add(pIcon);
    }
    for (HUDIcon *pIcon : {&_RightBack, &_RightFore}) {
        pIcon->_UVs[0] = ZeroPoint<float>(1.0f, 0.0f);
        pIcon->_UVs[1] = ZeroPoint<float>(0.0f, 1.0f);
    }
}

void HUDFrame::Update(float dt) {
    HUDLinearUpdate(_Area.p0.x, _AreaTarget.p0.x, _AreaSpeed.p0.x, dt);
    HUDLinearUpdate(_Area.p0.y, _AreaTarget.p0.y, _AreaSpeed.p0.y, dt);
    HUDLinearUpdate(_Area.p1.x, _AreaTarget.p1.x, _AreaSpeed.p1.x, dt);
    HUDLinearUpdate(_Area.p1.y, _AreaTarget.p1.y, _AreaSpeed.p1.y, dt);
    HUDLinearUpdate(_Alpha, _AlphaTarget, _AlphaSpeed, dt);
    _RightBack._Color = _LeftBack._Color = _Back._Color = _BackColor;
    _RightBack._Color.a = _LeftBack._Color.a = _Back._Color.a = static_cast<unsigned char>(
            std::clamp(static_cast<int>(static_cast<float>(_BackColor.a) * _Alpha), 0, 0xff));
    _RightFore._Color = _LeftFore._Color = _ForeColor;
    _RightFore._Color.a = _LeftFore._Color.a = static_cast<unsigned char>(
            std::clamp(static_cast<int>(static_cast<float>(_ForeColor.a) * _Alpha), 0, 0xff));
    if (_Area.p0.x > _Area.p1.x || _Area.p0.y > _Area.p1.y)
        return;
    const float width = _Area.p1.x - _Area.p0.x, height = _Area.p1.y - _Area.p0.y;
    float cap = _EndcapWidthRatio * height;
    if (width <= cap * 2.0f)
        cap = width * 0.5f;
    const float left = _Area.p0.x + cap, right = _Area.p1.x - cap;
    _LeftBack._Dims = _LeftFore._Dims = _RightBack._Dims = _RightFore._Dims = ZeroPoint<float>(cap, height);
    _LeftBack._Pos = _LeftFore._Pos = _Area.p0;
    _RightBack._Pos = _RightFore._Pos = ZeroPoint<float>(right, _Area.p0.y);
    _Back._Pos = ZeroPoint<float>(left, _Area.p0.y);
    _Back._Dims = ZeroPoint<float>(right - left, height);
}

void HUDFrame::SetArea(const ZeroArea<float> &A, float time) {
    _AreaTarget = A;
    if (time > 0.0001f) {
        const float rate = 1.0f / time;
        _AreaSpeed.p0.x = std::fabs(_AreaTarget.p0.x - _Area.p0.x) * rate;
        _AreaSpeed.p0.y = std::fabs(_AreaTarget.p0.y - _Area.p0.y) * rate;
        _AreaSpeed.p1.x = std::fabs(_AreaTarget.p1.x - _Area.p1.x) * rate;
        _AreaSpeed.p1.y = std::fabs(_AreaTarget.p1.y - _Area.p1.y) * rate;
    } else {
        _Area = A;
        _AreaSpeed = ZeroArea<float>();
    }
}

void HUDFrame::Clear() {
    _Area = _AreaTarget = _AreaSpeed = ZeroArea<float>();
    _Alpha = 0.0f;
    _AlphaTarget = 0.0f;
    _AlphaSpeed = 0.0f;
    _BackColor = ZeroColor::WHITE;
    _ForeColor = ZeroColor::WHITE;
}

void HUDFrame::SetAlpha(float alpha, float time) {
    HUDLinearSetup(_Alpha, alpha, _AlphaTarget, _AlphaSpeed, time);
}

void HUDFrame::SetBackColor(ZeroColor value) {
    _BackColor = value;  // inlined
}

void HUDFrame::SetForeColor(ZeroColor value) {
    _ForeColor = value;  // inlined
}

HUDFrame::HUDFrame() : _EndcapWidthRatio(1.0f) {
    Clear();
}

}  // namespace fswth
