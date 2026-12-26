#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CEffects.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/libraries/zero/ZeroSphere.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

struct WLDEmitter {
    ZeroMatrix matrix;
    CRC name;
    CRC type;
    ZeroVector3 extents;
    float itemScale;
    char meshes[256];
    int maxItems;
    float spawnDelay;
    ZeroColorValue tweakColor;
    bool hidden;
};

struct CMshParticle {
    ZeroObject *_pMsh;
    ZeroVector3 _Pos;
    ZeroVector3 _Velocity;
    ZeroQuaternion _Rot;
    float _RotVelocity;
    float _fFriction;
    float _fWind;
    float _Alpha;
    float _Timer;
    bool _FadeIn;
    bool _bVisible;
    float _RotAngle;
    float _YAngle;
    ZeroVector3 _Front;
};

class CMshEmitter : public CEffect {
public:
    CMshEmitter(const CMshEmitter &) = default;
    CMshEmitter();
    virtual ~CMshEmitter();
    float GetBirthDelay();
    float SetBirthDelay(float);
    virtual bool Update(float) override = 0;
    virtual void Render(ZeroCamera *pCam) override;
    bool Setup(WLDEmitter &Desc);
    virtual void SetupParticle(CMshParticle &) = 0;
    void UpdateEmitter(float dt);
    bool UpdateParticle(CMshParticle &p, float dt);
    CMshEmitter &operator=(const CMshEmitter &) = default;

    ZeroObject *_pMesh[10];
    int _nMeshes;
    ZeroSphere _BoundingVolume;
    bool _bVisible;
    int _nParticles;
    int _nMaxParticles;
    float _fBirthTimer;
    float _fBirthDelay;
    float _fScale;
    ZeroColorValue _Color;
    CMshParticle *_pParticles;
};

class CPaperEmitter : public CMshEmitter {
public:
    CPaperEmitter(const CPaperEmitter &) = default;
    CPaperEmitter();
    virtual ~CPaperEmitter();
    bool Setup(WLDEmitter &Desc);
    virtual bool Update(float dt) override;
    static ZeroList<CPaperEmitter *> &GetAll();
    virtual void SetupParticle(CMshParticle &Particle, bool bEdgeSpawn);
    virtual void SetupParticle(CMshParticle &Particle) override;
    void UpdateWind(float dt);
    void UpdateParticleGust(CMshParticle &Particle, float dt);
    bool UpdateParticleBoundary(CMshParticle &Particle, float dt);
    CPaperEmitter &operator=(const CPaperEmitter &) = default;

    ZeroVector3 _BottomLeft;
    ZeroVector3 _TopRight;
    float _dx;
    float _dz;
    float _Timer;
    ZeroVector3 _DirWind;
    ZeroVector3 _DeltaWind;
    ZeroVector3 _GustWind;
    ZeroVector3 _GustOrigin;
    float _GustRadius;
    static ZeroList<CPaperEmitter *> s_EmitterList;
};

class CLeafEmitter : public CMshEmitter {
public:
    CLeafEmitter(const CLeafEmitter &) = default;
    CLeafEmitter();
    virtual ~CLeafEmitter();
    bool Setup(WLDEmitter &Desc);
    virtual bool Update(float dt) override;
    static ZeroList<CLeafEmitter *> &GetAll();
    virtual void SetupParticle(CMshParticle &Particle) override;
    CLeafEmitter &operator=(const CLeafEmitter &) = default;

    ZeroVector3 _Origin;
    float _fRadius;
    float _fHeight;
    static ZeroList<CLeafEmitter *> s_EmitterList;
};

extern float g_MshEmitterFadeIn;
extern float g_MshEmitterFadeOut;
extern float g_PaperBoundary;
extern ZeroVector3 g_PaperWind;

}  // namespace fswth
