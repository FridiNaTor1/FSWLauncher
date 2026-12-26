#include "fswth/objects/havok/CPhysicalVehicleWheelCollide.h"

namespace fswth {

CPhysicalVehicleWheelCollideListener::CPhysicalVehicleWheelCollideListener() : m_chassis(nullptr) {}

CPhysicalVehicleWheelCollideListener::~CPhysicalVehicleWheelCollideListener() {}

void CPhysicalVehicleWheelCollideListener::collidableAddedCallback(const hkCollidableAddedEvent &event) {
    if (event.m_collidable == m_chassis)
        event.m_accept = false;
}

void CPhysicalVehicleWheelCollideListener::collidableRemovedCallback(const hkCollidableRemovedEvent &event) {}

CPhysicalVehicleWheelCollide::CPhysicalVehicleWheelCollide() : m_wheelCollisionFilterInfo(0), m_phantom(nullptr) {}

CPhysicalVehicleWheelCollide::~CPhysicalVehicleWheelCollide() {
    if (m_phantom) {
        m_phantom->removePhantomOverlapListener(&m_rejectRayChassisListener);
        m_phantom->removeReference();
    }
}

void CPhysicalVehicleWheelCollide::init(const hkVehicleInstance *vehicle) {
    hkAabb kAabb;
    calcWheelsAABB(vehicle, kAabb);
    m_phantom = new hkAabbPhantom(kAabb, m_wheelCollisionFilterInfo);
    m_rejectRayChassisListener.m_chassis = vehicle->m_chassis->getCollidable();
    m_phantom->addPhantomOverlapListener(&m_rejectRayChassisListener);
}

void CPhysicalVehicleWheelCollide::calcWheelsAABB(const hkVehicleInstance *vehicle, hkAabb &aabbOut) {
    aabbOut = hkAabb();
    for (const hkVehicleInstance::WheelInfo &kWheel : vehicle->m_wheelsInfo) {
        aabbOut.include(kWheel.m_rayEndPointWs);
        aabbOut.include(kWheel.m_hardPointWs);
    }
}

void CPhysicalVehicleWheelCollide::updatePhantom(hkVehicleInstance *vehicle) {
    hkAabb kAabb;
    calcWheelsAABB(vehicle, kAabb);
    m_phantom->setAabb(kAabb);
}

void CPhysicalVehicleWheelCollide::castSingleWheel(const hkVehicleInstance::WheelInfo &wheelInfo,
        hkVehicleInstance *vehicle, hkWorldRayCastOutput &output) {
    hkWorldRayCastInput kInput;
    kInput.m_from = wheelInfo.m_hardPointWs;
    kInput.m_to = wheelInfo.m_rayEndPointWs;
    kInput.m_filterInfo = m_wheelCollisionFilterInfo;
    kInput.m_enableShapeCollectionFilter = true;
    m_phantom->castRay(kInput, output);
    if (output.hasHit())
        output.m_normal = -wheelInfo.m_suspensionDirectionWs;  // the ground is always taken as level for the wheel
}

void CPhysicalVehicleWheelCollide::calcSingleWheelGroundFriction(hkVehicleInstance *vehicle, signed char wheelInfoNum,
        const hkWorldRayCastOutput &worldRayCastOutput, float &frictionOut) const {}

void CPhysicalVehicleWheelCollide::collideWheels(const float deltaTime, hkVehicleInstance *vehicle,
        hkVehicleWheelCollide::CollisionDetectionWheelOutput *cdInfoOut) {
    updatePhantom(vehicle);
    for (int i = 0; i < vehicle->m_data->m_numWheels; i++) {
        const hkVehicleInstance::WheelInfo &kWheel = vehicle->m_wheelsInfo[i];
        hkVehicleWheelCollide::CollisionDetectionWheelOutput &kOut = cdInfoOut[i];
        hkWorldRayCastOutput kHit;
        castSingleWheel(kWheel, vehicle, kHit);
        const float fLength = vehicle->m_suspension->m_wheelParams[i].m_length;
        const float fRadius = vehicle->m_data->m_wheelParams[i].m_radius;
        if (!kHit.hasHit()) {
            kOut.m_contactBody = nullptr;
            kOut.m_currentSuspensionLength = fLength;
            kOut.m_suspensionRelativeVelocity = 0.0f;
            kOut.m_contactPoint.m_position = kWheel.m_rayEndPointWs;
            kOut.m_contactPoint.m_separatingNormal = -kWheel.m_suspensionDirectionWs;
            kOut.m_contactFriction = 0.0f;
            kOut.m_clippedInvContactDotSuspension = 1.0f;
            continue;
        }
        kOut.m_contactPoint.m_separatingNormal = kHit.m_normal;
        kOut.m_contactShapeKey = kHit.m_shapeKey;
        hkRigidBody *pGround = static_cast<hkRigidBody *>(static_cast<hkEntity *>(kHit.m_rootCollidable->m_owner));
        const float fDistance = (fRadius + fLength) * kHit.m_hitFraction;
        kOut.m_currentSuspensionLength = fDistance - fRadius;
        kOut.m_contactBody = pGround;
        kOut.m_contactPoint.m_position = kWheel.m_hardPointWs + kWheel.m_suspensionDirectionWs * fDistance;
        float fFriction = pGround->m_friction;
        calcSingleWheelGroundFriction(vehicle, static_cast<signed char>(i), kHit, fFriction);
        kOut.m_contactFriction = fFriction;

        const hkVector4 &kNormal = kOut.m_contactPoint.m_separatingNormal, &kPoint = kOut.m_contactPoint.m_position;
        const float fAlong = kNormal.dot3(kWheel.m_suspensionDirectionWs);
        const float fSpeed = kNormal.dot3(
                vehicle->m_chassis->getMotion()->getPointVelocity(kPoint) - pGround->getMotion()->getPointVelocity(kPoint));
        const float fClip = vehicle->m_data->m_normalClippingAngle;
        if (fAlong >= 0.0f - fClip) {
            kOut.m_suspensionRelativeVelocity = 0.0f;
            kOut.m_clippedInvContactDotSuspension = 1.0f / fClip;
        } else {
            kOut.m_suspensionRelativeVelocity = fSpeed * (-1.0f / fAlong);
            kOut.m_clippedInvContactDotSuspension = -1.0f / fAlong;
        }
    }
}

}  // namespace fswth
