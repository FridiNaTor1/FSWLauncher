#include "fswth/camera/CameraFlybyPhysics.h"

#include <algorithm>

#include "fswth/camera/CameraMisc.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/utility/Utility.h"

namespace fswth {

CameraFlybyAngControl::CameraFlybyAngControl() {
    _Target = 0.0f;
    _Pos = 0.0f;
    _Vel = 0.0f;
    _OldTargetPos = 0.0f;
}

// The same as CCamAngControl::Update, twice in the original too
void CameraFlybyAngControl::Update(float dt) {
    CameraMisc::RenormAng(_Target);
    float targetVel = SubtractAngles(_Target, _OldTargetPos) / dt;
    if (Zero_abs(targetVel) > 15.0f)
        targetVel = 0.0f;
    float vel = SubtractAngles(_Target, _Pos) * g_CameraTune._AngularFactor + targetVel;
    if (Zero_abs(vel) > g_CameraTune._AngularMaxVel)
        vel = g_CameraTune._AngularMaxVel * (vel < 0.0f ? -1.0f : 1.0f);
    const float change = vel - _Vel;
    float limit = g_CameraTune._AngularMaxDecel * dt;
    if (_Vel * change > 0.0f || Zero_abs(_Vel) < limit)
        limit = g_CameraTune._AngularMaxAccel * dt;
    if (Zero_abs(change) <= Zero_abs(limit))
        _Vel = vel;
    else
        _Vel += (change < 0.0f ? -1.0f : 1.0f) * limit;
    _Pos += _Vel * dt;
    CameraMisc::RenormAng(_Pos);
    _OldTargetPos = _Target;
}

CameraFlybyPhysics::CameraFlybyPhysics() {
    _Mat = GetIdentityMatrix();
    _LookatPos.Set(1.0f, 0.0f, 0.0f);
}

void CameraFlybyPhysics::Cut() {
    SetPos(_TargetPos);
    _Vel.Set(0.0f, 0.0f, 0.0f);
    _PanController.Cut();
    _TiltController.Cut();
}

void CameraFlybyPhysics::CutTo(const ZeroVector3 &Pos, float Pan, float Tilt) {
    _OldTargetPos = Pos;
    _TargetPos = Pos;
    _PanController._Target = Pan;
    _TiltController._Target = Tilt;
    Cut();
}

void CameraFlybyPhysics::Update(float dt, bool bSkipAvoidance) {
    if (dt <= 1e-06f)
        return;
    UpdatePosition(dt, bSkipAvoidance);
    UpdatePanAndTilt(dt);
}

void CameraFlybyPhysics::SetWorldMatrix(const ZeroMatrix &Mat) {
    float pan, tilt;
    CameraMisc::CalcAnglesFromVector(Mat.front___, pan, tilt);
    CutTo(Mat.posit___, pan, tilt);
}

void CameraFlybyPhysics::UpdatePosition(float dt, bool bSkipAvoidance) {
    ZeroVector3 targetVel = (_TargetPos - _OldTargetPos) * (dt == 0.0f ? 0.0f : 1.0f / dt);
    if (targetVel.GetLength() > 30.0f)
        targetVel.Set(0.0f, 0.0f, 0.0f);
    ZeroVector3 vel = (_TargetPos - GetCurrPos()) * g_CameraTune._Factor + targetVel;
    if (!bSkipAvoidance) {
        ProcessExclusionZone(vel);
        ProcessWallAvoidance(vel);
        LimitVelocity(vel, targetVel);
    }
    const ZeroVector3 change = vel - _Vel;
    float limit = g_CameraTune._MaxDecel * dt;
    if (_Vel.Dot(change) > 0.0f || _Vel.GetLengthSq() < limit * limit)
        limit = g_CameraTune._MaxAccel * dt;
    if (change.GetLengthSq() <= limit * limit)
        _Vel = vel;
    else
        _Vel += change.GetNormalize() * limit;
    SetPos(GetCurrPos() + _Vel * dt);
    _OldTargetPos = _TargetPos;
}

void CameraFlybyPhysics::UpdatePanAndTilt(float dt) {
    const ZeroVector3 way = _LookatPos - GetCurrPos();
    _PanController._Target = Zero_atan2(way.z, way.x);
    _PanController.Update(dt);
    _TiltController.Update(dt);
    CameraMisc::CalcOrient(_PanController._Pos, _TiltController._Pos, _Mat);
}

// Around what it looks at, when its target is on the other side
void CameraFlybyPhysics::ProcessExclusionZone(ZeroVector3 &Vel) {
    const float speed = Vel.GetLengthXZ();
    if (speed < 1e-06f)
        return;
    const ZeroVector3 way = ZeroVector3(Vel.x, 0.0f, Vel.z) * (1.0f / speed);
    ZeroVector3 toLookat = _LookatPos - GetCurrPos();
    const float lookatDistance = toLookat.GetLengthXZ();
    if (lookatDistance < 1e-06f)
        return;
    toLookat = ZeroVector3(toLookat.x, 0.0f, toLookat.z) * (1.0f / lookatDistance);
    const ZeroVector3 beyond = _LookatPos - _TargetPos;
    if (beyond.DotXZ(toLookat) > -1e-06f)
        return;
    const float ahead = toLookat.DotXZ(way);
    if (ahead <= g_CameraTune._ExclusionZoneWidth)
        return;
    const ZeroVector3 side(toLookat.z, 0.0f, 0.0f - toLookat.x);
    const ZeroVector3 toTarget = _TargetPos - GetCurrPos();
    const float targetDistance = toTarget.GetLengthXZ();
    if (targetDistance < 1e-06f)
        return;
    const float targetSide = side.DotXZ(toTarget * (1.0f / targetDistance)), waySide = side.DotXZ(way);
    const float turn = Zero_abs(waySide) < Zero_abs(targetSide) ? targetSide : waySide;
    Vel += side * (1.0f / targetDistance * beyond.GetLengthXZ() * (turn < 0.0f ? -1.0f : 1.0f) *
            g_CameraTune._ExclusionZoneFactor * (ahead - g_CameraTune._ExclusionZoneWidth) *
            (1.0f - g_CameraTune._ExclusionZoneWidth));
}

// Two rays from the target, a little to the left and to the right of the camera: to the side with more room
void CameraFlybyPhysics::ProcessWallAvoidance(ZeroVector3 &Vel) {
    const float speed = Vel.GetLength();
    if (speed < 1e-06f)
        return;
    const ZeroVector3 way = GetCurrPos() - _TargetPos;
    const float distance = way.GetLength();
    if (distance < 1e-06f)
        return;
    float room[2];
    for (int i = 0; i < 2; i++) {
        const float angle = i ? 0.0f - g_CameraTune._WallAvoidAngle : g_CameraTune._WallAvoidAngle;
        const ZeroVector3 ray = YawMatrix(angle).RotateVector(way * g_CameraTune._WallAvoidLen);
        ZeroVector3 hit;
        room[i] = g_CameraTune._WallAvoidLen * distance;
        if (CameraMisc::TraceLine(_TargetPos, _TargetPos + ray, &hit, nullptr, CAMERA_TRACELINE_TYPE_WALL_AVOIDANCE,
                    false, false))
            room[i] = (hit - _TargetPos).GetLength();
    }
    const float force = (room[1] - room[0]) / (g_CameraTune._WallAvoidLen * distance) *
            g_CameraTune._WallAvoidFactor * speed;
    const ZeroVector3 dir = way * (1.0f / distance);
    Vel -= ZeroVector3(dir.z, dir.y, 0.0f - dir.x) * force;
}

// Slower when it does not go the way its target goes
void CameraFlybyPhysics::LimitVelocity(ZeroVector3 &Vel, const ZeroVector3 &OrigTargetVel) {
    const float vel = Vel.GetLength(), target = OrigTargetVel.GetLength();
    if (vel < 1e-06f || target < 1e-06f) {
        Vel.LimitLength(g_CameraTune._MaxVel);
        return;
    }
    const float distance = (GetCurrPos() - _LookatPos).GetLength() * g_CameraTune._LookatDistFactor;
    const float limit = std::min(std::max(g_CameraTune._LookatMinVel, distance), g_CameraTune._MaxVel);
    Vel.LimitLength((OrigTargetVel.Dot(Vel) / (target * vel) + 1.0f) * 0.5f * target + limit);
}

void CameraFlybyAngControl::Cut() {
    _OldTargetPos = _Target;
    _Pos = _Target;
    _Vel = 0.0f;
}

float CameraFlybyAngControl::GetCurrPos() {
    return _Pos;
}

const ZeroVector3 &CameraFlybyPhysics::GetCurrPos() {
    return _Mat.posit___;
}

const ZeroVector3 &CameraFlybyPhysics::GetCurrVel() {
    return _Vel;
}

void CameraFlybyPhysics::SetPos(const ZeroVector3 &value) {
    _Mat.posit___ = ZeroVector4(value, 1.0f);
}

void CameraFlybyPhysics::SetVel(const ZeroVector3 &value) {
    _Vel = value;  // inlined
}

float CameraFlybyPhysics::GetCurrPan() {
    return _PanController._Pos;
}

float CameraFlybyPhysics::GetPanTarget() {
    return _PanController._Target;
}

const ZeroMatrix &CameraFlybyPhysics::GetWorldMatrix() const {
    return _Mat;
}

}  // namespace fswth
