#include "fswth/camera/CameraPhysics.h"

#include "fswth/camera/CameraMisc.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/Utility.h"

namespace fswth {

CCamAngControl::CCamAngControl() {
    _Target = 0.0f;
    _Pos = 0.0f;
    _Vel = 0.0f;
    _OldTargetPos = 0.0f;
}

void CCamAngControl::Update(float dt) {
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

CCameraPhysics::CCameraPhysics() {
    _Mat = GetIdentityMatrix();
    _bInertia = true;
    _LookatPos.Set(1.0f, 0.0f, 0.0f);
    _PanOffset = 0.0f;
    _PanAttenRadius = 3.0f;
    _TiltOffset = 0.0f;
    _TiltAttenRadius = 3.0f;
}

void CCameraPhysics::Cut() {
    _OldTargetPos = _TargetPos;
    SetPos(_OldTargetPos);
    _Vel.Set(0.0f, 0.0f, 0.0f);
    _PanController.Cut();
    _TiltController.Cut();
    CameraMisc::CalcOrient(_PanController._Pos, _TiltController._Pos, _Mat);
}

void CCameraPhysics::CutTo(const ZeroVector3 &Pos, float Pan, float Tilt) {
    _TargetPos = Pos;
    _PanController._Target = Pan;
    _TiltController._Target = Tilt;
    Cut();
}

void CCameraPhysics::Update(float dt) {
    if (dt <= 1e-06f)
        return;
    UpdatePosition(dt);
    UpdatePanAndTilt(dt);
}

void CCameraPhysics::SetWorldMatrix(const ZeroMatrix &Mat) {
    float pan, tilt;
    CameraMisc::CalcAnglesFromVector(Mat.front___, pan, tilt);
    CutTo(Mat.posit___, pan, tilt);
}

void CCameraPhysics::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteBit(_bInertia);
        for (const ZeroVector3 *v : {&_TargetPos, &_LookatPos}) {
            pStream->WriteF32(v->x);
            pStream->WriteF32(v->y);
            pStream->WriteF32(v->z);
        }
        for (const float f : {_PanOffset, _PanAttenRadius, _TiltOffset, _TiltAttenRadius, _PanController._Target,
                 _TiltController._Target})
            pStream->WriteF32(f);
    } else if (pass == LSP_LOAD) {
        _bInertia = pStream->ReadBit();
        for (ZeroVector3 *v : {&_TargetPos, &_LookatPos}) {
            v->x = pStream->ReadF32();
            v->y = pStream->ReadF32();
            v->z = pStream->ReadF32();
        }
        for (float *f : {&_PanOffset, &_PanAttenRadius, &_TiltOffset, &_TiltAttenRadius, &_PanController._Target,
                 &_TiltController._Target})
            *f = pStream->ReadF32();
        Cut();
    }
}

void CCameraPhysics::UpdatePosition(float dt) {
    if (!_bInertia && !CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE) && !CScriptManager::Get()._bGameOver) {
        SetPos(_TargetPos);
        _Vel.Set(0.0f, 0.0f, 0.0f);
        _OldTargetPos = _TargetPos;
        return;
    }
    ZeroVector3 vel = (_TargetPos - _OldTargetPos) * (dt == 0.0f ? 0.0f : 1.0f / dt);
    if (vel.GetLength() > 100.0f)
        vel.Set(0.0f, 0.0f, 0.0f);
    vel += (_TargetPos - GetCurrPos()) * g_CameraTune._Factor;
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

void CCameraPhysics::UpdatePanAndTilt(float dt) {
    const float distance = (GetCurrPos() - _LookatPos).GetLength();
    if (distance > 1e-06f)
        CameraMisc::CalcAnglesFromLookat(GetCurrPos(), _LookatPos, _PanController._Target, _TiltController._Target);
    if (_PanAttenRadius < 1e-06f)
        _PanAttenRadius = 1e-06f;
    if (_TiltAttenRadius < 1e-06f)
        _TiltAttenRadius = 1e-06f;
    _PanController._Target += _PanOffset * (distance <= _PanAttenRadius ? 1.0f : _PanAttenRadius / distance);
    _TiltController._Target += _TiltOffset * (distance <= _TiltAttenRadius ? 1.0f : _TiltAttenRadius / distance);
    if (_bInertia || CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE) || CScriptManager::Get()._bGameOver) {
        _PanController.Update(dt);
        _TiltController.Update(dt);
    } else {
        _PanController.Cut();
        _TiltController.Cut();
    }
    CameraMisc::CalcOrient(_PanController._Pos, _TiltController._Pos, _Mat);
}

void CCamAngControl::Cut() {
    _OldTargetPos = _Target;
    _Pos = _Target;
    _Vel = 0.0f;
}

float CCamAngControl::GetCurrPos() {
    return _Pos;
}

const ZeroVector3 &CCameraPhysics::GetCurrPos() {
    return _Mat.posit___;
}

const ZeroVector3 &CCameraPhysics::GetCurrVel() {
    return _Vel;
}

void CCameraPhysics::SetPos(const ZeroVector3 &value) {
    _Mat.posit___ = ZeroVector4(value, 1.0f);
}

void CCameraPhysics::SetVel(const ZeroVector3 &value) {
    _Vel = value;  // inlined
}

float CCameraPhysics::GetCurrPan() {
    return _PanController._Pos;
}

float CCameraPhysics::GetPanTarget() {
    return _PanController._Target;
}

const ZeroMatrix &CCameraPhysics::GetWorldMatrix() const {
    return _Mat;
}

void CCameraPhysics::ProcessExclusionZone(ZeroVector3 &) {}  // declared only: the original has no code for it

void CCameraPhysics::ProcessWallAvoidance(ZeroVector3 &) {}  // declared only: the original has no code for it

}  // namespace fswth
