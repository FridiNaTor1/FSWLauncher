#pragma once
#include "fswth/fwd.h"
#include "fswth/camera/Camera.h"

namespace fswth {

class CameraWindow : public Camera {
public:
    CameraWindow(const CameraWindow &) = default;
    CameraWindow();
    virtual ~CameraWindow();
    virtual void Update(float dt) override;
    void Activate(const ZeroMatrix &OrientationMat);
    void Deactivate();
    virtual void CutTo(float Pan) override;
    void HandleAxes(float x, float y, float dt);
    CSoldier *GetSoldier() const;
    bool AttachToSoldier();
    void UpdatePos();
    ZeroMatrix Place(float Pan, float Tilt) const;
    virtual void Clear() override;
    CameraWindow &operator=(const CameraWindow &) = default;

    CSoldier *_pSoldier;
    ZeroObject *_pAttachmentNode;
    float _Pan;
    float _PanTarget;
    float _Tilt;
    float _TiltTarget;
};

}  // namespace fswth
