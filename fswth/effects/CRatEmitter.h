#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CEffects.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

struct Rat {
    enum State : int {
        STATE_IDLE, STATE_IDLE_TO_WALK, STATE_WALK, STATE_WALK_TO_IDLE,
    };

    ZeroVector3 _kPos;
    ZeroVector3 _kDir;
    float _fAngle;
    float _fAlpha;
    float _fRadius;
    float _fShadow;
    bool _bShadow;
    int _Frames;
    float _fTime;
    Rat::State _State;
};

class CRatEmitter : public CEffect {
public:
    CRatEmitter(const CRatEmitter &) = default;
    CRatEmitter(WLDEmitter &Desc);
    CRatEmitter();
    virtual ~CRatEmitter();
    virtual bool Update(float dt) override;
    virtual void Render(ZeroCamera *pCam) override;
    static void SetAmbientWindDir(float);
    void UpdateWind(float dt);
    ZeroVector3 GetWind(ZeroVector3);
    static void AddEmitter(CRatEmitter *pEmitter);
    static void RemoveEmitter(CRatEmitter *pEmitter);
    CRatEmitter &operator=(const CRatEmitter &) = default;

    ZeroVector3 _kExtents;
    ZeroMatrix _kMatrix;
    float _fTime;
    float _fDelay;
    int _nMax;
    ZeroList<Rat *> _RatList;
    ZeroVector3 _kVelocity;
    float _fMaxSpeed;
    static int s_nEmitters;
    static ZeroMaterial *s_pMaterial;
    static float s_AmbientWindAngle;
};

}  // namespace fswth
