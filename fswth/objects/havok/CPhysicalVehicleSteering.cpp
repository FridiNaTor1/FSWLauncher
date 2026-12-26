#include "fswth/objects/havok/CPhysicalVehicleSteering.h"

#include <cmath>

namespace fswth {

CPhysicalVehicleSteering::CPhysicalVehicleSteering()
    : m_rotating(false), m_maxSteeringAngle(0.0f), m_maxSpeedFullSteeringAngle(0.0f) {}

void CPhysicalVehicleSteering::calcSteering(const float deltaTime, const hkVehicleInstance *vehicle,
        const hkVehicleDriverInput::FilteredDriverInputOutput &filteredInfoOutput,
        hkVehicleSteering::SteeringAnglesOutput &steeringOutput) {
    calcMainSteeringAngle(deltaTime, vehicle, filteredInfoOutput, steeringOutput);
    for (size_t i = 0; i < m_doesWheelSteer.size(); i++) {
        const float fAngle = steeringOutput.m_mainSteeringAngle;
        steeringOutput.m_wheelsSteeringAngle[i] = !m_doesWheelSteer[i] ? 0.0f : m_invertedSteer[i] ? 0.0f - fAngle : fAngle;
    }
}

void CPhysicalVehicleSteering::calcMainSteeringAngle(const float deltaTime, const hkVehicleInstance *vehicle,
        const hkVehicleDriverInput::FilteredDriverInputOutput &filteredInfoOutput,
        hkVehicleSteering::SteeringAnglesOutput &steeringOutput) {
    float &fAngle = steeringOutput.m_mainSteeringAngle;
    fAngle = filteredInfoOutput.m_steeringWheelInput * m_maxSteeringAngle;
    const hkRigidBody *pChassis = vehicle->m_chassis;
    const hkVector4 kForward = pChassis->getTransform().m_rotation * vehicle->m_data->m_chassisOrientation.m_col1;
    const float fSpeed = pChassis->getLinearVelocity().dot3(kForward);
    if (fSpeed > m_maxSpeedFullSteeringAngle) {
        const float fLess = m_maxSpeedFullSteeringAngle / fSpeed;
        fAngle = fAngle * fLess * fLess;
    }
    if (m_rotating)
        fAngle = std::fabs(fAngle) <= 0.1f ? 0.0f : fAngle > 0.1f ? 1.5707964f : -1.5707964f;
}

}  // namespace fswth
