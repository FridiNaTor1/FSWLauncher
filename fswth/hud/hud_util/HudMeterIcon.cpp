#include "fswth/hud/hud_util/HudMeterIcon.h"

#include <algorithm>

#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/gps/CHUDGPS.h"
#include "fswth/hud/hud_util/CHUDTexGroups.h"
#include "fswth/hud/designators/CHUDDesignator.h"
#include "fswth/hud/hud_util/HUDIconManager.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

HUDMeterIcon::HUDMeterIcon()
    : _ScreenOffset(0.0f, 0.0f), _bClampToScreen(false), _bOffScreen(false), _JustifyFlags(0x22),
      _MeterMode(METERMODE_RIGHT_TO_LEFT), _Percentage(1.0f) {}

HUDMeterIcon::~HUDMeterIcon() {
    Cleanup();
}

bool HUDMeterIcon::Setup(TIconDisplayType meter, TIconDisplayType back, TIconDisplayType empty) {
    if (back != DISPLAY_TYPE_NONE) {
        _Back.Setup(CHUDTexGroups::Get().GetTexGroup(back));
        g_HUDIconManager->Add(&_Back);
    }
    if (empty != DISPLAY_TYPE_NONE) {
        _Empty.Setup(CHUDTexGroups::Get().GetTexGroup(empty));
        g_HUDIconManager->Add(&_Empty);
    }
    _Meter.Setup(CHUDTexGroups::Get().GetTexGroup(meter));
    g_HUDIconManager->Add(&_Meter);
    return true;
}

bool HUDMeterIcon::Setup(CRC meter, CRC back, CRC empty) {
    if (back.crc) {
        if (!_Back.Setup(back, true))
            return false;
        g_HUDIconManager->Add(&_Back);
    }
    if (empty.crc) {
        if (!_Empty.Setup(empty, true))
            return false;
        g_HUDIconManager->Add(&_Empty);
    }
    if (!_Meter.Setup(meter, true))
        return false;
    g_HUDIconManager->Add(&_Meter);
    return true;
}

void HUDMeterIcon::Cleanup() {
    _Meter.Clear();
    _Back.Clear();
    _Empty.Clear();
}

void HUDMeterIcon::Submit() {
    g_HUDIconManager->Add(&_Meter);
    g_HUDIconManager->Add(&_Back);
    g_HUDIconManager->Add(&_Empty);
}

void HUDMeterIcon::SetDisplayType(TIconDisplayType meter, TIconDisplayType back, TIconDisplayType empty) {
    _Meter._pTexGroup = CHUDTexGroups::Get().GetTexGroup(meter);
    if (back != DISPLAY_TYPE_NONE)
        _Back._pTexGroup = CHUDTexGroups::Get().GetTexGroup(back);
    if (empty != DISPLAY_TYPE_NONE)
        _Empty._pTexGroup = CHUDTexGroups::Get().GetTexGroup(empty);
}

void HUDMeterIcon::SetWorldPos(const ZeroVector3 &pos) {
    ZeroCamera *pCam = ZeroVideo::GetVideo()->_pCamera;
    ZeroPoint<float> point;
    SetOffScreen(false);
    bool bPlace = true;
    if (_bClampToScreen) {
        bPlace = ProjectToScreen(pCam, pos, point) == WITHIN_BOUNDARIES_SE;
    } else if (!GetScreenPos(pCam, pos, point)) {
        SetOffScreen(true);
        return;
    }
    SetScreenPos(_ScreenOffset + point);
    for (HUDIcon *pIcon : {&_Meter, &_Back, &_Empty}) {
        pIcon->_Place = pos;
        pIcon->_bPlace = bPlace;
    }
}

void HUDMeterIcon::SetScreenPos(const ZeroPoint<float> &pos) {
    _Pos = pos;
    _Meter._bPlace = _Back._bPlace = _Empty._bPlace = false;
    UpdateIcons();
}

void HUDMeterIcon::SetScreenDims(const ZeroPoint<float> &dims) {
    _Dims = dims;
    UpdateIcons();
}

void HUDMeterIcon::SetOrientation(float orientation) {
    _Meter._Orientation = orientation;
    _Back._Orientation = orientation;
    _Empty._Orientation = orientation;
}

void HUDMeterIcon::SetJustifyFlags(int flags) {
    _JustifyFlags = flags;
}

void HUDMeterIcon::SetColor(const ZeroColor &color) {
    _Meter._Color = color;
    _Back._Color = color;
    _Empty._Color = color;
}

void HUDMeterIcon::SetAlpha(float fAlpha) {
    _Meter._Color.a = _Back._Color.a = _Empty._Color.a = static_cast<unsigned char>(std::clamp(fAlpha, 0.0f, 1.0f) * 255.0f);
}

void HUDMeterIcon::SetVisible(bool bVis) {
    _Meter._bVisible = bVis;
    _Back._bVisible = bVis;
    _Empty._bVisible = bVis;
}

void HUDMeterIcon::SetOffScreen(bool bVis) {
    _Meter._bOffScreen = bVis;
    _Back._bOffScreen = bVis;
    _Empty._bOffScreen = bVis;
}

void HUDMeterIcon::SetRenderOrder(int order) {
    _Meter._RenderOrder = order;
    _Back._RenderOrder = order;
    _Empty._RenderOrder = order;
}

void HUDMeterIcon::SetMeterMode(eMeterMode meterMode) {
    _MeterMode = meterMode;
    UpdateIcons();
}

void HUDMeterIcon::SetMeterColor(const ZeroColor &color) {
    _Meter._Color = color;
}

void HUDMeterIcon::SetMeterPercentage(float percent) {
    _Percentage = std::clamp(percent, 0.0f, 1.0f);
    _Meter._bVisible = _Percentage > 0.0f;
    UpdateIcons();
}

void HUDMeterIcon::UpdateIcons() {
    ZeroPoint<float> pos = _Pos;
    if (_JustifyFlags & 4)
        pos.x -= _Dims.x;
    if (_JustifyFlags & 2)
        pos.x -= static_cast<float>(static_cast<int>(_Dims.x * 0.5f));
    if (_JustifyFlags & 0x40)
        pos.y -= _Dims.y;
    if (_JustifyFlags & 0x20)
        pos.y -= static_cast<float>(static_cast<int>(_Dims.y * 0.5f));
    _Meter._Pos = _Back._Pos = _Empty._Pos = pos;
    _Back._Dims = _Empty._Dims = _Dims;
    const float rest = 1.0f - _Percentage;
    switch (_MeterMode) {
    case METERMODE_TOP_TO_BOTTOM:
        if (_JustifyFlags & 0x40)
            _Meter._Pos.y += rest * _Dims.y;
        if (_JustifyFlags & 0x20)
            _Meter._Pos.y += rest * _Dims.y * 0.5f;
        _Meter._UVs[0] = ZeroPoint<float>(0.0f, rest);
        _Meter._UVs[1] = ZeroPoint<float>(1.0f, 1.0f);
        _Meter._Dims = ZeroPoint<float>(_Dims.x, _Dims.y * _Percentage);
        break;
    case METERMODE_BOTTOM_TO_TOP:
        _Meter._UVs[0] = ZeroPoint<float>(0.0f, 0.0f);
        _Meter._UVs[1] = ZeroPoint<float>(1.0f, _Percentage);
        _Meter._Dims = ZeroPoint<float>(_Dims.x, _Dims.y * _Percentage);
        break;
    case METERMODE_LEFT_TO_RIGHT:
        _Meter._Pos.x += static_cast<float>(static_cast<int>(_Dims.x * rest));
        _Meter._UVs[0] = ZeroPoint<float>(rest, 0.0f);
        _Meter._UVs[1] = ZeroPoint<float>(1.0f, 1.0f);
        _Meter._Dims = ZeroPoint<float>(_Dims.x * _Percentage, _Dims.y);
        break;
    case METERMODE_RIGHT_TO_LEFT:
        if (_JustifyFlags & 4)
            _Meter._Pos.x -= rest * _Dims.x * 0.5f;
        if (_JustifyFlags & 2)
            _Meter._Pos.x -= rest * _Dims.x * 0.5f;
        _Meter._UVs[0] = ZeroPoint<float>(0.0f, 0.0f);
        _Meter._UVs[1] = ZeroPoint<float>(_Percentage, 1.0f);
        _Meter._Dims = ZeroPoint<float>(_Dims.x * _Percentage, _Dims.y);
        break;
    }
}

void HUDMeterIcon::SetScreenOffset(const ZeroPoint<float> &value) {
    _ScreenOffset = value;  // inlined
}

void HUDMeterIcon::SetClampIconToScreen(bool bClamp) {
    _bClampToScreen = bClamp;
}

}  // namespace fswth
