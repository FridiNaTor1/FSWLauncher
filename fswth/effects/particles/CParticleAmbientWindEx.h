#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/particles/CParticleWind.h"

namespace fswth {

class CParticleWindPoint {
public:
    CParticleWindPoint();
    CParticleWindPoint(float, float);
    operator ZeroVector3();
    CParticleWindPoint operator+(const CParticleWindPoint &);
    void operator+=(const CParticleWindPoint &);
    CParticleWindPoint operator*(float);
    void operator/=(float);
    void operator*=(float);

    float _fX;
    float _fZ;
};

class CParticleWindCell : public CParticleWindPoint {
public:
    CParticleWindCell(const CParticleWindCell &) = default;
    CParticleWindCell();
    static void ResetAll();
    void Reset();
    static CParticleWindPoint GetWind(float fXPos, float fZPos, int nLevels);
    static void UpdateGrid(float dt);
    void Update(float dt);
    operator CParticleWindPoint() const;
    CParticleWindCell &operator=(const CParticleWindCell &) = default;

    float _fAngle;
    float _fAngleSpeed;
    float _fSpeed;
    float _fAcceleration;
    static const int _nCells;
    static CParticleWindCell _akWindCells[4][4];
};

class CParticleAmbientWindEx : public CParticleWind {
public:
    CParticleAmbientWindEx(const CParticleAmbientWindEx &) = default;
    CParticleAmbientWindEx(float fAngleVariance = {}, float fSpeedVariance = {});
    virtual ~CParticleAmbientWindEx();
    virtual bool Update(float dt) override;
    virtual void UpdateParticle(CParticle *pParticle, float dt);
    virtual void DebugRender(ZeroCamera *pCamera) override;
    void UpdateSound();
    CParticleAmbientWindEx &operator=(const CParticleAmbientWindEx &) = default;

    CSoundController *_pSoundController;
};

}  // namespace fswth
