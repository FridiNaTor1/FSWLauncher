#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CFogOfWar.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroPlane.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVector4.h"

namespace fswth {

class ZeroRenderItemPurge : public ZeroList<ZeroRenderItem> {
public:
    ZeroRenderItemPurge(const ZeroRenderItemPurge &) = default;
    ZeroRenderItemPurge();
    ~ZeroRenderItemPurge();
    void AllocFirst();
    ZeroList<ZeroRenderItem>::Node *AllocNext();
    void Purge();
    ZeroRenderItemPurge &operator=(const ZeroRenderItemPurge &) = default;
};

class ZeroCamera : public ZeroObject {
public:
    virtual const ZeroMatrix &GetViewMatrix() const = 0;
    virtual const ZeroMatrix &GetProjMatrix() const = 0;
    virtual float GetAspectRatio() const;
    const ZeroPlane *GetGuadBandViewVolume() const;
    const ZeroPlane *GetViewVolume() const;
    const ZeroVector4 *GetViewPyramid() const;
    const ZeroVector4 *GetViewFrustum() const;
    const ZeroViewport &GetViewport() const;
    void GetCameraBox(ZeroVector3 &, ZeroVector3 &) const;
    void UpdatePosition(float timeStep);
    void SetZoom(float zoom);
    void SetZoom(float fov, float nearPlane, float farPlane, float zoom);
    // What lies so far (radians) beside the picture counts as in it: the view can still turn until it is shown
    void SetCullMargin(float x, float y);
    virtual void SetViewport(int x0, int y0, int x1, int y1);
    virtual ZeroUnknown *GetDynamicBuffer(const ZeroRenderDescriptor &desc);
    virtual ZeroUnknown *GetStaticBuffer(const ZeroRenderDescriptor &desc);
    virtual ZeroUnknown *CreateVertexBuffer(const ZeroRenderDescriptor &desc);
    virtual void AddToStaticVertexBuffer(const ZeroRenderDescriptor &desc, unsigned int *indexStart,
            unsigned int *vertexStart);
    ZeroCamera(int vpWidth, int vpHeight, float nearPlane, float farPlane, float fov, float zoomFactor);
    ZeroCamera(const ZeroCamera &clone);
    virtual ~ZeroCamera();
    virtual ZeroUnknown *CreateClone() override;
    virtual void PostProcess(ZeroBaseNode *pOriginal) override;
    virtual void SetFrustum();
    static void SetWider(float times);
    virtual void SetBufferPane(const ZeroRect &rect);
    virtual void SetViewMatrix(const ZeroMatrix &) = 0;
    virtual void SetProjMatrix(const ZeroMatrix &) = 0;
    static void PurgeAll();
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    ZeroCamera &operator=(const ZeroCamera &) = default;

    ZeroViewport viewport;
    ZeroPlane viewVolume[6];
    ZeroVector4 viewPyramid[5];
    ZeroVector4 viewFrustum[8];
    ZeroPlane guardBandViewVolume[6];
    ZeroVector3 boxMin;
    ZeroVector3 boxMax;
    float pixelAspect;
    bool supportGuardBandClipping;
    float _CullMarginX = 0.0f, _CullMarginY = 0.0f;
    static const ZeroRttiInfo rtti;
};

}  // namespace fswth
