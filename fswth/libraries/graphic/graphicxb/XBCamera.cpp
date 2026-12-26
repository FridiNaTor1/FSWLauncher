#include "fswth/libraries/graphic/graphicxb/XBCamera.h"

#include "fswth/libraries/graphic/graphicxb/XBVideo.h"

namespace fswth {

ZeroColorValue DX8_MaterialColorHack = ZeroColorValue(1.0f, 1.0f, 1.0f, 1.0f);

// 16:9 or 4:3 by the console's settings in the original
float XBCamera::GetAspectRatio() const {
    return XBVideo::GetVideo()->GetAspectRatio();
}

ZeroUnknown *XBCamera::CreateClone() {
    return new XBCamera(*this);
}

XBCamera::XBCamera(int width, int height, float nearPlane, float farPlane, float fov, float zoom)
    : ZeroCamera(width, height, nearPlane, farPlane, fov, zoom) {
    Init(fov, nearPlane, farPlane, zoom);
}

XBCamera::XBCamera(const XBCamera &clone) : ZeroCamera(clone) {
    Init(clone.viewport.fov, clone.viewport.nearPlane, clone.viewport.farPlane, clone.viewport.zoomFactor);
}

XBCamera::~XBCamera() {}

// The original also makes the planes of the graphics chip's guard band here, which nothing reads
void XBCamera::Init(float Fov, float NearPlane, float FarPlane, float Zoom) {
    ZeroCamera::SetZoom(Fov, NearPlane, FarPlane, Zoom);
    ZeroCamera::UpdatePosition(0.0f);
}

const ZeroMatrix &XBCamera::GetViewMatrix() const {
    return ZeroVideo::GetVideo()->GetViewMatrix();
}

const ZeroMatrix &XBCamera::GetProjMatrix() const {
    return ZeroVideo::GetVideo()->GetProjMatrix();
}

void XBCamera::SetProjMatrix(const ZeroMatrix &projMatrix) {
    ZeroVideo::GetVideo()->SetProjMatrix(projMatrix);
}

void XBCamera::SetViewMatrix(const ZeroMatrix &viewMatrix) {
    ZeroVideo::GetVideo()->SetViewMatrix(viewMatrix);
}

}  // namespace fswth
