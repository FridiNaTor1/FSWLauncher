#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroMatrix.h"

namespace fswth {

class Camera {
public:
    Camera(const Camera &) = default;
    Camera();
    virtual ~Camera();
    virtual bool Setup();
    virtual void Cleanup();
    virtual void Update(float) = 0;
    const ZeroMatrix &GetWorldMatrix() const;
    void GetAfterEffectsMatrix(ZeroMatrix &Mat) const;
    virtual void SetWorldMatrix(const ZeroMatrix &Mat);
    virtual void CutTo(float Pan);
    void CutToFacing(const ZeroVector3 &Facing, float Offset);
    float GetZoom() const;
    void CopyBaseClassData(const Camera &src);
    void ClearBaseClass();
    virtual void Clear() = 0;
    Camera &operator=(const Camera &) = default;

    ZeroMatrix _WorldMat;
    float _Vibration;
    float _SteadyCamMultiplier;
    float _Zoom;
    bool _bProcessUpdates : 1;
    bool _bZoom : 1;
    bool _bUseAfterEffects : 1;
};

}  // namespace fswth
