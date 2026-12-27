#include "fswth/camera/CameraVehicle.h"

#include <algorithm>

#include "fswth/camera/CameraManager.h"
#include "fswth/camera/CameraMisc.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/hud/cursors/HUDCursorVehicleMove.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/input/InputSysTouch.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/late_camera.h"
#include "fswth/runtime/local_players.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/ui/UIMisc.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/Utility.h"

namespace fswth {

void CameraVehicle::Update(float dt) {
    if (!_bProcessUpdates || !_pVehicle)
        return;
    GetReferencePos(true);
    const float zoomStep = s_CameraZoom * dt * 4.0f;
    _Zoom += std::min(std::max((_bZoom ? s_CameraZoom : 1.0f) - _Zoom, 0.0f - zoomStep), zoomStep);
    // the mouse turns the view alone, as in the PC version
    if (g_CameraManager->IsTargetPointValid() && (!g_CameraManager->IsMouseInput() || mission_touch::IsActive())) {
        const ZeroVector3 way = g_CameraManager->GetTargetPoint() - GetReferencePos(false);
        if (way.GetLengthXZ() > g_CameraTune._VehicleTargetDeadRadius) {
            float limit = g_CameraTune._VehiclePanSpeed * dt;
            _PanTarget += std::clamp(SubtractAngles(Zero_atan2(way.z, way.x), _PanTarget) *
                    g_CameraTune._VehicleTargetPanFactor * dt, 0.0f - limit, limit);
            CameraMisc::RenormAng(_PanTarget);
            limit = g_CameraTune._VehicleTiltSpeed * dt;
            _TiltTarget += std::clamp(SubtractAngles(Zero_atan2(way.y, way.GetLengthXZ()), _TiltTarget) *
                    g_CameraTune._VehicleTargetTiltFactor * dt, 0.0f - limit, limit);
            _TiltTarget = std::clamp(_TiltTarget, g_CameraTune._VehicleTiltMin, g_CameraTune._VehicleTiltMax);
        }
    }
    _PanTarget += _Rotation * dt;
    CameraMisc::RenormAng(_PanTarget);
    _FilteredVehiclePos += (ZeroVector3(_pVehicle->_WorldMtx.posit___) - _FilteredVehiclePos) *
            std::min(g_CameraTune._VehiclePosFactor * dt, 1.0f);
    _Pan += SubtractAngles(_PanTarget, _Pan) * std::min(g_CameraTune._VehiclePanFactor * dt, 1.0f);
    CameraMisc::RenormAng(_Pan);
    _Tilt += SubtractAngles(_TiltTarget, _Tilt) * std::min(g_CameraTune._VehicleTiltFactor * dt, 1.0f);
    CameraMisc::RenormAng(_Tilt);
    UpdateRadius(dt);
    UpdateWorldMat();
}

void CameraVehicle::CutToStraightOn(ZeroObject *pVehicle, const ZeroVector3 &RefPos) {
    _pVehicle = pVehicle;
    if (!pVehicle)
        return;
    _FilteredVehiclePos = pVehicle->_WorldMtx.posit___;
    const ZeroVector3 way = _FilteredVehiclePos - RefPos;
    CutTo(pVehicle, Zero_atan2(way.z, way.x), g_CameraTune._VehicleTiltDefault);
}

void CameraVehicle::CutTo(ZeroObject *pVehicle, float Pan, float Tilt) {
    _pVehicle = pVehicle;
    if (!pVehicle)
        return;
    GetReferencePos(true);
    _Pan = Pan;
    CameraMisc::RenormAng(_Pan);
    _PanTarget = _Pan;
    _Tilt = std::clamp(Tilt, g_CameraTune._MinInclination, g_CameraTune._MaxInclination);
    _TiltTarget = _Tilt;
    _Radius = g_CameraTune._VehicleRadius;
    _RadiusTarget = _Radius;
    UpdateWorldMat();
}

// The point above the vehicle the camera turns around, lower under a roof
ZeroVector3 CameraVehicle::GetReferencePos(bool bUpdateCache) {
    static local_players::PerPlayer<ZeroVector3> caches;
    ZeroVector3 &cache = *caches;
    if (bUpdateCache) {
        const ZeroVector3 from = _FilteredVehiclePos + ZeroVector3(0.0f, g_CameraTune._VehicleMinVerticalOffset, 0.0f);
        const ZeroVector3 to = _FilteredVehiclePos + ZeroVector3(0.0f,
                g_CameraTune._VehicleVerticalClearance + g_CameraTune._VehicleVerticalOffset, 0.0f);
        cache = to;
        CameraMisc::TraceLine(from, to, &cache, nullptr, CAMERA_TRACELINE_TYPE_COLLISION, false, true);
        cache.y -= g_CameraTune._VehicleVerticalClearance;
    }
    return cache;
}

// x and y: a stick's -1..1, or a mouse's way
void CameraVehicle::HandleAxes(float x, float y, float dt) {
    if (!_bProcessUpdates || !_pVehicle)
        return;
    const float panSign = GetCamFlags() & 8 ? -1.0f : 1.0f, tiltSign = GetCamFlags() & 2 ? -1.0f : 1.0f;
    HUDCursorVehicleMove &move = *g_HUDCursorVehicleMove;
    if (g_CameraManager->IsMouseInput()) {
        if (x == 0.0f) {
            if (move._State == HUDCursorVehicleMove::LOCKED_ACTST)
                move.SetActiveState(HUDCursorVehicleMove::RELEASABLE_ACTST, ZeroVector3());
        } else if (move._State != HUDCursorVehicleMove::INACTIVE_ACTST) {
            move.SetActiveState(HUDCursorVehicleMove::LOCKED_ACTST, ZeroVector3());
        }
        const float turn = panSign * (_bZoom ? s_ZoomRotSpeed * x : x) * 0.4f, before = _Tilt;
        _Pan += turn;
        CameraMisc::RenormAng(_Pan);
        _Tilt = std::clamp(_Tilt - tiltSign * y * 0.4f, g_CameraTune._MinInclination, g_CameraTune._MaxInclination);
        _PanTarget = _Pan;
        _TiltTarget = _Tilt;
        late_camera::Turned(turn, _Tilt - before);
        return;
    }
    SquareUpInput(x, y, x, y);
    const bool bPans = DeadzoneHelper(x), bTilts = DeadzoneHelper(y);
    if (_bZoom) {
        x = s_ZoomRotSpeed * x;
        y = s_ZoomRotSpeed * y;
    }
    x *= GetLookSpeed();
    y *= GetLookSpeed();
    _PanTarget += panSign * g_CameraTune._VehiclePanSpeed * x * dt;
    CameraMisc::RenormAng(_PanTarget);
    _TiltTarget = std::clamp(_TiltTarget - tiltSign * g_CameraTune._VehicleTiltSpeed * y * dt,
            g_CameraTune._VehicleTiltMin, g_CameraTune._VehicleTiltMax);
    // the cursors stay where they are while the camera turns
    CTargetCursor &target = CTargetCursor::Get();
    if (bPans || bTilts) {
        if (move._State != HUDCursorVehicleMove::INACTIVE_ACTST)
            move.SetActiveState(HUDCursorVehicleMove::LOCKED_ACTST, ZeroVector3());
        if (target._bActive && target._State != HUD_TARGET_CURSOR_STATE_LOCKED)
            target._State = HUD_TARGET_CURSOR_STATE_LOCKED;
    } else {
        if (move._State == HUDCursorVehicleMove::LOCKED_ACTST)
            move.SetActiveState(HUDCursorVehicleMove::RELEASABLE_ACTST, ZeroVector3());
        if (target._bActive && target._State == HUD_TARGET_CURSOR_STATE_LOCKED)
            target._State = HUD_TARGET_CURSOR_STATE_RELEASABLE;
    }
}

void CameraVehicle::UpdateRadius(float dt) {
    const auto Collision = [&](const float tilt, const int raysPerSide, float *pCenterline) {
        const ZeroVector3 back = CameraMisc::CalcFrontVec(_Pan, tilt) * -1.0f;
        return CameraMisc::DetermineCollisionRadius(GetReferencePos(false), back, g_CameraTune._VehicleRadius, 0.5f,
                raysPerSide, g_CameraTune._VehicleRayAngle, g_CameraTune._VehicleRayFactor, pCenterline);
    };
    float centerline;
    float wanted = Collision(_Tilt, g_CameraTune._VehicleRaysPerSide, &centerline);
    wanted = std::min(wanted, Collision(_Tilt - g_CameraTune._VehicleRayVertAngle, 1, nullptr));
    wanted = std::min(wanted, Collision(_Tilt + g_CameraTune._VehicleRayVertAngle, 1, nullptr));
    const float limit = std::max(centerline + 0.45f, g_CameraTune._VehicleRadiusMin);
    wanted = std::min(std::max(wanted, g_CameraTune._VehicleRadiusMin), limit);
    if (wanted < _Radius && _Radius < _RadiusTarget)
        _RadiusTarget = _Radius;
    const float way = wanted - _RadiusTarget, step = Zero_abs(g_CameraTune._VehicleRadiusSpeed) * dt;
    if (Zero_abs(step) < Zero_abs(way))
        _RadiusTarget += (way < 0.0f ? -1.0f : 1.0f) * step;
    else
        _RadiusTarget = wanted;
    _RadiusTarget = std::min(std::max(_RadiusTarget, g_CameraTune._VehicleRadiusMin), limit);
    const float factor = _RadiusTarget <= _Radius ? g_CameraTune._VehicleRadiusFactorShrink
                                                  : g_CameraTune._VehicleRadiusFactorGrow;
    _Radius += (_RadiusTarget - _Radius) * std::min(factor * dt, 1.0f);
    _Radius = std::min(std::max(_Radius, g_CameraTune._VehicleRadiusMin), limit);
}

void CameraVehicle::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteMatrix(_WorldMat);
        pStream->WriteBit(_bProcessUpdates);
        pStream->WriteF32(_PanTarget);
        pStream->WriteF32(_TiltTarget);
        pStream->WriteF32(_RadiusTarget);
        pStream->WriteF32(_FilteredVehiclePos.x);
        pStream->WriteF32(_FilteredVehiclePos.y);
        pStream->WriteF32(_FilteredVehiclePos.z);
    } else if (pass == LSP_LOAD) {
        _WorldMat = pStream->ReadMatrix();
        _bProcessUpdates = pStream->ReadBit();
        _PanTarget = pStream->ReadF32();
        _TiltTarget = pStream->ReadF32();
        _RadiusTarget = pStream->ReadF32();
        _FilteredVehiclePos.x = pStream->ReadF32();
        _FilteredVehiclePos.y = pStream->ReadF32();
        _FilteredVehiclePos.z = pStream->ReadF32();
        _Pan = _PanTarget;
        _Tilt = _TiltTarget;
        _Radius = _RadiusTarget;
    }
}

bool CameraVehicle::IsPauseRestoreComplete() const {
    static const float CLOSE_ANGLE = DEG2RAD;
    return Zero_abs(SubtractAngles(_Pan, _PanTarget)) <= CLOSE_ANGLE;
}

void CameraVehicle::UpdateWorldMat() {
    _WorldMat = Place(_Pan, _Tilt);
}

ZeroMatrix CameraVehicle::Place(float Pan, float Tilt) {
    ZeroMatrix world = _WorldMat;
    CameraMisc::CalcOrient(Pan, Tilt, world);
    world.posit___ = ZeroVector4(GetReferencePos(false) - ZeroVector3(world.front___) * _Radius, 1.0f);
    return world;
}

void CameraVehicle::Clear() {
    _FilteredVehiclePos.x = 0.0f;
    _FilteredVehiclePos.y = 0.0f;
    _pVehicle = nullptr;
    _FilteredVehiclePos.z = 0.0f;
    _Pan = 0.0f;
    _PanTarget = 0.0f;
    _Tilt = 0.0f;
    _TiltTarget = 0.0f;
    _Radius = 3.0f;
    _RadiusTarget = 3.0f;
    _Rotation = 0.0f;
}

CameraVehicle::~CameraVehicle() {}

void CameraVehicle::SetVehicle(ZeroObject *value) {
    _pVehicle = value;  // inlined
}

ZeroObject *CameraVehicle::GetVehicle() const {
    return _pVehicle;  // inlined
}

void CameraVehicle::SetRotation(float value) {
    _Rotation = value;  // inlined
}

CameraVehicle::CameraVehicle() {
    Clear();
}

}  // namespace fswth
