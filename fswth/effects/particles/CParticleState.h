#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CParticleState {
public:
    enum MovementTransitionType : int {
        MTT_NO_CHANGE, MTT_ACCELERATION, MTT_VELOCITY, MTT_VELOCITY_SCALE,
    };

    float GetMaxLifetime();

    CParticleState::MovementTransitionType _eMTT;
    float _fLifetime;
    float _fLifetimeDelta;
    float _fOOLifetime;
    ZeroColorValue _kColor;
    ZeroColorValue _kColorDelta;
    float _fSize;
    float _fSizeDelta;
    ZeroVector3 _kAcceleration;
    ZeroVector3 _kAccelerationDelta;
    ZeroVector3 _kTargetVelocity;
    ZeroVector3 _kTargetVelocityDelta;
    float _fVelocityScale;
    float _fVelocityScaleDelta;
    CParticleState *_pNextState;
};

}  // namespace fswth
