#pragma once
// A car on rays: engine, gears, springs and the friction of two axles, as one action on the chassis. The game gives
// it its own steering, springs and wheel casts.
#include <memory>
#include <vector>

#include "fswth/libraries/physics/World.h"

namespace fswth {

class hkVehicleData {
public:
    struct WheelComponentParams {
        float m_radius = 0, m_mass = 0, m_width = 0;
        float m_friction = 0, m_viscosityFriction = 0, m_maxFriction = 0;
        float m_forceFeedbackMultiplier = 0, m_maxContactBodyAcceleration = 0;
        signed char m_axle = 0;  // 0 or 1
    };

    struct AxleDescription {
        // Of a sliding wheel: x runs from tableStart to 1 in steps, the table is how much is left to the other direction
        float table[16] = {}, tableStep = 0, tableStart = 0;
        float surfaceInertiaInv = 0;  // of the turning wheels, felt at the ground
        float loadFactor = 1, loadSumFactor = 0;
    };

    // The chassis' mass properties, what of a push on the wheels turns it, and the axles
    void init(const hkVehicleSuspension &suspension, hkRigidBody &chassis);

    hkVector4 m_gravity;
    signed char m_numWheels = 0;
    hkRotation m_chassisOrientation;  // columns: up, forward, right
    float m_torqueRollFactor = 0, m_torquePitchFactor = 0, m_torqueYawFactor = 1, m_extraTorqueFactor = 0;
    float m_maxVelocityForPositionalFriction = 10;
    float m_chassisUnitInertiaYaw = 1, m_chassisUnitInertiaRoll = 1, m_chassisUnitInertiaPitch = 1;
    float m_frictionEqualizer = 0, m_normalClippingAngle = 0.1f;
    std::vector<WheelComponentParams> m_wheelParams;
    hkVector4 m_chassisFrictionInertiaInvDiag;
    AxleDescription m_axleDescriptions[2];
};

class hkVehicleDriverInputAnalogStatus {
public:
    float m_positionX = 0, m_positionY = 0;  // right, back: -1 .. 1
    bool m_handbrakeButtonPressed = false, m_reverseButtonPressed = false;
};

class hkVehicleDriverInput {
public:
    struct FilteredDriverInputOutput {
        float m_acceleratorPedalInput = 0, m_brakePedalInput = 0, m_steeringWheelInput = 0;
        bool m_handbrakeOn = false, m_tryingToReverse = false;
    };
};

class hkVehicleDefaultAnalogDriverInput : public hkVehicleDriverInput {
public:
    void calcDriverInput(const hkVehicleInstance &vehicle, const hkVehicleDriverInputAnalogStatus &status,
            FilteredDriverInputOutput &out) const;

    float m_slopeChangePointX = 0, m_initialSlope = 0, m_deadZone = 0;
    bool m_autoReverse = false;
};

class hkVehicleDefaultTransmission {
public:
    struct TransmissionOutput {
        float m_transmissionRPM = 0, m_mainTransmittedTorque = 0;
        std::vector<float> m_wheelsTransmittedTorque;
        bool m_isReversing = false, m_delayed = false;
        signed char m_currentGear = 0;
        float m_clutchDelayCountdown = 0;
    };
    static float calculatePrimaryTransmissionRatio(float vehicleTopSpeed, float wheelRadius, float maxEngineRpm);
    void calcTransmission(float dt, const hkVehicleInstance &vehicle, TransmissionOutput &out) const;

    float m_downshiftRPM = 0, m_upshiftRPM = 0, m_primaryTransmissionRatio = 0, m_clutchDelayTime = 0, m_reverseGearRatio = 0;
    std::vector<float> m_gearsRatio, m_wheelsTorqueRatio;
};

class hkVehicleDefaultEngine {
public:
    void calcEngineInfo(float accelerator, float transmissionRPM, float &torque, float &rpm) const;

    float m_minRPM = 1000, m_optRPM = 4000, m_maxRPM = 6000, m_maxTorque = 800;
    float m_torqueFactorAtMinRPM = 1, m_torqueFactorAtMaxRPM = 1;
    float m_resistanceFactorAtMinRPM = 0, m_resistanceFactorAtOptRPM = 0, m_resistanceFactorAtMaxRPM = 0;
    float m_clutchSlipRPM = 2000;
};

class hkVehicleDefaultBrake {
public:
    struct WheelBrakingProperties {
        float m_maxBreakingTorque = 0, m_minPedalInputToBlock = 0;
        bool m_isConnectedToHandbrake = false;
    };
    void calcBreakingInfo(float dt, const hkVehicleInstance &vehicle, const hkVehicleDriverInput::FilteredDriverInputOutput &input,
            std::vector<float> &torque, std::vector<char> &isFixed, float &timeSinceMaxPedalInput) const;

    std::vector<WheelBrakingProperties> m_wheelBrakingProperties;
    float m_wheelsMinTimeToBlock = 1000;
};

class hkVehicleDefaultAerodynamics {
public:
    hkVector4 calcForce(const hkVehicleInstance &vehicle) const;

    float m_airDensity = 0, m_frontalArea = 0, m_dragCoefficient = 0, m_liftCoefficient = 0;
    hkVector4 m_extraGravityws;
};

class hkVehicleDefaultVelocityDamper {
public:
    void applyVelocityDamping(float dt, hkRigidBody &chassis) const;

    float m_normalSpinDamping = 0, m_collisionSpinDamping = 0, m_collisionThreshold = 1;
};

class hkVehicleSteering {
public:
    struct SteeringAnglesOutput {
        float m_mainSteeringAngle = 0;
        std::vector<float> m_wheelsSteeringAngle;
    };
    virtual ~hkVehicleSteering() {}
    virtual void calcSteering(const float deltaTime, const hkVehicleInstance *vehicle,
            const hkVehicleDriverInput::FilteredDriverInputOutput &filteredInfoOutput, SteeringAnglesOutput &steeringOutput) = 0;
};

class hkVehicleWheelCollide {
public:
    struct CollisionDetectionWheelOutput {
        hkContactPoint m_contactPoint;
        float m_contactFriction = 0;
        hkRigidBody *m_contactBody = nullptr;
        unsigned int m_contactShapeKey = HK_INVALID_SHAPE_KEY;
        float m_currentSuspensionLength = 0, m_suspensionRelativeVelocity = 0, m_clippedInvContactDotSuspension = 1;
    };
    virtual ~hkVehicleWheelCollide() {}
    virtual void init(const hkVehicleInstance *vehicle) = 0;
    virtual void collideWheels(const float deltaTime, hkVehicleInstance *vehicle, CollisionDetectionWheelOutput *cdInfoOut) = 0;
};

class hkVehicleSuspension {
public:
    struct SuspensionWheelParameters {
        hkVector4 m_hardpointCs, m_directionCs;
        float m_length = 0;
    };
    virtual ~hkVehicleSuspension() {}
    virtual void calcSuspension(const float deltaTime, const hkVehicleInstance *vehicle,
            const hkVehicleWheelCollide::CollisionDetectionWheelOutput *cdInfo, float *suspensionForceOut) = 0;

    std::vector<SuspensionWheelParameters> m_wheelParams;
};

class hkVehicleInstance : public hkUnaryAction {
public:
    struct WheelInfo {
        hkContactPoint m_contactPoint{{}, {0, 1, 0, 1}};
        float m_contactFriction = 0;
        hkRigidBody *m_contactBody = nullptr;
        unsigned int m_contactShapeKey = HK_INVALID_SHAPE_KEY;
        hkVector4 m_hardPointWs, m_rayEndPointWs;
        float m_currentSuspensionLength = 0;
        hkVector4 m_suspensionDirectionWs, m_spinAxisCs, m_spinAxisWs;
        hkQuaternion m_steeringOrientationCs;
        float m_spinVelocity = 0, m_spinAngle = 0;
        float m_skidEnergyDensity = 0, m_sideForce = 0, m_forwardSlipVelocity = 0, m_sideSlipVelocity = 0;
    };

    explicit hkVehicleInstance(hkRigidBody *pChassis);
    void init();  // when every part is there
    void applyAction(const hkStepInfo &stepInfo) override;
    void resetForwardSlip();  // the wheels turn as the car moves

    std::unique_ptr<hkVehicleData> m_data;
    std::unique_ptr<hkVehicleDefaultAnalogDriverInput> m_driverInput;
    std::unique_ptr<hkVehicleSteering> m_steering;
    std::unique_ptr<hkVehicleDefaultEngine> m_engine;
    std::unique_ptr<hkVehicleDefaultTransmission> m_transmission;
    std::unique_ptr<hkVehicleDefaultBrake> m_brake;
    std::unique_ptr<hkVehicleSuspension> m_suspension;
    std::unique_ptr<hkVehicleDefaultAerodynamics> m_aerodynamics;
    std::unique_ptr<hkVehicleWheelCollide> m_wheelCollide;
    std::unique_ptr<hkVehicleDefaultVelocityDamper> m_velocityDamper;
    std::unique_ptr<hkVehicleDriverInputAnalogStatus> m_deviceStatus;
    hkRigidBody *m_chassis;
    std::vector<WheelInfo> m_wheelsInfo;
    std::vector<char> m_isFixed;  // blocked by the brake
    float m_wheelsTimeSinceMaxPedalInput = 0;
    bool m_tryingToReverse = false;
    float m_torque = 0, m_rpm = 0, m_mainSteeringAngle = 0;
    std::vector<float> m_wheelsSteeringAngle;
    bool m_isReversing = false, m_delayed = false;
    signed char m_currentGear = 0;
    float m_clutchDelayCountdown = 0;

private:
    using CdInfo = hkVehicleWheelCollide::CollisionDetectionWheelOutput;
    struct AxleStatus {
        float forwardSlip = 0, sideSlip = 0, skidEnergy = 0, sideForce = 0;
        float forwardImpulse = 0;                 // done in the next step
        float sideOffset = 0, forwardOffset = 0;  // how far a slow car has crept, in velocities
    };
    void updateWheels(float dt, CdInfo *cdInfo);
    void applyFriction(float dt, const CdInfo *cdInfo, const float *suspensionForce, const std::vector<float> &driveTorque);

    AxleStatus m_axles[2];
};

}  // namespace fswth
