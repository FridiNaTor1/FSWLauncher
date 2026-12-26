#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/physics/Vehicle.h"

namespace fswth {

class CPhysicalVehicleSteering : public hkVehicleSteering {
public:
    CPhysicalVehicleSteering();
    virtual void calcSteering(const float deltaTime, const hkVehicleInstance *vehicle,
            const hkVehicleDriverInput::FilteredDriverInputOutput &filteredInfoOutput,
            hkVehicleSteering::SteeringAnglesOutput &steeringOutput) override;
    virtual void calcMainSteeringAngle(const float deltaTime, const hkVehicleInstance *vehicle,
            const hkVehicleDriverInput::FilteredDriverInputOutput &filteredInfoOutput,
            hkVehicleSteering::SteeringAnglesOutput &steeringOutput);

    hkBool m_rotating;  // turns on the spot
    float m_maxSteeringAngle;
    float m_maxSpeedFullSteeringAngle;
    std::vector<char> m_doesWheelSteer;
    std::vector<char> m_invertedSteer;
};

}  // namespace fswth
