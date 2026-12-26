#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CUIMesh {
public:
    enum TFlags : int {
        NO_FLAGS, INVISIBLE,
    };

    CUIMesh(const CUIMesh &) = default;
    CUIMesh(CRC);
    CUIMesh();
    ~CUIMesh();
    virtual void CleanUp();
    virtual void Submit(ZeroCamera *pCam);
    virtual void SetAlpha(float alpha);
    void SetMesh(ZeroObject *);
    void SetColor(ZeroColorValue);
    bool Load(CRC);
    float GetAlpha() const;
    bool IsValid() const;
    void SetFlag(CUIMesh::TFlags, bool);
    void ClearFlag(CUIMesh::TFlags);
    bool IsFlag(CUIMesh::TFlags) const;
    void Wipe();
    CUIMesh &operator=(const CUIMesh &) = default;

    ZeroMatrix _Mat;
    ZeroObject *_pMesh;
    float _Alpha;
    int _Flags;
    ZeroColorValue _Color;
};

class CUIAnimMesh : public CUIMesh {
public:
    CUIAnimMesh(const CUIAnimMesh &) = default;
    CUIAnimMesh(CRC);
    CUIAnimMesh();
    ~CUIAnimMesh();
    virtual void CleanUp() override;
    virtual void SetAlpha(float alpha) override;
    virtual void Update(float dt);
    float GetAlphaTarget() const;
    void SetRotation(ZeroVector3, float);
    const ZeroVector3 &GetRotationAxis() const;
    float GetRotationSpeed() const;
    float GetRotationAngle() const;
    void SetRotationAngle(float);
    void SetOrient(const ZeroQuaternion &);
    const ZeroQuaternion &GetOrient() const;
    static ZeroQuaternion AxisAnglesQuat(ZeroVector3);
    static ZeroQuaternion RollPitchYawQuat(float roll, float pitch, float yaw);
    void SetScale(float);
    float GetScale() const;
    void SetPos(ZeroVector3);
    const ZeroVector3 &GetPos() const;
    const ZeroVector3 &GetVel() const;
    void SetStretch(ZeroVector3);
    void UpdatePosition(float dt);
    void UpdateOrientation(float dt);
    void CorrectParams();
    void WipeAnimMesh();
    CUIAnimMesh &operator=(const CUIAnimMesh &) = default;

    float _AlphaFadeSpeed;
    float _AlphaTarget;
    float _OrientFactor;
    ZeroQuaternion _TargetOrient;
    float _ScaleSpeed;
    float _ScaleTarget;
    float _PosFactor;
    float _MaxAccel;
    float _MaxDecel;
    ZeroVector3 _TargetPos;
    ZeroVector3 _RotationAxis;
    float _RotationSpeed;
    float _Angle;
    ZeroQuaternion _Orient;
    float _Scale;
    ZeroVector3 _Pos;
    ZeroVector3 _Vel;
    ZeroVector3 _Stretch;
};

}  // namespace fswth
