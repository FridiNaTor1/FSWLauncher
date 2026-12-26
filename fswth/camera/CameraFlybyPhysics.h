#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CameraFlybyAngControl {
public:
    CameraFlybyAngControl(const CameraFlybyAngControl &) = default;
    CameraFlybyAngControl();
    ~CameraFlybyAngControl() = default;
    void Update(float dt);
    void Cut();
    float GetCurrPos();
    CameraFlybyAngControl &operator=(const CameraFlybyAngControl &) = default;

    float _Target;
    float _Pos;
    float _Vel;
    float _OldTargetPos;
};

class CameraFlybyPhysics {
public:
    CameraFlybyPhysics(const CameraFlybyPhysics &) = default;
    CameraFlybyPhysics();
    ~CameraFlybyPhysics() = default;
    const ZeroVector3 &GetCurrPos();
    const ZeroVector3 &GetCurrVel();
    void SetPos(const ZeroVector3 &);
    void SetVel(const ZeroVector3 &);
    float GetCurrPan();
    float GetPanTarget();
    void Cut();
    void CutTo(const ZeroVector3 &Pos, float Pan, float Tilt);
    void Update(float dt, bool bSkipAvoidance);
    const ZeroMatrix &GetWorldMatrix() const;
    void SetWorldMatrix(const ZeroMatrix &Mat);
    void UpdatePosition(float dt, bool bSkipAvoidance);
    void UpdatePanAndTilt(float dt);
    void ProcessExclusionZone(ZeroVector3 &Vel);
    void ProcessWallAvoidance(ZeroVector3 &Vel);
    void LimitVelocity(ZeroVector3 &Vel, const ZeroVector3 &OrigTargetVel);
    CameraFlybyPhysics &operator=(const CameraFlybyPhysics &) = default;

    ZeroMatrix _Mat;
    ZeroVector3 _TargetPos;
    ZeroVector3 _LookatPos;
    CameraFlybyAngControl _PanController;
    CameraFlybyAngControl _TiltController;
    ZeroVector3 _OldTargetPos;
    ZeroVector3 _Vel;
};

}  // namespace fswth
