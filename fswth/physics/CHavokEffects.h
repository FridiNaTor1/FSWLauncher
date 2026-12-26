#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/physics/World.h"

namespace fswth {

namespace CHavokEffects {

void EnableWater(float fLevel);
void DisableWater();
void Cleanup();

}  // namespace CHavokEffects

class CWaterListener : public hkWorldPostSimulationListener {
public:
    virtual void postSimulationCallback(hkWorld *pWorld, const hkStepInfo &kStepInfo);
    void ApplyWaterForce(const float fDelta, const float fWaterLevel, hkRigidBody *pBody,
            const hkVector4 &kPosition, const float fRadius, const float fForceScale);
};

}  // namespace fswth
