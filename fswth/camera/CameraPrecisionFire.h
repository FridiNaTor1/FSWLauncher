#pragma once
#include "fswth/fwd.h"
#include "fswth/camera/Camera.h"

namespace fswth {

class CameraPrecisionFire : public Camera {
public:
    CameraPrecisionFire(const CameraPrecisionFire &) = default;
    CameraPrecisionFire();
    virtual ~CameraPrecisionFire();
    virtual void Update(float dt) override;
    void Activate(const ZeroMatrix &OrientationMat, float TargetConeTan);
    void Deactivate();
    void SetAccuracy(float Accuracy);
    bool IsAttachedToVehicle() const;
    bool AttachToCore();
    void UpdatePos();
    virtual void Clear() override;
    CameraPrecisionFire &operator=(const CameraPrecisionFire &) = default;

    CSoldier *_pSoldier;
    CVehicle *_pVehicle;
    ZeroObject *_pAttachmentNode;
    float _TargetConeTan;
    bool _bLeftShoulder : 1;
};

}  // namespace fswth
