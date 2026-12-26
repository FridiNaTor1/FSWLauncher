#include "fswth/hud/hud_util/UIMesh.h"

#include <algorithm>
#include <cmath>

#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/runtime/unported.h"

namespace fswth {

bool CUIMesh::Load(CRC mesh) {
    _pMesh = LoadMesh(nullptr, mesh, false);
    return _pMesh != nullptr;
}

void CUIMesh::CleanUp() {
    Wipe();
}

void CUIMesh::Submit(ZeroCamera *pCam) {
    if (!_pMesh || (_Flags & INVISIBLE) || _Color.a * _Alpha < 1.0f / 256.0f)
        return;
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const ZeroColor tweak = pVideo->_TweakColor;
    pVideo->_TweakColor = ZeroColor(ZeroColorValue(_Color.r, _Color.g, _Color.b, _Color.a * _Alpha));
    _pMesh->SetLocalMatrix(_Mat);
    _pMesh->UpdateWorldMatrix(true);
    _pMesh->Render(4);
    pVideo->_TweakColor = tweak;
}

void CUIMesh::Wipe() {
    _Mat = GetIdentityMatrix();
    if (_pMesh)
        _pMesh->Release();
    _pMesh = nullptr;
    _Flags = 0;
    _Alpha = 1.0f;
    _Color = ZeroColorValue(1.0f, 1.0f, 1.0f, 1.0f);
}

void CUIAnimMesh::Update(float dt) {
    CorrectParams();
    if (std::fabs(_AlphaTarget - _Alpha) > dt * _AlphaFadeSpeed)
        _Alpha = std::clamp(_Alpha + (_AlphaTarget < _Alpha ? -1.0f : 1.0f) * dt * _AlphaFadeSpeed, 0.0f, 1.0f);
    else
        _Alpha = _AlphaTarget;
    UpdatePosition(dt);
    _Mat = GetIdentityMatrix();
    if (std::fabs(_ScaleTarget - _Scale) > dt * _ScaleSpeed)
        _Scale += (_ScaleTarget < _Scale ? -1.0f : 1.0f) * dt * _ScaleSpeed;
    else
        _Scale = _ScaleTarget;
    _Mat.front___.x = _Stretch.x * _Scale;
    _Mat.up___.y = _Stretch.y * _Scale;
    _Mat.right___.z = _Stretch.z * _Scale;
    const ZeroVector4 origin(0.0f, 0.0f, 0.0f, 1.0f);
    if (_RotationAxis.Dot(_RotationAxis) > 0.80999994f) {
        _Angle += _RotationSpeed * dt;
        _Angle -= std::floor(_Angle * 0.15915494f) * 6.2831855f;
        const float s = std::sin(_Angle * 0.5f);
        _Mat *= ZeroMatrix(ZeroQuaternion(std::cos(_Angle * 0.5f), s * _RotationAxis.x, s * _RotationAxis.y, s * _RotationAxis.z), origin);
    }
    UpdateOrientation(dt);
    _Mat *= ZeroMatrix(_Orient, origin);
    _Mat.posit___ = ZeroVector4(_Pos, 1.0f);
}

void CUIAnimMesh::SetRotation(ZeroVector3 axis, float speed) {
    if (axis.Dot(axis) >= 1.0000001e-06f) {
        _RotationAxis = axis.GetNormalize();
        _RotationSpeed = speed;
    }
}

ZeroQuaternion CUIAnimMesh::RollPitchYawQuat(float roll, float pitch, float yaw) {
    const ZeroQuaternion r(std::cos(roll * 0.5f), std::sin(roll * 0.5f), 0.0f, 0.0f);
    const ZeroQuaternion p(std::cos(pitch * 0.5f), 0.0f, 0.0f, std::sin(pitch * 0.5f));
    const ZeroQuaternion y(std::cos(yaw * 0.5f), 0.0f, std::sin(yaw * 0.5f), 0.0f);
    return y * p * r;
}

// The original steers the speed to zero, not to the target: _TargetPos and _PosFactor go unused.
void CUIAnimMesh::UpdatePosition(float dt) {
    if (dt < 0.0001f)
        return;
    const ZeroVector3 change = ZeroVector3(0.0f, 0.0f, 0.0f) - _Vel;
    float step = _MaxDecel * dt;
    if (_Vel.Dot(change) > 0.0f || _Vel.Dot(_Vel) < step * step)
        step = _MaxAccel * dt;
    if (change.Dot(change) <= step * step)
        _Vel = ZeroVector3(0.0f, 0.0f, 0.0f);
    else
        _Vel += change.GetNormalize() * step;
    _Pos += _Vel * dt;
}

void CUIAnimMesh::UpdateOrientation(float dt) {
    _Orient = Interpolate(_Orient, _TargetOrient, std::clamp(_OrientFactor * dt, 0.0f, 1.0f));
}

void CUIAnimMesh::CorrectParams() {
    _AlphaFadeSpeed = std::max(_AlphaFadeSpeed, 0.0001f);
    _AlphaTarget = std::clamp(_AlphaTarget, 0.0f, 1.0f);
    _ScaleSpeed = std::max(_ScaleSpeed, 0.0001f);
    _PosFactor = std::max(_PosFactor, 0.0001f);
    _MaxAccel = std::max(_MaxAccel, 0.0001f);
    _MaxDecel = std::max(_MaxDecel, 0.0001f);
}

void CUIAnimMesh::WipeAnimMesh() {
    const ZeroVector3 zero(0.0f, 0.0f, 0.0f);
    _AlphaFadeSpeed = 4.0f;
    _AlphaTarget = 1.0f;
    _OrientFactor = 5.0f;
    _TargetOrient = ZeroQuaternion();
    _ScaleSpeed = 4.0f;
    _ScaleTarget = 1.0f;
    _PosFactor = 10.0f;
    _MaxAccel = 25.0f;
    _MaxDecel = 100.0f;
    _TargetPos = zero;
    _RotationAxis = zero;
    _RotationSpeed = 0.0f;
    _Angle = 0.0f;
    _Orient = ZeroQuaternion();
    _Scale = 1.0f;
    _Pos = zero;
    _Vel = zero;
    _Stretch = ZeroVector3(1.0f, 1.0f, 1.0f);
}

CUIAnimMesh::CUIAnimMesh(CRC mesh) : CUIAnimMesh() {
    Load(mesh);
}

float CUIAnimMesh::GetAlphaTarget() const {
    return _AlphaTarget;  // inlined
}

const ZeroVector3 &CUIAnimMesh::GetRotationAxis() const {
    return _RotationAxis;  // inlined
}

float CUIAnimMesh::GetRotationSpeed() const {
    return _RotationSpeed;  // inlined
}

float CUIAnimMesh::GetRotationAngle() const {
    return _Angle;
}

void CUIAnimMesh::SetRotationAngle(float angle) {
    _Angle = angle;
}

void CUIAnimMesh::SetOrient(const ZeroQuaternion &value) {
    _Orient = value;  // inlined
}

const ZeroQuaternion &CUIAnimMesh::GetOrient() const {
    return _Orient;  // inlined
}

ZeroQuaternion CUIAnimMesh::AxisAnglesQuat(ZeroVector3) {
    UNPORTED_RETURN("CUIAnimMesh::AxisAnglesQuat", ZeroQuaternion);  // inlined
}

void CUIAnimMesh::SetScale(float value) {
    _Scale = value;  // inlined
}

float CUIAnimMesh::GetScale() const {
    return _Scale;  // inlined
}

const ZeroVector3 &CUIAnimMesh::GetPos() const {
    return _Pos;  // inlined
}

const ZeroVector3 &CUIAnimMesh::GetVel() const {
    return _Vel;  // inlined
}

void CUIAnimMesh::SetStretch(ZeroVector3 value) {
    _Stretch = value;  // inlined
}

CUIMesh::CUIMesh(CRC mesh) : CUIMesh() {
    Load(mesh);
}

CUIMesh::CUIMesh() : _pMesh(nullptr) {
    Wipe();
}

void CUIMesh::SetMesh(ZeroObject *value) {
    _pMesh = value;  // inlined
}

void CUIMesh::SetColor(ZeroColorValue value) {
    _Color = value;  // inlined
}

float CUIMesh::GetAlpha() const {
    return _Alpha;  // inlined
}

bool CUIMesh::IsValid() const {
    return _pMesh != nullptr;
}

void CUIMesh::SetFlag(CUIMesh::TFlags flag, bool bSet) {
    _Flags = bSet ? _Flags | flag : _Flags & ~flag;
}

void CUIMesh::ClearFlag(CUIMesh::TFlags flag) {
    _Flags &= ~flag;
}

bool CUIMesh::IsFlag(CUIMesh::TFlags flag) const {
    return (_Flags & flag) != 0;
}

CUIMesh::~CUIMesh() {
    Wipe();
}

void CUIMesh::SetAlpha(float alpha) {
    _Alpha = std::clamp(alpha, 0.0f, 1.0f);
}

CUIAnimMesh::CUIAnimMesh() {
    WipeAnimMesh();
}

CUIAnimMesh::~CUIAnimMesh() {}

void CUIAnimMesh::CleanUp() {
    Wipe();
    WipeAnimMesh();
}

void CUIAnimMesh::SetAlpha(float alpha) {
    _Alpha = _AlphaTarget = std::clamp(alpha, 0.0f, 1.0f);
}

void CUIAnimMesh::SetPos(ZeroVector3 pos) {
    _Pos.x = pos.x;
    _Pos.y = pos.y;
    _Pos.z = pos.z;
    _TargetPos.x = pos.x;
    _TargetPos.y = pos.y;
    _Vel.x = 0.0f;
    _TargetPos.z = pos.z;
    _Vel.y = 0.0f;
    _Vel.z = 0.0f;
}

}  // namespace fswth
