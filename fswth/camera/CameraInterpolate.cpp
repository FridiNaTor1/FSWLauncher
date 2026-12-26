#include "fswth/camera/CameraInterpolate.h"

#include "fswth/camera/CameraFlyby.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/camera/CameraMisc.h"

namespace fswth {

void CameraInterpolate::Update(float dt) {
    if (!_bProcessUpdates || !_pCamera0 || !_pCamera1)
        return;
    _BlendRatio += _BlendSpeed * dt;
    if (_BlendRatio <= 0.0f) {
        _BlendRatio = 0.0f;
        _pCamera0->GetAfterEffectsMatrix(_WorldMat);
        _Zoom = _pCamera0->_Zoom;
    } else if (_BlendRatio < 1.0f) {
        ZeroMatrix m0, m1;
        _pCamera0->GetAfterEffectsMatrix(m0);
        _pCamera1->GetAfterEffectsMatrix(m1);
        CameraMisc::BlendMatrices(m0, m1, _BlendRatio, _WorldMat);
        _Zoom = (_pCamera1->_Zoom - _pCamera0->_Zoom) * _BlendRatio + _pCamera0->_Zoom;
    } else {
        _BlendRatio = 1.0f;
        _pCamera1->GetAfterEffectsMatrix(_WorldMat);
        _Zoom = _pCamera1->_Zoom;
        if (_bAutoTerminate)
            Terminate();
    }
}

void CameraInterpolate::BeginInterpolation(Camera *pCamera0, Camera *pCamera1, float BlendDuration,
        bool bAutoTerminate) {
    if (!pCamera0 || !pCamera1) {
        Clear();
        return;
    }
    // from the picture of an interpolation that is not over: a copy of it stands still
    if (pCamera0 == this) {
        _CameraDummy.CopyBaseClassData(*this);
        pCamera0 = &_CameraDummy;
    }
    Clear();
    _pCamera0 = pCamera0;
    _pCamera1 = pCamera1;
    _bAutoTerminate = bAutoTerminate;
    if (BlendDuration > 1e-06f) {
        _BlendRatio = 0.0f;
        _BlendSpeed = 1.0f / BlendDuration;
        _bProcessUpdates = true;
        _pCamera0->GetAfterEffectsMatrix(_WorldMat);
        _Zoom = _pCamera0->_Zoom;
        return;
    }
    _BlendRatio = 1.0f;
    _BlendSpeed = 0.0f;
    _bProcessUpdates = false;
    _pCamera1->GetAfterEffectsMatrix(_WorldMat);
    _Zoom = _pCamera1->_Zoom;
    if (_bAutoTerminate)
        Terminate();
}

void CameraInterpolate::Terminate() {
    _bProcessUpdates = false;
    if (!_bAutoTerminate)
        return;
    const CameraID id = g_CameraManager->GetCameraID(this);
    if (id == CAMERA_ID_NONE)
        return;
    for (int i = CAMERA_STACK_INDEX_GAMEPLAY; i < CAMERA_STACK_INDEX_COUNT; i++) {
        if (g_CameraManager->_CameraStack[i] == id)
            g_CameraManager->SetCamera(static_cast<CameraStackIndex>(i), CAMERA_ID_NONE);
    }
}

void CameraInterpolate::Clear() {
    ClearBaseClass();
    _bUseAfterEffects = false;
    _pCamera0 = nullptr;
    _pCamera1 = nullptr;
    _BlendRatio = 0.0f;
    _BlendSpeed = 0.0f;
    _bAutoTerminate = false;
}

bool CameraInterpolate::IsInterpolationComplete() const {
    return _BlendRatio >= 1.0f;
}

CameraInterpolate::CameraInterpolate() {
    Clear();
}

CameraInterpolate::~CameraInterpolate() {}

}  // namespace fswth
