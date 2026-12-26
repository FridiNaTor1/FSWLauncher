#include "fswth/camera/Camera.h"

#include "fswth/camera/CameraAfterEffects.h"

namespace fswth {

void Camera::GetAfterEffectsMatrix(ZeroMatrix &Mat) const {
    g_CameraAfterEffects->ApplyEffects(this, Mat);
}

// The camera's picture, not its movement: whether it is updated stays
void Camera::CopyBaseClassData(const Camera &src) {
    _WorldMat = src._WorldMat;
    _Vibration = src._Vibration;
    _SteadyCamMultiplier = src._SteadyCamMultiplier;
    _Zoom = src._Zoom;
    _bZoom = src._bZoom;
    _bUseAfterEffects = src._bUseAfterEffects;
}

void Camera::ClearBaseClass() {
    _WorldMat = GetIdentityMatrix();
    _Vibration = 0.0f;
    _SteadyCamMultiplier = 0.0f;
    _Zoom = 1.0f;
    _bProcessUpdates = true;
    _bZoom = false;
    _bUseAfterEffects = true;
}

Camera::Camera() {
    ClearBaseClass();
}

const ZeroMatrix &Camera::GetWorldMatrix() const {
    return _WorldMat;
}

void Camera::CutTo(float Pan) {}

float Camera::GetZoom() const {
    return _Zoom;
}

Camera::~Camera() {}

bool Camera::Setup() {
    ClearBaseClass();
    Clear();
    return true;
}

void Camera::Cleanup() {
    ClearBaseClass();
    Clear();
}

void Camera::SetWorldMatrix(const ZeroMatrix &Mat) {
    _WorldMat = Mat;
}

void Camera::CutToFacing(const ZeroVector3 &Facing, float Offset) {
    CutTo(Zero_atan2(Facing.z, Facing.x) + Offset);
}

}  // namespace fswth
