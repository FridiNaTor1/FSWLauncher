#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CEffects.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

struct DistantBird {
    ZeroVector3 _kPos;
    ZeroVector3 _kDir;
    float _fSpeed;
    float _fRoll;
    float _fRollVel;
    float _fAlpha;
    float _fSize;
    float _fTime;
    bool _bGlide;
};

class CDistantBirdEmitter : public CEffect {
public:
    CDistantBirdEmitter(const CDistantBirdEmitter &) = default;
    CDistantBirdEmitter(WLDEmitter &Desc);
    CDistantBirdEmitter();
    virtual ~CDistantBirdEmitter();
    virtual bool Update(float dt) override;
    virtual void Render(ZeroCamera *pCam) override;
    static ZeroMaterial *CreateMaterial(CRC);
    void UpdateSpawn();
    static void AddEmitter(CDistantBirdEmitter *pEmitter);
    static void RemoveEmitter(CDistantBirdEmitter *pEmitter);
    CDistantBirdEmitter &operator=(const CDistantBirdEmitter &) = default;

    ZeroVector3 _kExtents;
    ZeroMatrix _kMatrix;
    ZeroMatrix _kSpawnWindow;
    ZeroMaterial *_pMaterialWing;
    ZeroMaterial *_pMaterialBody;
    float _fTime;
    float _fDelay;
    int _nMax;
    ZeroList<DistantBird *> _DistantBirdList;
    float _fScale;
    float _fMaxSpeed;
    static int s_nEmitters;
};

}  // namespace fswth
