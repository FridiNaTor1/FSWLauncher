#pragma once
#include "fswth/fwd.h"
#include "fswth/camera/Camera.h"
#include "fswth/camera/CameraDummy.h"

namespace fswth {

class CameraInterpolate : public Camera {
public:
    CameraInterpolate(const CameraInterpolate &) = default;
    CameraInterpolate();
    virtual ~CameraInterpolate();
    virtual void Update(float dt) override;
    void BeginInterpolation(Camera *pCamera0, Camera *pCamera1, float BlendDuration, bool bAutoTerminate);
    bool IsInterpolationComplete() const;
    void Terminate();
    virtual void Clear() override;
    CameraInterpolate &operator=(const CameraInterpolate &) = default;

    CameraDummy _CameraDummy;
    Camera *_pCamera0;
    Camera *_pCamera1;
    float _BlendRatio;
    float _BlendSpeed;
    bool _bAutoTerminate : 1;
};

}  // namespace fswth
