#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroUnknown.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CParticleWind : public ZeroUnknown {
public:
    static int GetActiveWinds();
    WIND GetType() const;
    virtual void UpdateParticle(CParticle *, float) const = 0;
    CParticleWind(const CParticleWind &) = default;
    CParticleWind();
    virtual ~CParticleWind();
    virtual bool Update(float dt);
    virtual void DebugRender(ZeroCamera *pCamera);
    CParticleWind &operator=(const CParticleWind &) = default;

    WIND _eType;
    static int _nWinds;
};

class CParticleDirectionalWind : public CParticleWind {
public:
    CParticleDirectionalWind(const CParticleDirectionalWind &) = default;
    CParticleDirectionalWind(const ZeroVector3 &);
    const ZeroVector3 &GetDirection() const;
    virtual void UpdateParticle(CParticle *pParticle, float fScale) const override;
    CParticleDirectionalWind &operator=(const CParticleDirectionalWind &) = default;

    ZeroVector3 _kDirection;
};

class CParticleAmbientWind : public CParticleDirectionalWind {
public:
    CParticleAmbientWind(const CParticleAmbientWind &) = default;
    CParticleAmbientWind(float fFocusAngle, float fAngleVariance, float fMinSpeed, float fMaxSpeed,
            float fSpeedVariance, float fGustFrequency);
    virtual ~CParticleAmbientWind();
    static float GetRand();
    static float GetRandPivot();
    static float GetAngleDiff(float fAngle1, float fAngle2);
    virtual bool Update(float dt) override;
    virtual void DebugRender(ZeroCamera *pCamera) override;
    void UpdateSound();
    CParticleAmbientWind &operator=(const CParticleAmbientWind &) = default;

    const float _fMinSpeed;
    const float _fMaxSpeed;
    const float _fFocusAngle;
    const float _fAngleSpeedVariance;
    const float _fAccelerationVariance;
    const float _fGustFrequency;
    float _fAge;
    float _fAngle;
    float _fAngleSpeed;
    float _fSpeed;
    float _fAcceleration;
    float _fNextGust;
    bool _bDisableSound;
    CSoundController *_pSoundController;
};

class CParticleHelicopterWind : public CParticleWind {
public:
    CParticleHelicopterWind(const CParticleHelicopterWind &) = default;
    CParticleHelicopterWind(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, float fRadius);
    void SetStart(const ZeroVector3 &kStart);
    void SetEnd(const ZeroVector3 &);
    const ZeroVector3 &GetStart() const;
    const ZeroVector3 &GetEnd() const;
    virtual bool Update(float dt) override;
    virtual void UpdateParticle(CParticle *pParticle, float fScale) const override;
    virtual void DebugRender(ZeroCamera *pCamera) override;
    CParticleHelicopterWind &operator=(const CParticleHelicopterWind &) = default;

    ZeroVector3 _kStart;
    ZeroVector3 _kEnd;
    bool _bDirectionDirty;
    ZeroVector3 _kDirection;
    float _fHeight;
    float _fRadius;
    float _fRadiusSq;
};

class CParticleExplosionWind : public CParticleWind {
public:
    CParticleExplosionWind(const CParticleExplosionWind &) = default;
    CParticleExplosionWind(const ZeroVector3 &kPosition, float fRadius, float fLifetime);
    virtual bool Update(float dt) override;
    virtual void UpdateParticle(CParticle *pParticle, float fScale) const override;
    CParticleExplosionWind &operator=(const CParticleExplosionWind &) = default;

    ZeroVector3 _kPosition;
    float _fRadius;
    float _fAgedRadius;
    float _fAgedRadiusSq;
    float _fLifetime;
    float _fAge;
};

class CParticleTunnelWind : public CParticleWind {
public:
    enum MODE : int {
        MODE_SIMPLE, MODE_ATTRACT, MODE_REPELL,
    };

    CParticleTunnelWind(const CParticleTunnelWind &) = default;
    CParticleTunnelWind(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, float fRadius,
            const ZeroVector3 &kDirection, float fTimeVariant, float fLifetime, CParticleTunnelWind::MODE eMode);
    void Restart();
    CParticleTunnelWind::MODE GetMode() const;
    void SetStart(const ZeroVector3 &);
    void SetEnd(const ZeroVector3 &);
    void SetDirection(const ZeroVector3 &);
    const ZeroVector3 &GetStart() const;
    const ZeroVector3 &GetEnd() const;
    const ZeroVector3 &GetDirection() const;
    virtual bool Update(float dt) override;
    virtual void UpdateParticle(CParticle *pParticle, float fScale) const override;
    virtual void DebugRender(ZeroCamera *pCamera) override;
    CParticleTunnelWind &operator=(const CParticleTunnelWind &) = default;

    ZeroVector3 _kStart;
    ZeroVector3 _kEnd;
    float _fRadius;
    float _fAgedRadius;
    float _fAgedRadiusSq;
    ZeroVector3 _kDirection;
    float _fTimeVariant;
    float _fMaxSpeed;
    float _fAge;
    float _fLifetime;
    CParticleTunnelWind::MODE _eMode;
};

}  // namespace fswth
