#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"

namespace fswth {

class XBCamera : public ZeroCamera {
public:
    XBCamera(const XBCamera &clone);
    XBCamera(int width, int height, float nearPlane, float farPlane, float fov, float zoom);
    virtual ~XBCamera();
    virtual float GetAspectRatio() const override;
    virtual const ZeroMatrix &GetViewMatrix() const override;
    virtual const ZeroMatrix &GetProjMatrix() const override;
    void Init(float Fov, float NearPlane, float FarPlane, float Zoom);
    virtual ZeroUnknown *CreateClone() override;
    virtual void SetProjMatrix(const ZeroMatrix &projMatrix) override;
    virtual void SetViewMatrix(const ZeroMatrix &viewMatrix) override;
    XBCamera &operator=(const XBCamera &) = default;
};

extern ZeroColorValue DX8_MaterialColorHack;

}  // namespace fswth
