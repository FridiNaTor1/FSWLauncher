#include "fswth/effects/particles/CParticleState.h"

namespace fswth {

float CParticleState::GetMaxLifetime() {
    return _pNextState ? _fLifetime + _pNextState->GetMaxLifetime() : _fLifetime;
}

}  // namespace fswth
