#include "fswth/objects/havok/CPhysicalVehicleSuspension.h"

namespace fswth {

CPhysicalVehicleSuspension::CPhysicalVehicleSuspension() {}

void CPhysicalVehicleSuspension::calcSuspension(const float deltaTime, const hkVehicleInstance *vehicle,
        const hkVehicleWheelCollide::CollisionDetectionWheelOutput *cdInfo, float *suspensionForceOut) {
    const float fMass = vehicle->m_chassis->getMass();
    for (int i = 0; i < vehicle->m_data->m_numWheels; i++) {
        const hkVehicleWheelCollide::CollisionDetectionWheelOutput &kWheel = cdInfo[i];
        if (!kWheel.m_contactBody) {
            suspensionForceOut[i] = 0.0f;
            continue;
        }
        const WheelSpringSuspensionParameters &kSpring = m_wheelSpringParams[i];
        const float fLength = kWheel.m_currentSuspensionLength;
        float fForce = (m_wheelParams[i].m_length - fLength) * kWheel.m_clippedInvContactDotSuspension * kSpring.m_strength;
        if (fLength < 0.0f) {
            // The wheel is pushed past its hard point: five times as stiff, then as hard as it takes
            const float fSoft = vehicle->m_data->m_wheelParams[i].m_radius * 0.2f, fOver = 0.0f - fLength;
            if (fOver >= fSoft)
                fForce += (fOver - fSoft) / deltaTime;
            else
                fForce += kSpring.m_strength * fOver * 5.0f;
        }
        const float fSpeed = kWheel.m_suspensionRelativeVelocity;
        const float fDamping = fSpeed >= 0.0f ? kSpring.m_dampingRelaxation : kSpring.m_dampingCompression;
        suspensionForceOut[i] = (fForce - fDamping * fSpeed) * fMass;
    }
}

}  // namespace fswth
