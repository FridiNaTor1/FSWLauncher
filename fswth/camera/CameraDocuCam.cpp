#include "fswth/camera/CameraDocuCam.h"

#include <algorithm>

#include "fswth/camera/CameraTune.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/network/CNetState.h"

namespace fswth {

CameraDocuCam::CameraDocuCam() {
    _State = OFF;
    _AvgVel = 0.0f;
    _VertOffset = 0.0f;
    _Multiplier = 0.0f;
}

void CameraDocuCam::Update(float ObjVel, const ZeroVector3 &ObjPosActual, const ZeroVector3 &ObjPosFiltered,
        float dt) {
    static float fStep = 0.03f;
    if (CNetState::Get().IsMultiplayer() || dt < 0.0001f)
        return;
    if (ObjVel > 10.0f)
        ObjVel = 10.0f;
    _AvgVel = ObjVel * 0.8f + _AvgVel * 0.2f;
    if (_AvgVel <= g_CameraTune._DocuCamThreshold) {
        if (_State == ON)
            End();
    } else if (_State != ON) {
        Begin();
    }
    if (IsOff()) {
        _AvgVel = 0.0f;
        _Multiplier = 0.0f;
        _VertOffset = 0.0f;
        return;
    }
    // below 15 pictures a second the effect goes
    fStep = std::clamp(ZeroTime::GetSimTime().GetStep() * 0.1f + fStep * 0.9f, 0.01f, 0.2f);
    if (fStep >= 0.06666667f)
        _Multiplier -= g_CameraTune._DocuCamFadeSpeed * dt;
    else
        _Multiplier += (_State != ENDING ? 1.0f : -1.0f) * g_CameraTune._DocuCamFadeSpeed * dt;
    if (_Multiplier > 1.0f) {
        _Multiplier = 1.0f;
    } else if (_Multiplier <= 0.0f) {
        _Multiplier = 0.0f;
        _State = OFF;
        _VertOffset = 0.0f;
        return;
    }
    _VertOffset = (ObjPosActual.y - ObjPosFiltered.y) * _Multiplier;
}

ZeroVector3 CameraDocuCam::GetOffsetVec() {
    return ZeroVector3(0.0f, IsOff() ? 0.0f : _VertOffset, 0.0f);
}

float CameraDocuCam::GetVibrationLevel() {
    return IsOff() ? 0.0f : _Multiplier * g_CameraTune._DocuCamVibration;
}

void CameraDocuCam::Begin() {
    _VertOffset = 0.0f;
    _State = ON;
}

void CameraDocuCam::End() {
    _State = ENDING;
}

bool CameraDocuCam::IsOff() {
    return _State == OFF;
}

}  // namespace fswth
