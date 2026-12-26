#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/physics/Vehicle.h"

namespace fswth {

class CPhysicalVehicleWheelCollideListener : public hkPhantomOverlapListener {
public:
    CPhysicalVehicleWheelCollideListener(const CPhysicalVehicleWheelCollideListener &) = default;
    CPhysicalVehicleWheelCollideListener();
    virtual ~CPhysicalVehicleWheelCollideListener();
    virtual void collidableAddedCallback(const hkCollidableAddedEvent &event) override;
    virtual void collidableRemovedCallback(const hkCollidableRemovedEvent &event) override;
    CPhysicalVehicleWheelCollideListener &operator=(const CPhysicalVehicleWheelCollideListener &) = default;

    const hkCollidable *m_chassis;
};

class CPhysicalVehicleWheelCollide : public hkVehicleWheelCollide {
public:
    CPhysicalVehicleWheelCollide(const CPhysicalVehicleWheelCollide &) = delete;
    CPhysicalVehicleWheelCollide();
    virtual ~CPhysicalVehicleWheelCollide();
    virtual void init(const hkVehicleInstance *vehicle) override;
    virtual void collideWheels(const float deltaTime, hkVehicleInstance *vehicle,
            hkVehicleWheelCollide::CollisionDetectionWheelOutput *cdInfoOut) override;
    virtual void calcWheelsAABB(const hkVehicleInstance *vehicle, hkAabb &aabbOut);
    virtual void calcSingleWheelGroundFriction(hkVehicleInstance *vehicle, signed char wheelInfoNum,
            const hkWorldRayCastOutput &worldRayCastOutput, float &frictionOut) const;
    virtual void castSingleWheel(const hkVehicleInstance::WheelInfo &wheelInfo, hkVehicleInstance *vehicle,
            hkWorldRayCastOutput &output);
    virtual void updatePhantom(hkVehicleInstance *vehicle);

    unsigned int m_wheelCollisionFilterInfo;
    hkAabbPhantom *m_phantom;
    CPhysicalVehicleWheelCollideListener m_rejectRayChassisListener;
};

}  // namespace fswth
