#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CParticleDesc {
public:
    enum : int {
        COLORTYPE_RGB, COLORTYPE_HSV,
    };

    void SetTexture(CRC);
    void SetMesh(CRC);
    CRC GetNameCRC() const;
    CParticleDesc *GetNestedDesc() const;
    CParticleDesc *GetChainedDesc() const;
    int GetGeometryType();
    CRC GetGeometryCRC() const;
    CParticleRenderer *GetRenderer() const;
    float GetRotation() const;
    void Cleanup();
    CParticleDesc(const CParticleDesc &) = default;
    CParticleDesc() = default;
    CParticleDesc(CLoadData *data);
    CParticleDesc &operator=(const CParticleDesc &) = default;

    CRC _lName;
    float _nParticles;
    float _nParticlesDelta;
    float _fBirthRate;
    float _fBirthRateDelta;
    float _fLifeTime;
    float _fDelay;
    float _fSize;
    float _fSizeDelta;
    float _fRotation;
    float _fRotationDelta;
    float _fRotationSpeed;
    float _fRotationSpeedDelta;
    float _fVelocity;
    float _fVelocityDelta;
    ZeroVector3 _kPosition;
    ZeroVector3 _kPositionDelta;
    ZeroVector3 _kDirection;
    ZeroVector3 _kDirectionDelta;
    int _eType;
    int _lBlendMode;
    int _lColorType;
    ZeroColorValue _kColor;
    ZeroColorValue _kColorDelta;
    float _fNear;
    float _fFar;
    CRC _crcGeometry;
    CParticleRenderer *_pRenderer;
    CParticleDesc *_pChainedDesc;
    CParticleDesc *_pNestedDesc;
    CParticleState *_pFirstState;
};

}  // namespace fswth
