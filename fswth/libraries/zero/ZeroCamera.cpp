#include "fswth/libraries/zero/ZeroCamera.h"

#include <algorithm>
#include <cmath>

#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/libraries/zero/ZeroAABB.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static const float VIEWPORT_EDGE_TOLERANCE = 0.01f;
const ZeroRttiInfo ZeroCamera::rtti("ZeroCamera");
[[maybe_unused]] static ZeroList<ZeroRenderItem>::Iterator purgeIter;

ZeroRenderItemPurge::ZeroRenderItemPurge() {
    AllocFirst();
}

ZeroRenderItemPurge::~ZeroRenderItemPurge() {}

void ZeroRenderItemPurge::AllocFirst() {
    for (int i = 0; i < 500; i++)
        Append();
}

ZeroRenderItemPurge &GetPurgeList() {
    static ZeroRenderItemPurge list;
    return list;
}

void ZeroCamera::PurgeAll() {
    GetPurgeList();
}

static void SetCentre(ZeroViewport &viewport, const ZeroRect &r) {
    viewport.origx = static_cast<float>(r.x1 + 1 + r.x0) * 0.5f;
    viewport.origy = static_cast<float>(r.y1 + 1 + r.y0) * 0.5f;
    viewport.width2 = static_cast<float>(r.x1 - r.x0 + 1) * 0.5f - VIEWPORT_EDGE_TOLERANCE;
    viewport.height2 = static_cast<float>(r.y1 - r.y0 + 1) * 0.5f - VIEWPORT_EDGE_TOLERANCE;
}

ZeroCamera::ZeroCamera(const ZeroCamera &clone)
    : ZeroObject(clone), viewport(clone.viewport), boxMin(clone.boxMin), boxMax(clone.boxMax),
      pixelAspect(clone.pixelAspect), supportGuardBandClipping(false) {}

ZeroCamera::ZeroCamera(int vpWidth, int vpHeight, float nearPlane, float farPlane, float fov, float zoomFactor)
    : ZeroObject("camera"), viewport(), pixelAspect(static_cast<float>(vpWidth) * 0.75f / static_cast<float>(vpHeight)),
      supportGuardBandClipping(false) {
    // The planes, the angle and the zoom only come with SetZoom
    viewport.pane = ZeroRect(0, 0, vpWidth - 1, vpHeight - 1);
    SetCentre(viewport, viewport.pane);
}

ZeroCamera::~ZeroCamera() {}

ZeroUnknown *ZeroCamera::CreateClone() {
    return nullptr;
}

void ZeroCamera::PostProcess(ZeroBaseNode *pOriginal) {
    UpdatePosition(0.0f);
}

void ZeroCamera::SetZoom(float fov, float nearPlane, float farPlane, float zoom) {
    viewport.fov = fov;
    viewport.farPlane = farPlane;
    viewport.nearPlane = nearPlane;
    SetZoom(zoom);
}

void ZeroCamera::SetZoom(float zoom) {
    viewport.zoomFactor = zoom;
    SetViewport(static_cast<int>(viewport.origx - viewport.width2), static_cast<int>(viewport.origy - viewport.height2),
            static_cast<int>(viewport.origx + viewport.width2), static_cast<int>(viewport.origy + viewport.height2));
}

void ZeroCamera::SetViewport(int x0, int y0, int x1, int y1) {
    ZeroRect rect(x0, y0, x1, y1);
    if (viewport.pane.Clip(rect) < 0)
        return;
    SetBufferPane(rect);
    SetCentre(viewport, rect);
    SetFrustum();
}

static float g_fWider = 1.0f;

// The option "field of view": so much more across, whatever the zoom. Only what is seen; the simulation asks for no angle
void ZeroCamera::SetWider(float times) {
    if (g_fWider == times)
        return;
    g_fWider = times;
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    if (pVideo && pVideo->_pCamera)
        pVideo->_pCamera->SetFrustum();
}

void ZeroCamera::SetFrustum() {
    const float half = viewport.fov * 0.5f;
    const float cot = Zero_cos(half) / Zero_sin(half) / (AsOriginal() ? 1.0f : g_fWider);
    // The original's 16:9 picture is as wide as the 4:3 one and less high. A wider display than those it knew keeps the
    // height of 16:9 and shows more at the sides
    const float aspect = GetAspectRatio(), known = std::min(aspect, 16.0f / 9.0f);
    viewport.homScalex = cot * viewport.zoomFactor * (known / aspect);
    viewport.homScaley = known * viewport.zoomFactor * cot;
    const float nearPlane = viewport.nearPlane, farPlane = viewport.farPlane;
    viewport.homScalez0 = farPlane / (farPlane - nearPlane);
    viewport.homScalez1 = 0.0f - viewport.homScalez0 * nearPlane;

    // To the right becomes x, up becomes y; the way along the view becomes z and w
    ZeroMatrix proj = GetNullMatrix();
    proj.front___.z = viewport.homScalez0;
    proj.front___.w = 1.0f;
    proj.up___.y = viewport.homScaley;
    proj.right___.x = viewport.homScalex;
    proj.posit___.z = viewport.homScalez1;
    SetProjMatrix(proj);

    const auto widen = [](float side, float margin) { return margin > 0.0f ? std::tan(std::min(std::atan(side) + margin, 1.5f)) : side; };
    const float sy = widen(1.0f / viewport.homScaley, _CullMarginY), sx = widen(1.0f / viewport.homScalex, _CullMarginX);
    for (int i = 0; i < 2; i++) {
        const float depth = i ? farPlane : nearPlane;
        const float y = sy * depth, z = sx * depth;
        ZeroVector4 *corners = viewFrustum + i * 4;
        corners[0].Set(depth, 0.0f - y, 0.0f - z, 1.0f);
        corners[1].Set(depth, 0.0f - y, z, 1.0f);
        corners[2].Set(depth, y, z, 1.0f);
        corners[3].Set(depth, y, 0.0f - z, 1.0f);
    }
    const ZeroVector3 origin(0.0f, 0.0f, 0.0f);
    viewVolume[0] = ZeroPlane(origin, viewFrustum[4], viewFrustum[7]);
    viewVolume[1] = ZeroPlane(origin, viewFrustum[6], viewFrustum[5]);
    viewVolume[2] = ZeroPlane(origin, viewFrustum[5], viewFrustum[4]);
    viewVolume[3] = ZeroPlane(origin, viewFrustum[7], viewFrustum[6]);
    viewVolume[4] = ZeroPlane(viewFrustum[4], viewFrustum[5], viewFrustum[6]);
    viewVolume[5] = ZeroPlane(viewFrustum[0], viewFrustum[2], viewFrustum[1]);
    for (ZeroPlane &plane : viewVolume)
        plane *= 1.0f / Zero_sqrt(plane.x * plane.x + plane.y * plane.y + plane.z * plane.z);
}

void ZeroCamera::SetCullMargin(float x, float y) {
    if (x == _CullMarginX && y == _CullMarginY)
        return;
    _CullMarginX = x;
    _CullMarginY = y;
    SetFrustum();
}

void ZeroCamera::UpdatePosition(float timeStep) {
    UpdateWorldMatrix(true);
    viewPyramid[0] = _WorldMtx.posit___;
    _WorldMtx.TransformVectors(viewPyramid + 1, sizeof(ZeroVector4), viewFrustum + 4, sizeof(ZeroVector4), 4);
    SetViewMatrix(_WorldMtx.GetInverse());
    GetMinMax(boxMin, boxMax, &viewPyramid[0].x, sizeof(ZeroVector4), 5);
}

const ZeroPlane *ZeroCamera::GetGuadBandViewVolume() const {
    return guardBandViewVolume;  // inlined
}

const ZeroPlane *ZeroCamera::GetViewVolume() const {
    return viewVolume;  // inlined
}

const ZeroVector4 *ZeroCamera::GetViewPyramid() const {
    return viewPyramid;  // inlined
}

const ZeroVector4 *ZeroCamera::GetViewFrustum() const {
    return viewFrustum;  // inlined
}

const ZeroViewport &ZeroCamera::GetViewport() const {
    return viewport;  // inlined
}

void ZeroCamera::GetCameraBox(ZeroVector3 &Min, ZeroVector3 &Max) const {
    Min = boxMin;  // inlined
    Max = boxMax;
}

ZeroUnknown *ZeroCamera::GetDynamicBuffer(const ZeroRenderDescriptor &desc) {
    return nullptr;
}

ZeroUnknown *ZeroCamera::GetStaticBuffer(const ZeroRenderDescriptor &desc) {
    return nullptr;
}

ZeroUnknown *ZeroCamera::CreateVertexBuffer(const ZeroRenderDescriptor &desc) {
    return nullptr;
}

void ZeroCamera::AddToStaticVertexBuffer(const ZeroRenderDescriptor &desc, unsigned int *indexStart,
        unsigned int *vertexStart) {}

void ZeroCamera::SetBufferPane(const ZeroRect &rect) {}

CRC ZeroCamera::GetRttiTypeID() {
    return rtti.GetTypeID();  // inlined
}

ZeroList<ZeroRenderItem>::Node *ZeroRenderItemPurge::AllocNext() {
    UNPORTED_RETURN("ZeroRenderItemPurge::AllocNext", ZeroList<ZeroRenderItem>::Node *);  // inlined
}

void ZeroRenderItemPurge::Purge() {
    UNPORTED("ZeroRenderItemPurge::Purge");  // inlined
}

float ZeroCamera::GetAspectRatio() const {
    return 4.0f / 3.0f;
}

bool ZeroCamera::IsTypeID(CRC idcrc) const {
    return rtti.IsTypeID(idcrc) || ZeroObject::IsTypeID(idcrc);
}

CRC ZeroCamera::GetTypeID() const {
    return rtti.GetTypeID();
}

}  // namespace fswth
