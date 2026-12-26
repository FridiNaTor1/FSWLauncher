#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CParticlePool {
public:
    CParticlePool(int nParticles);
    ~CParticlePool();
    int GetParticleCount() const;
    int GetMaxParticleCount() const;
    void Setup();
    void Cleanup();
    CParticle *Allocate();
    void Free(CParticle *pParticle);
    void FreeList(CParticle *pFirstParticle, CParticle *pLastParticle, int nParticles);

    int _nParticles;
    const int _nMaxParticles;
    CParticle *_pParticles;
    CParticle *_pFirstFreeParticle;
};

class CParticleEmitter {
public:
    CParticleEmitter(const CParticleEmitter &) = default;
    CParticleEmitter(CParticleDesc *pDesc, bool bPhysical);
    virtual ~CParticleEmitter();
    void Kill();
    void Reset();
    static int GetActiveEmitters();
    float GetLifeTime();
    float GetStopTime() const;
    float GetBirthRateFactor() const;
    void SetBirthRateFactor(float);
    void EnableEnvironmentCollisions(ECMODE);
    void EnableParticleCollisions(float);
    void EnableWinds(float);
    void EnableWindsEx(WIND, float);
    void EnableInheritSpeed(float);
    bool TraceLine(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, ZeroVector3 *pIntersection,
            ZeroVector3 *pNormal);
    bool Update(const ZeroMatrix &kMatrix, const ZeroVector3 &kSpeed, ZeroVector3 *pExtents, float dt, bool bCheat);
    bool NeedsPreRender();
    bool NeedsRender();
    bool NeedsPostRender();
    void Load(CBitStream *pStream);
    void Save(CBitStream *pStream);
    const CParticleDesc *GetDesc() const;
    int GetParticleCount() const;
    CParticle *GetNextParticle(CParticle *);
    CParticleEmitter *AttachNestedEmitter(CParticleEmitter *);
    CParticleEmitter *GetNestedEmitter() const;
    bool UpdateParticleState(CParticle *pParticle, float fDelta);
    CParticleEmitter &operator=(const CParticleEmitter &) = default;

    CParticleDesc *_pDesc;
    CParticleEmitter *_pNestedEmitter;
    ECMODE _eEnvironmentCollisions;
    float _fParticleCollisions;
    WIND _eAffectedByWindType;
    float _fAffectedByWind;
    float _fBirthRateFactor;
    float _fInheritSpeed;
    const bool _bPhysical;
    bool _bDie;
    float _fAge;
    float _fRest;
    float _fStopTime;
    ZeroVector3 _kLastPos;
    CParticle *_pFirstParticle;
    CParticle *_pLastParticle;
    int _nParticles;
    int _nMaxParticles;
    bool _bBuilt;
    int _nSkipRenderings;
    int _nMaxSkipRenderings;
    static int _nEmitters;
};

// Four lines of the PS Vita's cache, and no fifth begun
class alignas(32) CParticle {
public:
    static int GetMaxParticles();
    static int GetActiveParticles();
    static void Cleanup();

    CParticle *_pNext;
    int _lIndex : 31;
    int _bNonInteractive : 1;
    ZeroVector3 _kPosition;
    ZeroVector3 _kVelocity;
    ZeroVector3 _kExternalVelocity;
    ZeroVector3 _kImpulse;
    float _fSize;
    unsigned short _lRotation;
    unsigned short _lState;
    int32_t _lRotationSpeed;
    ZeroColorValue _kColor;
    float _fTimeLeft;
    ZeroVector3 _kStateAcceleration;
    float _fStateSizeDelta;
    ZeroColorValue _kStateColorDelta;
};

}  // namespace fswth
