#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/physics/Vehicle.h"

namespace fswth {

class CPhysicalVehicleSuspension : public hkVehicleSuspension {
public:
    struct WheelSpringSuspensionParameters {
        float m_strength;
        float m_dampingCompression;
        float m_dampingRelaxation;
    };

    CPhysicalVehicleSuspension();
    virtual void calcSuspension(const float deltaTime, const hkVehicleInstance *vehicle,
            const hkVehicleWheelCollide::CollisionDetectionWheelOutput *cdInfo, float *suspensionForceOut) override;

    std::vector<CPhysicalVehicleSuspension::WheelSpringSuspensionParameters> m_wheelSpringParams;
};

}  // namespace fswth
