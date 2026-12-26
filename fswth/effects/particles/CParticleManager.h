#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/particles/CParticleWind.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroTree.h"

namespace fswth {

struct WLDParticleEffect {
    ZeroMatrix matrix;
    CRC name;
    CRC desc;
    int envCol;
    float prtCol;
    float windFactor;
    int windTypes;
    bool physical;
};

class CParticleManager {
public:
    static CParticleManager &Get();
    void Setup(CParticleDesc *pDescriptors, int nDescriptors);
    void Cleanup();
    void Update(float dt);
    void PreRender(ZeroCamera *pCamera);
    void Render();
    int CountPostRender();  // the particles that show the picture behind them
    void PostRender(ZeroCamera *pCamera);
    bool ParseAndCreate(WLDParticleEffect *pDesc);
    CParticleEffect *CreateEffect(CRC, const ZeroMatrix &);
    CParticleEffect *CreateEffect(CRC, const ZeroVector3 &, const ZeroVector3 &);
    CParticleEffect *CreateEffect(CRC, const ZeroVector3 &);
    CParticleEffect *CreateEffect(CRC, ZeroObject *, const ZeroMatrix &);
    CParticleEffect *CreateEffect(CRC, ZeroObject *, const ZeroVector3 &);
    CParticleEffect *CreatePhysicalEffect(CRC, const ZeroVector3 &);
    CParticleAmbientWind *CreateAmbientWind(float fFocusAngle, float fAngleVariance, float fMinSpeed,
            float fMaxSpeed, float fSpeedVariance, float fGustFrequency);
    CParticleDirectionalWind *CreateDirectionalWind(const ZeroVector3 &kDirection);
    CParticleExplosionWind *CreateExplosionWind(const ZeroVector3 &kPosition, float fRadius, float fLifetime);
    CParticleTunnelWind *CreateTunnelWind(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, float fRadius,
            const ZeroVector3 &kDirection, float fTimeVariant, float fLifetime, CParticleTunnelWind::MODE eMode);
    CParticleHelicopterWind *CreateHelicopterWind(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, float fRadius);
    bool TraceLine(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, ZeroVector3 *pIntersection,
            ZeroVector3 *pNormal);
    ZeroVector3 CalcWind(const ZeroVector3 &kPosition, float fSize) const;
    ZeroList<CParticleWind *> &GetWindList();
    bool IsEffectAttached(CParticleEffect *pEffect) const;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CParticleEffect *GetStaticEffect(CRC);
    CParticleManager(const CParticleManager &) = default;
    CParticleManager();
    ~CParticleManager();
    CParticleDesc *FindDescriptor(CRC);
    CParticleManager &operator=(const CParticleManager &) = default;

    unsigned int _iUpdatedEffect;
    ZeroList<CParticleEffect *> _kEffects;
    ZeroList<CParticleEffect *> _kPhysicalEffects;
    ZeroTree<CParticleDesc *,CRC> _kDescriptors;
    ZeroList<CParticleWind *> _kWinds;
    ZeroList<CParticleEffect *> _kStaticEffects;
};

}  // namespace fswth
