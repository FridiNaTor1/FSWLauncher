#include "fswth/camera/CameraMain.h"

#include <algorithm>

#include "fswth/camera/CameraManager.h"
#include "fswth/camera/CameraMisc.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/effects/CFogOfWar.h"
#include "fswth/hud/cursors/GrenadeCursor.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/Constants.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/input/InputSysTouch.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/late_camera.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/ui/UIMisc.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/Utility.h"

namespace fswth {

static const float AZI_SPEED = 0.75f;

static local_players::PerPlayer<float> s_HACKOldPan;
static local_players::PerPlayer<float> s_HACKZoomPan;

static bool GetUnitXZ(const ZeroVector3 &Src, ZeroVector3 &Dest) {
    Dest.Set(Src.x, 0.0f, Src.z);
    const float length = Dest.GetLengthXZ();
    if (length < 1e-06f) {
        Dest.Set(0.0f, 0.0f, 0.0f);
        return false;
    }
    Dest *= 1.0f / length;
    return true;
}

static ZeroVector3 CalcRightVec(const ZeroVector3 &Front) {
    ZeroVector3 right = Front.Cross(ZeroVector3(0.0f, 1.0f, 0.0f));
    if (right.GetLengthSq() < 1e-12f)
        return ZeroVector3(1.0f, 0.0f, 0.0f);
    return right.Normalize();
}

void CameraMain::Cleanup() {
    RestoreLookatOffsets();
    Camera::Cleanup();
}

void CameraMain::PreUpdate(float EntireFrameDuration) {
    _FrameDT = 0.0f;
    if (!_pReference || EntireFrameDuration < 1e-06f)
        return;
    if (_pFollowObject && _Rotation == 0.0f && !_bPauseRestore) {
        const ZeroVector3 way = ZeroVector3(_pFollowObject->_WorldMtx.posit___) - _FilteredRef;
        const float factor = std::clamp(_FollowFactor * EntireFrameDuration, 0.0f, 1.0f);
        _Azimuth += SubtractAngles(Zero_atan2(way.z, way.x), _Azimuth) * factor;
    }
    _CurrReferencePos = GetRefPos();
    if (_CurrReferencePos.GetLengthSq() > 1e+06f)
        _CurrReferencePos = _pReference->_WorldMtx.posit___;
    _ReferenceVel = (_CurrReferencePos - _OldReferencePos) * (1.0f / EntireFrameDuration);
    if (_ReferenceVel.GetLengthSq() > 2500.0f) {
        // faster than 50 m/s: it was put elsewhere
        _ReferenceVel.Set(0.0f, 0.0f, 0.0f);
        _FilteredRef = _CurrReferencePos;
    }
    _OldReferencePos = _CurrReferencePos;
    if (CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE) || CScriptManager::Get()._bGameOver)
        _Inclination = g_CameraTune._DefaultInclination;
    _StartFrameCamInfo = CCamInfo(_FilteredRef, _ViewRadius, _Azimuth, _Inclination,
            _VerticalOffset + g_CameraTune._RefVertOffset, 0.0f, GetSideOffset());
    CalcTargetInfo(_StartFrameCamInfo);
}

void CameraMain::Update(float dt) {
    static local_players::PerPlayer<float> holdoverDT;
    if (!_bProcessUpdates)
        return;
    _bInertia = !g_CameraManager->IsMouseInput();
    PreUpdate(dt);
    float left = CameraMisc::s_Timescale * dt + *holdoverDT;
    while (left > 0.001f) {
        const float step = left < 0.01f ? left : 0.01f;
        left -= step;
        UpdateStep(step);
    }
    _XInput = 0.0f;
    *holdoverDT = left;
}

void CameraMain::UpdateStep(float dt) {
    static local_players::PerPlayer<bool> bSaved;
    if (!_pPrevReference) {
        if (_pReference && *bSaved)
            _Azimuth = _SavedAzimuth;
    } else if (!_pReference) {
        _SavedAzimuth = _Azimuth;
        CameraMisc::CalcAnglesFromVector(_WorldMat.front___, _Azimuth, _Inclination);
        HUDFacade::RequestZoom(false, false);
        *bSaved = true;
    }
    _pPrevReference = _pReference;
    if (_CinematicZoomTarget <= 1e-06f) {
        const float limit = s_CameraZoom * dt * 4.0f;
        _Zoom += std::min(std::max((_bZoom ? s_CameraZoom : 1.0f) - _Zoom, 0.0f - limit), limit);
    } else {
        const float step = dt * _CinematicZoomSpeed;
        if (Zero_abs(_CinematicZoomTarget - _Zoom) < Zero_abs(step))
            _Zoom = _CinematicZoomTarget;
        else
            _Zoom += step;
    }
    if (!_pReference)
        return;
    const float step = dt * _VerticalOffsetSpeed;
    if (Zero_abs(step) <= Zero_abs(_VerticalOffsetTarget - _VerticalOffset))
        _VerticalOffset += step;
    else
        _VerticalOffset = _VerticalOffsetTarget;
    _FrameDT += dt;
    _CurrReferencePos += _ReferenceVel * dt;
    _FilteredRef += (_CurrReferencePos - _FilteredRef) * std::min(g_CameraTune._FilterFactor1 * dt, 1.0f);
    UpdateMotion(dt);
}

void CameraMain::CutTo(float Pan) {
    if (!_pReference)
        return;
    CCamInfo info(GetRefPos(), _ViewRadius, Pan, g_CameraTune._DefaultInclination,
            _VerticalOffset + g_CameraTune._RefVertOffset, 0.0f, GetSideOffset());
    CalcTargetInfo(info);
    static const float AUTOLOOK_CORRECTION_THRESHOLD = DEG2RAD;
    if (Zero_abs(info._PanOffset) > AUTOLOOK_CORRECTION_THRESHOLD) {
        info._Azimuth -= info._PanOffset;
        CalcTargetInfo(info);
    }
    _Azimuth = info._Azimuth;
    _Inclination = info._Inclination;
    _Physics._PanOffset = info._PanOffset;
    _Physics._TiltOffset = g_CameraTune._TiltOffset;
    _Physics.CutTo(CalcSimpleOffset(info) + info._RefPos, info._Azimuth + info._PanOffset,
            _Physics._TiltOffset + info._Inclination);
    _WorldMat = _Physics._Mat;
}

void CameraMain::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    _Physics.LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteMatrix(_WorldMat);
        pStream->WriteF32(_Zoom);
        pStream->WriteBit(_bProcessUpdates);
        pStream->WriteBit(_bZoom);
        pStream->WriteBit(_pFollowObject != nullptr);
        if (_pFollowObject)
            pStream->WriteCRC(_pFollowObject->id);
        pStream->WriteF32(_FollowFactor);
        pStream->WriteF32(_Azimuth);
        pStream->WriteF32(_Inclination);
        pStream->WriteF32(_Radius);
        pStream->WriteBit(_bInertia);
        pStream->WriteF32(_VerticalOffsetTarget);
        pStream->WriteF32(_CinematicSpaceOffset);
        pStream->WriteF32(_CinematicZoomTarget);
        pStream->WriteBit(_bOffsetsSaved);
        pStream->WriteF32(_SavedLookatVertOffset);
        pStream->WriteF32(_SavedTiltOffset);
    } else if (pass == LSP_LOAD) {
        _WorldMat = pStream->ReadMatrix();
        _Zoom = pStream->ReadF32();
        _bProcessUpdates = pStream->ReadBit();
        _bZoom = pStream->ReadBit();
        _pFollowObject = nullptr;
        if (pStream->ReadBit()) {
            if (const CCore *pCore = CSpawnManager::Get().GetCore(pStream->ReadCRC())) {
                _pFollowObject = pCore->GetHuman();
                if (!_pFollowObject)
                    _pFollowObject = pCore->GetVehicle();
            }
        }
        _FollowFactor = pStream->ReadF32();
        _Azimuth = pStream->ReadF32();
        _Inclination = pStream->ReadF32();
        _Radius = pStream->ReadF32();
        _bInertia = pStream->ReadBit();
        _VerticalOffsetTarget = pStream->ReadF32();
        _CinematicSpaceOffset = pStream->ReadF32();
        _CinematicZoomTarget = pStream->ReadF32();
        _bOffsetsSaved = pStream->ReadBit();
        _SavedLookatVertOffset = pStream->ReadF32();
        _SavedTiltOffset = pStream->ReadF32();
        _VerticalOffset = _VerticalOffsetTarget;
    }
}

bool CameraMain::IsPauseRestoreComplete() {
    static const float CLOSE_ANGLE = DEG2RAD;
    return Zero_abs(SubtractAngles(_Azimuth, _PauseRestoreAzimuth)) <= CLOSE_ANGLE;
}

void CameraMain::UpdateMotion(float dt) {
    UpdateAngularMotion(dt);
    CCamInfo info = _StartFrameCamInfo;
    _Inclination = info._Inclination;
    // Beside a wall the picture turns by itself; in the PC version, where the mouse has to feel firm, three times as fast
    const float autoLook = !_bInertia && !mission_touch::IsActive() ? g_CameraTune._ALLimit * 3.030303f : g_CameraTune._ALLimit;
    _Physics._PanOffset += (info._PanOffset - _Physics._PanOffset) * std::min(autoLook * dt, 1.0f);
    _Physics._TiltOffset = g_CameraTune._TiltOffset;
    // towards a wall at once, away from it slowly
    if (_Radius <= info._Radius)
        info._Radius = (info._Radius - _Radius) * g_CameraTune._CollReturnFactor * dt + _Radius;
    _Radius = info._Radius;
    UpdateSteadycam(dt);
    _RunFX.Update(_ReferenceVel.GetLength(), _CurrReferencePos, _FilteredRef, dt);
    _Physics._TargetPos = _FilteredRef + CalcSimpleOffset(info) + _RunFX.GetOffsetVec();
    _Physics._LookatPos = _FilteredRef + CalcSimpleTarget(info) + _RunFX.GetOffsetVec();
    _Vibration = _RunFX.GetVibrationLevel();
    _Physics._bInertia = _bInertia;
    _Physics.Update(dt);
    ZeroVector3 posit = _Physics.GetCurrPos();
    CameraMisc::ProvideClearance(info._RefPos + ZeroVector3(0.0f, info._VertOffset, 0.0f), posit,
            g_CameraTune._CollBuffer, posit);
    _Physics.SetPos(posit);
    _WorldMat = _Physics._Mat;
}

void CameraMain::HandleAxes(float x, float y, float dt) {
    if (g_CameraManager->IsMouseInput())
        HandleMouseAxes(x, y, dt);
    else
        HandleStickAxes(x, y, dt);
}

void CameraMain::HandleMouseAxes(float x, float y, float dt) {
    // the cursor stays where it is while the camera turns
    if (x == 0.0f) {
        if (MovementCursor()._State == CMovementCursor::LOCKED_ACTST)
            MovementCursor().SetActiveState(CMovementCursor::RELEASABLE_ACTST);
    } else if (MovementCursor()._State != CMovementCursor::INACTIVE_ACTST) {
        MovementCursor().SetActiveState(CMovementCursor::LOCKED_ACTST);
    }
    _XInput = _bZoom ? s_ZoomRotSpeed * x : x;
    const float tiltSign = GetCamFlags() & 2 ? -1.0f : 1.0f, before = _Inclination;
    _Inclination = std::clamp(_Inclination - tiltSign * y * 0.4f, g_CameraTune._MinInclination,
            g_CameraTune._MaxInclination);
    late_camera::Turned(0.0f, _Inclination - before);
}

void CameraMain::GetMouseTurn(float x, float y, float &Azimuth, float &Inclination) const {
    const float panSign = GetCamFlags() & 8 ? -1.0f : 1.0f, tiltSign = GetCamFlags() & 2 ? -1.0f : 1.0f;
    Azimuth = (_bZoom ? s_ZoomRotSpeed * x : x) * panSign * AZI_SPEED;
    Inclination = std::clamp(_Inclination - tiltSign * y * mission_mouse::CameraTiltSign() * 0.4f,
            g_CameraTune._MinInclination, g_CameraTune._MaxInclination) - _Inclination;
}

// As UpdateMotion places it; bWalls: asks for the walls there, else they are as at the last step's angles
void CameraMain::GetOrbit(float Azimuth, float Inclination, bool bWalls, ZeroMatrix &Matrix) {
    CCamInfo info = _StartFrameCamInfo;
    info._Azimuth = Azimuth;
    info._Inclination = Inclination;
    if (bWalls) {
        info._Radius = _ViewRadius;
        CalcCollision(info);
    }
    info._Radius = bWalls ? std::min(info._Radius, _Radius) : _Radius;
    CCameraPhysics physics = _Physics;
    physics._bInertia = false;
    physics._TargetPos = _FilteredRef + CalcSimpleOffset(info) + _RunFX.GetOffsetVec();
    physics._LookatPos = _FilteredRef + CalcSimpleTarget(info) + _RunFX.GetOffsetVec();
    physics.Update(0.01f);
    Matrix = physics._Mat;
}

void CameraMain::HandleStickAxes(float x, float y, float dt) {
    SquareUpInput(x, y, x, y);
    const bool bMoves = Zero_abs(x) > 0.5f || Zero_abs(y) > 0.5f;
    x = CameraMisc::OutsideDeadZone(x);
    y = CameraMisc::OutsideDeadZone(y);
    if (_bZoom)
        x = s_ZoomRotSpeed * x;
    x *= GetLookSpeed();
    _XInput = x;
    CTargetCursor &target = CTargetCursor::Get();
    CGrenadeCursor &grenade = CGrenadeCursor::Get();
    bool bSpringTilt = false;  // the stick's way is the tilt itself, and not its speed
    if (MovementCursor()._State != CMovementCursor::INACTIVE_ACTST)
        bSpringTilt = MovementCursor()._State == CMovementCursor::MOVEMENT_ACTST;
    else if (!target._bActive && !grenade._bActive)
        bSpringTilt = !_bZoom;
    const float panSign = GetCamFlags() & 8 ? -1.0f : 1.0f, tiltSign = GetCamFlags() & 2 ? -1.0f : 1.0f;
    if (!_pReference || !bSpringTilt) {
        _Inclination = std::clamp(_Inclination - tiltSign * g_CameraTune._TargInclinSpeed * (y * GetLookSpeed()) * dt,
                g_CameraTune._MinInclination, g_CameraTune._MaxInclination);
    } else {
        const float tilt = 0.0f - tiltSign * y;
        const float limit = tilt < 0.0f ? g_CameraTune._MinInclination : g_CameraTune._MaxInclination;
        _Inclination = (limit - g_CameraTune._DefaultInclination) * Zero_abs(tilt) + g_CameraTune._DefaultInclination;
    }
    if (!_pReference) {
        _Azimuth += panSign * x * dt * 3.0f;
        CameraMisc::CalcOrient(_Azimuth, _Inclination, _WorldMat);
        return;
    }
    // the cursors stay where they are while the camera turns
    if (bMoves) {
        if (MovementCursor()._State != CMovementCursor::INACTIVE_ACTST && MovementCursor()._State != CMovementCursor::LOCKED_ACTST)
            MovementCursor().SetActiveState(CMovementCursor::LOCKED_ACTST);
        if (target._bActive && target._State != HUD_TARGET_CURSOR_STATE_LOCKED)
            target._State = HUD_TARGET_CURSOR_STATE_LOCKED;
        if (grenade._bActive && grenade._State != HUD_GRENADE_CURSOR_STATE_LOCKED)
            grenade._State = HUD_GRENADE_CURSOR_STATE_LOCKED;
        CFogOfWar::Get()._fInputIdle = 0.0f;
    } else {
        if (MovementCursor()._State == CMovementCursor::LOCKED_ACTST)
            MovementCursor().SetActiveState(CMovementCursor::RELEASABLE_ACTST);
        if (target._bActive && target._State == HUD_TARGET_CURSOR_STATE_LOCKED)
            target._State = HUD_TARGET_CURSOR_STATE_RELEASABLE;
        if (grenade._bActive && grenade._State == HUD_GRENADE_CURSOR_STATE_LOCKED)
            grenade._State = HUD_GRENADE_CURSOR_STATE_RELEASABLE;
    }
}

// The nearer to what it looks at, the steadier
void CameraMain::UpdateSteadycam(float dt) {
    const float range = _ViewRadius - 0.3f;
    if (range <= 0.01f)
        return;
    const float ratio = g_CameraTune._NudgeSteadycamRatio;
    const float distance = (_Physics._LookatPos - _Physics.GetCurrPos()).GetLength() - 0.3f;
    _SteadyCamMultiplier = std::min(std::max((1.0f - ratio) / range * distance + ratio, ratio), 1.0f);
}

void CameraMain::Follow(float AzimuthFactor, float InclinFactor, float dt) {
    dt = std::min(dt, 0.06666667f);
    if (_bPauseRestore)
        return;
    _Azimuth += g_CameraTune._NudgeAzimuthSpeed * AzimuthFactor * dt;
    _Inclination = std::clamp(_Inclination + g_CameraTune._NudgeInclinSpeed * InclinFactor * dt,
            g_CameraTune._MinInclination, g_CameraTune._MaxInclination);
}

void CameraMain::SetReferenceObject(ZeroObject *pObject, bool bUseAttachmentPoint) {
    if (pObject == _pReference)
        return;
    _pReference = pObject;
    if (!pObject) {
        _pReferenceHelmet = nullptr;
        return;
    }
    _pReferenceHelmet = bUseAttachmentPoint
            ? static_cast<ZeroObject *>(pObject->ZeroBaseNode::Find(ATTACHMENT_NODE_CRC)) : nullptr;
    _FilteredRef = GetRefPos();
    _OldReferencePos = _FilteredRef;
    _ReferenceVel.Set(0.0f, 0.0f, 0.0f);
}

void CameraMain::SetFollowObject(ZeroObject *pObject, float FollowFactor, bool bCut) {
    _pFollowObject = pObject;
    _FollowFactor = FollowFactor;
    if (!pObject || _bPauseRestore)
        return;
    const ZeroVector3 way = ZeroVector3(pObject->_WorldMtx.posit___) - _FilteredRef;
    _Azimuth = Zero_atan2(way.z, way.x);
    if (bCut)
        CutTo(_Azimuth);
}

void CameraMain::SetCinematicZoom(float ZoomTarget, float Duration) {
    if (ZoomTarget >= 1e-06f && Duration >= 1e-06f) {
        _CinematicZoomTarget = ZoomTarget;
        _CinematicZoomSpeed = (ZoomTarget - _Zoom) / Duration;
    } else {
        _CinematicZoomTarget = 0.0f;
        _CinematicZoomSpeed = 0.0f;
    }
}

void CameraMain::SetLookatOffsets(float LinearOffset, float TiltAngleOffset) {
    if (!_bOffsetsSaved) {
        _SavedLookatVertOffset = g_CameraTune._LookatVertOffset;
        _SavedTiltOffset = g_CameraTune._TiltOffset;
    }
    g_CameraTune._LookatVertOffset = LinearOffset;
    g_CameraTune._TiltOffset = TiltAngleOffset;
    _bOffsetsSaved = true;
}

void CameraMain::SetVerticalOffset(float Offset, float Duration) {
    _VerticalOffsetTarget = Offset;
    if (Duration > 1e-06f) {
        _VerticalOffsetSpeed = (Offset - _VerticalOffset) / Duration;
    } else {
        _VerticalOffsetSpeed = 0.0f;
        _VerticalOffset = Offset;
    }
}

void CameraMain::UpdateAngularMotion(float dt) {
    const float panSign = GetCamFlags() & 8 ? -1.0f : 1.0f;
    if (!_bInertia && !CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE) && !CScriptManager::Get()._bGameOver) {
        _Azimuth += _XInput * panSign * AZI_SPEED + _Rotation * dt;
        late_camera::Turned(_XInput * panSign * AZI_SPEED, 0.0f);
        if (_bPauseRestore)
            _Azimuth += SubtractAngles(_PauseRestoreAzimuth, _Azimuth) * dt * 7.0f;
        CameraMisc::RenormAng(_Azimuth);
        _XInput = 0.0f;
        return;
    }
    const float push = Zero_abs(_XInput) > 1e-06f ? _XInput * panSign * g_CameraTune._AzimuthAccel : 0.0f;
    _AzimuthVel += (push - _AzimuthVel * g_CameraTune._AzimuthResist) * dt;
    _Azimuth += (_Rotation + _AzimuthVel) * dt;
    if (_bPauseRestore)
        _Azimuth += SubtractAngles(_PauseRestoreAzimuth, _Azimuth) * dt * 7.0f;
    CameraMisc::RenormAng(_Azimuth);
    _InclinationVel += (0.0f - _InclinationVel * g_CameraTune._AzimuthResist) * dt;
    _Inclination = std::clamp(_Inclination + _InclinationVel * dt, g_CameraTune._MinInclination,
            g_CameraTune._MaxInclination);
}

void CameraMain::CalcTargetInfo(CameraMain::CCamInfo &CamInfo) {
    CalcCollision(CamInfo);
    if (_bZoom) {
        // while zoomed the picture does not turn away from walls
        CamInfo._PanOffset = *s_HACKOldPan;
        CCamInfo info = CamInfo;
        CalcAutolook(info);
        *s_HACKZoomPan = info._PanOffset;
        return;
    }
    CalcAutolook(CamInfo);
    *s_HACKZoomPan = CamInfo._PanOffset;
    *s_HACKOldPan = CamInfo._PanOffset;
}

ZeroVector3 CameraMain::CalcSimpleOffset(const CameraMain::CCamInfo &CamInfo) {
    const ZeroVector3 front = CameraMisc::CalcFrontVec(CamInfo._Azimuth, CamInfo._Inclination);
    return ZeroVector3(0.0f, _CinematicSpaceOffset + CamInfo._VertOffset, 0.0f) - front * CamInfo._Radius +
            CalcRightVec(front) * CamInfo._SideOffset;
}

void CameraMain::CalcCollision(CameraMain::CCamInfo &CamInfo) {
    const float length = g_CameraTune._CollBuffer + CamInfo._Radius;
    CCamInfo info = CamInfo;
    info._Radius = length;
    const ZeroVector3 offset = CalcSimpleOffset(info);
    const ZeroVector3 start = CamInfo._RefPos + ZeroVector3(0.0f, CamInfo._VertOffset, 0.0f);
    float radius = length;
    // a side ray's wall counts the less the further it is from the middle
    const auto Trace = [&](const ZeroVector3 &way, const float factor) {
        CHavokUtils::CCastResult result(3);
        if (CHavokUtils::CastRay(start, CamInfo._RefPos + way, result, HK_LAYER_RAYCAST_CAMERA, 0))
            radius = std::min(radius, length - (length - (result._kPoint - start).GetLength()) * factor -
                    g_CameraTune._CollBuffer);
    };
    Trace(offset, 1.0f);
    for (const float angle : {0.0f - g_CameraTune._CollRayAngle, g_CameraTune._CollRayAngle}) {
        const ZeroMatrix turn = YawMatrix(angle);
        ZeroVector3 way = offset;
        float factor = 1.0f;
        for (int i = 0; i < g_CameraTune._CollRaysPerSide; i++) {
            way = turn.RotateVector(way);
            Trace(way, factor);
            factor *= g_CameraTune._CollRayFactor;
        }
    }
    CamInfo._Radius = std::min(CamInfo._Radius, std::max(radius, g_CameraTune._CollMinRadius));
}

// Turns the picture away from walls beside the camera: by how much
bool CameraMain::CalcAutolook(CameraMain::CCamInfo &CamInfo) {
    CamInfo._PanOffset = 0.0f;
    const ZeroVector3 start = CamInfo._RefPos + CalcSimpleOffset(CamInfo);
    ZeroVector3 front;
    GetUnitXZ(CameraMisc::CalcFrontVec(CamInfo._Azimuth, CamInfo._Inclination), front);
    front *= g_CameraTune._ALFrontDist;
    for (const float side : {-1.0f, 1.0f}) {
        ZeroVector3 way = YawMatrix(side * g_CameraTune._ALInnerAngle).RotateVector(front);
        const ZeroMatrix turn = YawMatrix(side * g_CameraTune._ALRayAngle);
        for (int i = 0; i < g_CameraTune._ALRaysPerSide; i++) {
            CHavokUtils::CCastResult result(3);
            if (CHavokUtils::CastRay(start, start + way, result, HK_LAYER_RAYCAST_DEFAULT, 0)) {
                const float distance = std::max((result._kPoint - start).GetLength(), g_CameraTune._ALCutoffDist);
                CamInfo._PanOffset += side * ((g_CameraTune._ALFrontDist - distance) * CamInfo._Radius *
                        g_CameraTune._ALFactor);
            }
            way = turn.RotateVector(way);
        }
    }
    return Zero_abs(CamInfo._PanOffset) > 1e-06f;
}

ZeroVector3 CameraMain::GetRefPos() {
    const ZeroVector3 reference = _pReference->_WorldMtx.posit___;
    if (!_pReferenceHelmet)
        return reference;
    const ZeroVector3 helmet = _pReferenceHelmet->_WorldMtx.posit___;
    // a head behind a wall is no place for the camera to look at
    const ZeroVector3 from = reference + ZeroVector3(0.0f, g_CameraTune._MainInsideWallDetecionOffset, 0.0f);
    ZeroVector3 to = helmet + ZeroVector3(0.0f, _VerticalOffset + g_CameraTune._RefVertOffset, 0.0f);
    to += (to - from) * 0.2f;
    CHavokUtils::CCastResult result(3);
    if (CHavokUtils::CastRay(from, to, result, HK_LAYER_RAYCAST_CAMERA, 0))
        return reference + ZeroVector3(0.0f, g_CameraTune._MainInsideWallCorrectionOffset, 0.0f);
    return helmet;
}

void CameraMain::Clear() {
    ClearBaseClass();
    _SteadyCamMultiplier = 1.0f;
    _bPauseRestore = false;
    _CurrReferencePos.Set(0.0f, 0.0f, 0.0f);
    _OldReferencePos.Set(0.0f, 0.0f, 0.0f);
    _ReferenceVel.Set(0.0f, 0.0f, 0.0f);
    _FilteredRef.Set(0.0f, 0.0f, 0.0f);
    _FollowFactor = 1.0f;
    _pReference = nullptr;
    _pReferenceHelmet = nullptr;
    _pFollowObject = nullptr;
    _Azimuth = 0.0f;
    _AzimuthVel = 0.0f;
    _Inclination = 0.0f;
    _InclinationVel = 0.0f;
    _Radius = 3.0f;
    _ViewRadius = 0.0f;
    _bInertia = true;
    _VerticalOffset = 0.0f;
    _VerticalOffsetTarget = 0.0f;
    _VerticalOffsetSpeed = 0.0f;
    _CinematicSpaceOffset = 0.0f;
    _PauseRestoreAzimuth = 0.0f;
    _FrameDT = 0.0f;
    _XInput = 0.0f;
    _CinematicZoomTarget = 0.0f;
    _CinematicZoomSpeed = 0.0f;
    _bOffsetsSaved = false;
    _SavedLookatVertOffset = 0.0f;
    _SavedTiltOffset = 0.0f;
    _Rotation = 0.0f;
}

CameraMain::~CameraMain() {}

ZeroObject *CameraMain::GetReferenceObject() const {
    return _pReference;
}

ZeroObject *CameraMain::GetFollowObject() const {
    return _pFollowObject;  // inlined
}

void CameraMain::SetAzimuth(float value) {
    _Azimuth = value;  // inlined
}

float CameraMain::GetAzimuth() const {
    return _Azimuth;  // inlined
}

void CameraMain::SetViewRadius(float value) {
    _ViewRadius = value;  // inlined
}

float CameraMain::GetViewRadius() const {
    return _ViewRadius;  // inlined
}

void CameraMain::SetRotation(float value) {
    _Rotation = value;  // inlined
}

ZeroVector3 CameraMain::CalcSimpleTarget(const CameraMain::CCamInfo &CamInfo) {
    const ZeroVector3 right = CalcRightVec(CameraMisc::CalcFrontVec(CamInfo._Azimuth, CamInfo._Inclination));
    return ZeroVector3(0.0f, _CinematicSpaceOffset + g_CameraTune._LookatVertOffset, 0.0f) + right * GetSideOffset();
}

// The original has it as a constant
float CameraMain::GetSideOffset() {
    return 0.0f;
}

CameraMain::CCamInfo::CCamInfo(ZeroVector3 RefPos, float Radius, float Azimuth, float Inclination, float VertOffset,
        float PanOffset, float SideOffset) :
    _RefPos(RefPos), _Radius(Radius), _Azimuth(Azimuth), _Inclination(Inclination), _VertOffset(VertOffset),
    _PanOffset(PanOffset), _SideOffset(SideOffset) {}

CameraMain::CCamInfo::CCamInfo() : CCamInfo(ZeroVector3(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f) {}

CameraMain::CameraMain() {
    _pPrevReference = nullptr;
    _SavedAzimuth = 0.0f;
    Clear();
}

void CameraMain::RestoreLookatOffsets() {
    if (!_bOffsetsSaved)
        return;
    g_CameraTune._LookatVertOffset = _SavedLookatVertOffset;
    g_CameraTune._TiltOffset = _SavedTiltOffset;
    _bOffsetsSaved = false;
}

void CameraMain::SetWorldMatrix(const ZeroMatrix &Mat) {
    _Physics.SetWorldMatrix(Mat);
    Camera::SetWorldMatrix(Mat);
}

}  // namespace fswth
