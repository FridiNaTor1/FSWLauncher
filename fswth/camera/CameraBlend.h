#pragma once
#include "fswth/fwd.h"
#include "fswth/camera/Camera.h"

namespace fswth {

class CameraBlend : public Camera {
public:
    CameraBlend(const CameraBlend &) = default;
    CameraBlend();
    virtual ~CameraBlend();
    virtual void Update(float dt) override;
    virtual void SetWorldMatrix(const ZeroMatrix &Mat) override;
    void BeginBlend(const ZeroMatrix &InitialMat, const ZeroMatrix *pBlendToMat, float BlendFactorVel,
            float BlendFactorFinal, bool bSwapAxes);
    void EndBlend();
    void BeginZoom(float ZoomInitial, float ZoomTarget, float Duration);
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    void SwapAxes(const ZeroMatrix &in, bool bSwapAxes, ZeroMatrix &out);
    virtual void Clear() override;
    CameraBlend &operator=(const CameraBlend &) = default;

    const ZeroMatrix *_pBlendToMat;
    float _BlendFactorVel;
    float _BlendFactorFinal;
    float _BlendFactor;
    float _ZoomTarget;
    float _ZoomSpeed;
    bool _bSwapAxes : 1;
};

}  // namespace fswth
