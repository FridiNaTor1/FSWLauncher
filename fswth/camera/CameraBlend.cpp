#include "fswth/camera/CameraBlend.h"

#include "fswth/camera/CameraMisc.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

void CameraBlend::Update(float dt) {
    if (!_bProcessUpdates || !_pBlendToMat)
        return;
    _BlendFactor += _BlendFactorVel * dt;
    const float t = _BlendFactor * dt;
    if (_BlendFactor > _BlendFactorFinal) {
        _BlendFactor = _BlendFactorFinal;
        SwapAxes(*_pBlendToMat, _bSwapAxes, _WorldMat);
    } else if (_BlendFactor > 1e-06f) {
        ZeroMatrix target;
        SwapAxes(*_pBlendToMat, _bSwapAxes, target);
        // (the original has BlendMatrices' code here)
        CameraMisc::BlendMatrices(_WorldMat, target, t, _WorldMat);
    }
    const float step = dt * _ZoomSpeed;
    if (Zero_abs(step) > 1e-06f)
        _Zoom = Zero_abs(step) <= Zero_abs(_ZoomTarget - _Zoom) ? _Zoom + step : _ZoomTarget;
    _WorldMat.posit___.w = 1.0f;
}

void CameraBlend::SetWorldMatrix(const ZeroMatrix &Mat) {
    _WorldMat = Mat;
}

// pBlendToMat has to stay: it is followed
void CameraBlend::BeginBlend(const ZeroMatrix &InitialMat, const ZeroMatrix *pBlendToMat, float BlendFactorVel,
        float BlendFactorFinal, bool bSwapAxes) {
    SetWorldMatrix(InitialMat);
    _pBlendToMat = pBlendToMat;
    _BlendFactorVel = BlendFactorVel;
    _BlendFactorFinal = BlendFactorFinal;
    _BlendFactor = 0.0f;
    _bSwapAxes = bSwapAxes;
}

void CameraBlend::BeginZoom(float ZoomInitial, float ZoomTarget, float Duration) {
    _Zoom = ZoomInitial;
    _ZoomTarget = ZoomTarget;
    if (Duration > 1e-06f)
        _ZoomSpeed = (ZoomTarget - ZoomInitial) / Duration;
    else
        _Zoom = ZoomTarget;
}

void CameraBlend::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteMatrix(_pBlendToMat ? *_pBlendToMat : _WorldMat);
        pStream->WriteBit(_bProcessUpdates);
        pStream->WriteF32(_ZoomTarget);
        pStream->WriteBit(_bSwapAxes);
    } else if (pass == LSP_LOAD) {
        _WorldMat = pStream->ReadMatrix();
        _bProcessUpdates = pStream->ReadBit();
        _ZoomTarget = pStream->ReadF32();
        _bSwapAxes = pStream->ReadBit();
        _Zoom = _ZoomTarget;
    }
}

// A bone's axes to a camera's: it looks against the bone's right
void CameraBlend::SwapAxes(const ZeroMatrix &in, bool bSwapAxes, ZeroMatrix &out) {
    if (!bSwapAxes) {
        out = in;
        return;
    }
    out.front___ = ZeroVector4(-ZeroVector3(in.right___), 0.0f);
    out.up___ = ZeroVector4(in.up___, 0.0f);
    out.right___ = ZeroVector4(in.front___, 0.0f);
    out.posit___ = ZeroVector4(in.posit___, 1.0f);
}

void CameraBlend::Clear() {
    _BlendFactorVel = 0.0f;
    _BlendFactorFinal = 0.0f;
    _BlendFactor = 0.0f;
    _pBlendToMat = nullptr;
    _ZoomTarget = 1.0f;
    _ZoomSpeed = 1.0f;
    _bSwapAxes = false;
}

CameraBlend::~CameraBlend() {}

void CameraBlend::EndBlend() {
    _pBlendToMat = nullptr;
}

CameraBlend::CameraBlend() {
    Clear();
}

}  // namespace fswth
