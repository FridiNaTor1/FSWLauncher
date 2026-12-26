#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CEffects.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

struct TumbleWeed {
    ZeroVector3 _kPos;
    ZeroVector3 _kVel;
    float _fAngle;
    float _fAlpha;
    float _fRadius;
    float _fShadow;
    bool _bShadow;
    int _Frames;
};

class CTumbleWeedEmitter : public CEffect {
public:
    CTumbleWeedEmitter(const CTumbleWeedEmitter &) = default;
    CTumbleWeedEmitter(WLDEmitter &Desc);
    CTumbleWeedEmitter();
    virtual ~CTumbleWeedEmitter();
    virtual bool Update(float dt) override;
    virtual void Render(ZeroCamera *pCam) override;
    static void SetAmbientWindDir(float);
    void UpdateWind(float dt);
    ZeroVector3 GetWind(ZeroVector3);
    static void AddEmitter(CTumbleWeedEmitter *pEmitter);
    static void RemoveEmitter(CTumbleWeedEmitter *pEmitter);
    CTumbleWeedEmitter &operator=(const CTumbleWeedEmitter &) = default;

    ZeroVector3 _kExtents;
    ZeroMatrix _kMatrix;
    float _fTime;
    float _fDelay;
    int _nMax;
    ZeroList<TumbleWeed *> _TumbleWeedList;
    ZeroVector3 _kVelocity;
    float _fMaxSpeed;
    static int s_nEmitters;
    static ZeroMaterial *s_pMaterial;
    static float s_AmbientWindAngle;
};

}  // namespace fswth
