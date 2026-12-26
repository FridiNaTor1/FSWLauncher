#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CCamAngControl {
public:
    CCamAngControl(const CCamAngControl &) = default;
    CCamAngControl();
    ~CCamAngControl() = default;
    void Update(float dt);
    void Cut();
    float GetCurrPos();
    CCamAngControl &operator=(const CCamAngControl &) = default;

    float _Target;
    float _Pos;
    float _Vel;
    float _OldTargetPos;
};

class CCameraPhysics {
public:
    CCameraPhysics(const CCameraPhysics &) = default;
    CCameraPhysics();
    ~CCameraPhysics() = default;
    const ZeroVector3 &GetCurrPos();
    const ZeroVector3 &GetCurrVel();
    void SetPos(const ZeroVector3 &);
    void SetVel(const ZeroVector3 &);
    float GetCurrPan();
    float GetPanTarget();
    void Cut();
    void CutTo(const ZeroVector3 &Pos, float Pan, float Tilt);
    void Update(float dt);
    const ZeroMatrix &GetWorldMatrix() const;
    void SetWorldMatrix(const ZeroMatrix &Mat);
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    void UpdatePosition(float dt);
    void UpdatePanAndTilt(float dt);
    void ProcessExclusionZone(ZeroVector3 &);
    void ProcessWallAvoidance(ZeroVector3 &);
    CCameraPhysics &operator=(const CCameraPhysics &) = default;

    ZeroMatrix _Mat;
    bool _bInertia;
    ZeroVector3 _TargetPos;
    ZeroVector3 _LookatPos;
    float _PanOffset;
    float _PanAttenRadius;
    float _TiltOffset;
    float _TiltAttenRadius;
    CCamAngControl _PanController;
    CCamAngControl _TiltController;
    ZeroVector3 _OldTargetPos;
    ZeroVector3 _Vel;
};

}  // namespace fswth
