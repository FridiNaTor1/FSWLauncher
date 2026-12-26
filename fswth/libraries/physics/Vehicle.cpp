#include "fswth/libraries/physics/Vehicle.h"

#include <algorithm>
#include <cmath>

namespace fswth {

static constexpr float EPSILON = 1.1920929e-7f;

static float ForwardVelocity(const hkVehicleInstance &vehicle, hkVector4 *pForward = nullptr) {
    const hkMotion &motion = *vehicle.m_chassis->getMotion();
    const hkVector4 forward = motion.m_transform.m_rotation * vehicle.m_data->m_chassisOrientation.m_col1;
    if (pForward)
        *pForward = forward;
    return forward.dot3(motion.m_linearVelocity);
}

// x ^ y from the four basic operations only, so that it is the same everywhere
static float Power(double x, double y) {
    if (x <= 0)
        return 0;
    int exponent;
    double m = std::frexp(x, &exponent);
    if (m < 0.70710678118654752) {
        m *= 2;
        exponent--;
    }
    static constexpr double LN2 = 0.69314718055994531;
    const double t = (m - 1) / (m + 1), t2 = t * t;
    double log = 0;
    for (int i = 27; i > 0; i -= 2)
        log = log * t2 + 1.0 / i;
    const double z = y * (2 * t * log + exponent * LN2);
    const double whole = std::floor(z / LN2 + 0.5), r = z - whole * LN2;
    double sum = 1;
    for (int i = 16; i > 0; i--)
        sum = sum * r / i + 1;
    return static_cast<float>(std::ldexp(sum, static_cast<int>(whole)));
}

void hkVehicleData::init(const hkVehicleSuspension &suspension, hkRigidBody &chassis) {
    const hkRotation &o = m_chassisOrientation;
    const float mass = chassis.getMass();
    const auto Mix = [&](int i, float yaw, float roll, float pitch) {
        return yaw * std::fabs(o.m_col0[i]) + roll * std::fabs(o.m_col1[i]) + pitch * std::fabs(o.m_col2[i]);
    };
    float inertia[3], inverse[3];
    for (int i = 0; i < 3; i++) {
        inertia[i] = mass * Mix(i, m_chassisUnitInertiaYaw, m_chassisUnitInertiaRoll, m_chassisUnitInertiaPitch);
        inverse[i] = Mix(i, m_torqueYawFactor / m_chassisUnitInertiaYaw, m_torqueRollFactor / m_chassisUnitInertiaRoll,
                             m_torquePitchFactor / m_chassisUnitInertiaPitch) / mass;
    }
    chassis.setInertiaLocal(hkMatrix3::diagonal(inertia[0], inertia[1], inertia[2]));
    m_chassisFrictionInertiaInvDiag = {inverse[0], inverse[1], inverse[2], 1 / mass};

    // How a sliding axle shares its friction between rolling and the side: a light wheel gives way forward first
    const hkMotion &motion = *chassis.getMotion();
    const hkRotation &turn = motion.m_transform.m_rotation;
    const auto Absolute = [](const hkVector4 &v) { return hkVector4(std::fabs(v.x), std::fabs(v.y), std::fabs(v.z)); };
    const hkVector4 up = Absolute(o.m_col0), forward = Absolute(o.m_col1), right = Absolute(o.m_col2);
    hkVector4 position[2];
    float radius[2] = {}, inertiaOfAxle[2] = {};
    for (size_t i = 0; i < m_wheelParams.size(); i++) {
        const WheelComponentParams &wheel = m_wheelParams[i];
        const hkVehicleSuspension::SuspensionWheelParameters &spring = suspension.m_wheelParams[i];
        position[wheel.m_axle] = spring.m_hardpointCs + spring.m_directionCs * spring.m_length;
        radius[wheel.m_axle] = wheel.m_radius;
        inertiaOfAxle[wheel.m_axle] += wheel.m_mass * wheel.m_radius;
    }
    const float lever[2] = {position[0].dot3(forward), position[1].dot3(forward)}, base = 1 / std::fabs(lever[0] - lever[1]);
    for (int k = 0; k < 2; k++) {
        AxleDescription &axle = m_axleDescriptions[k];
        const float surfaceInertia = inertiaOfAxle[k] * (1 / radius[k]);
        axle.surfaceInertiaInv = 1 / surfaceInertia;
        axle.loadFactor = 1 - m_frictionEqualizer;
        axle.loadSumFactor = std::fabs(lever[1 - k] * base) * m_frictionEqualizer;
        const hkVector4 arm = (position[k] - motion.m_centerOfMassLocal - up * radius[k]).cross(right), local = turn.transposed(arm);
        const float share = 1 / mass + local.x * local.x * inverse[0] + local.y * local.y * inverse[1] + local.z * local.z * inverse[2];
        const float ratio = share * surfaceInertia;
        float x = axle.tableStart = ratio * 0.0625f;
        axle.tableStep = Power(1 / x, 1 / 15.0f);
        for (int i = 0; i < 15; i++) {
            axle.table[i] = 1 - Power(1 - x, 1 / ratio);
            x *= axle.tableStep;
        }
        axle.table[15] = 1;
    }
}

void hkVehicleDefaultAnalogDriverInput::calcDriverInput(const hkVehicleInstance &vehicle,
        const hkVehicleDriverInputAnalogStatus &status, FilteredDriverInputOutput &out) const {
    // In reverse the pedals change places
    const float pull = vehicle.m_isReversing && m_autoReverse ? -status.m_positionY : status.m_positionY;
    out.m_acceleratorPedalInput = std::max(0.0f, -pull);
    out.m_brakePedalInput = std::max(0.0f, pull);

    const float turn = std::fabs(status.m_positionX);
    if (turn < m_deadZone) {
        out.m_steeringWheelInput = 0;
    } else {
        const float slow = m_slopeChangePointX - m_deadZone, corner = slow * m_initialSlope;
        const float amount = turn < m_slopeChangePointX ? (turn - m_deadZone) * m_initialSlope :
                (turn - m_slopeChangePointX) * ((1 - corner) / (1 - m_deadZone - slow)) + corner;
        out.m_steeringWheelInput = status.m_positionX > 0 ? amount : -amount;
    }
    out.m_handbrakeOn = status.m_handbrakeButtonPressed;
    if (!m_autoReverse) {
        out.m_tryingToReverse = status.m_reverseButtonPressed;
        return;
    }
    const float speed = vehicle.m_chassis->getLinearVelocity().length3();
    const bool pulls = status.m_positionY > 0.1f, slow = speed < 5 / 3.6f;
    if (pulls && speed > EPSILON && ForwardVelocity(vehicle) < EPSILON * speed)
        out.m_tryingToReverse = true;
    else
        out.m_tryingToReverse = vehicle.m_isReversing ? !slow || pulls : slow && pulls;
}

float hkVehicleDefaultTransmission::calculatePrimaryTransmissionRatio(float vehicleTopSpeed, float wheelRadius, float maxEngineRpm) {
    return maxEngineRpm / (vehicleTopSpeed * 1.605f / 3.6f / wheelRadius * 60 * 0.15915494f);
}

void hkVehicleDefaultTransmission::calcTransmission(float dt, const hkVehicleInstance &vehicle, TransmissionOutput &out) const {
    out.m_isReversing = vehicle.m_tryingToReverse && out.m_currentGear <= 0;
    const float ratio = m_primaryTransmissionRatio * (out.m_isReversing ? -m_reverseGearRatio : m_gearsRatio[size_t(out.m_currentGear)]);
    out.m_mainTransmittedTorque = out.m_delayed ? 0 : ratio * vehicle.m_torque;
    float rpm = 0;
    out.m_wheelsTransmittedTorque.clear();
    for (size_t i = 0; i < vehicle.m_wheelsInfo.size(); i++) {
        rpm += vehicle.m_wheelsInfo[i].m_spinVelocity * 9.549296f * m_wheelsTorqueRatio[i];
        out.m_wheelsTransmittedTorque.push_back(m_wheelsTorqueRatio[i] * out.m_mainTransmittedTorque);
    }
    out.m_transmissionRPM = ratio * rpm;

    out.m_clutchDelayCountdown -= dt;
    if (out.m_delayed && out.m_clutchDelayCountdown <= 0)
        out.m_delayed = false;
    if (out.m_isReversing)
        return;
    const auto Shift = [&](int by) {
        out.m_currentGear = static_cast<signed char>(out.m_currentGear + by);
        out.m_clutchDelayCountdown = m_clutchDelayTime;
        out.m_delayed = true;
    };
    if (out.m_transmissionRPM < m_downshiftRPM && out.m_currentGear > 0)
        Shift(-1);
    if (out.m_transmissionRPM > m_upshiftRPM && out.m_currentGear + 1 < static_cast<int>(m_gearsRatio.size()))
        Shift(1);
}

void hkVehicleDefaultEngine::calcEngineInfo(float accelerator, float transmissionRPM, float &torque, float &rpm) const {
    rpm = transmissionRPM;
    if (transmissionRPM < m_minRPM) {
        // The clutch slips
        const float half = m_minRPM * 0.5f, slip = accelerator * m_clutchSlipRPM;
        rpm = m_minRPM + (transmissionRPM < half ? slip : (transmissionRPM - half) * slip / (m_minRPM - half));
    }
    // Parabolas on both sides of the best speed
    const auto Curve = [&](float end, float torqueFactor, float resistanceFactor, float &pull, float &resistance) {
        const float t = (rpm - m_optRPM) / (end - m_optRPM);
        pull = ((torqueFactor - 1) * t * t + 1) * m_maxTorque;
        resistance = ((resistanceFactor - m_resistanceFactorAtOptRPM) * t + m_resistanceFactorAtOptRPM) * m_maxTorque;
    };
    float pull = 0, resistance = 0;
    if (rpm < m_optRPM) {
        Curve(m_minRPM, m_torqueFactorAtMinRPM, m_resistanceFactorAtMinRPM, pull, resistance);
        if (transmissionRPM < m_minRPM)
            resistance = transmissionRPM / m_minRPM;
    } else if (rpm < m_maxRPM) {
        Curve(m_maxRPM, m_torqueFactorAtMaxRPM, m_resistanceFactorAtMaxRPM, pull, resistance);
    } else {
        rpm = m_maxRPM;
        resistance = m_resistanceFactorAtMaxRPM * m_maxTorque;
    }
    torque = pull * accelerator - resistance;
}

void hkVehicleDefaultBrake::calcBreakingInfo(float dt, const hkVehicleInstance &vehicle,
        const hkVehicleDriverInput::FilteredDriverInputOutput &input, std::vector<float> &torque, std::vector<char> &isFixed,
        float &timeSinceMaxPedalInput) const {
    bool blocks = false;
    torque.clear();
    for (size_t i = 0; i < vehicle.m_wheelsInfo.size(); i++) {
        const WheelBrakingProperties &brake = m_wheelBrakingProperties[i];
        const hkVehicleData::WheelComponentParams &wheel = vehicle.m_data->m_wheelParams[i];
        isFixed[i] = brake.m_isConnectedToHandbrake && input.m_handbrakeOn;
        blocks |= input.m_brakePedalInput > brake.m_minPedalInputToBlock;
        // No more than what stops the wheel in this step
        const float stop = -(vehicle.m_wheelsInfo[i].m_spinVelocity * wheel.m_radius * wheel.m_mass / dt) * wheel.m_radius;
        const float most = input.m_brakePedalInput * brake.m_maxBreakingTorque;
        torque.push_back(std::clamp(stop, -most, most));
    }
    if (!blocks) {
        timeSinceMaxPedalInput = 0;
    } else if (timeSinceMaxPedalInput < m_wheelsMinTimeToBlock) {
        timeSinceMaxPedalInput += dt;
    } else {
        for (size_t i = 0; i < isFixed.size(); i++)
            isFixed[i] |= input.m_brakePedalInput > m_wheelBrakingProperties[i].m_minPedalInputToBlock;
    }
}

hkVector4 hkVehicleDefaultAerodynamics::calcForce(const hkVehicleInstance &vehicle) const {
    hkVector4 forward;
    const float speed = ForwardVelocity(vehicle, &forward);
    const hkVector4 up = vehicle.m_chassis->getTransform().m_rotation * vehicle.m_data->m_chassisOrientation.m_col0;
    const float pressure = 0.5f * m_airDensity * m_frontalArea * speed;
    return forward * (-pressure * m_dragCoefficient * std::fabs(speed)) + up * (pressure * m_liftCoefficient * speed) +
            m_extraGravityws * vehicle.m_chassis->getMass();
}

void hkVehicleDefaultVelocityDamper::applyVelocityDamping(float dt, hkRigidBody &chassis) const {
    const hkVector4 spin = chassis.getAngularVelocity();
    const float damping = spin.lengthSquared3() > m_collisionThreshold * m_collisionThreshold ? m_collisionSpinDamping : m_normalSpinDamping;
    chassis.setAngularVelocity(spin * std::max(0.0f, 1 - dt * damping));
}

hkVehicleInstance::hkVehicleInstance(hkRigidBody *pChassis) : hkUnaryAction(pChassis), m_chassis(pChassis) {}

void hkVehicleInstance::init() {
    m_data->init(*m_suspension, *m_chassis);
    const size_t wheels = static_cast<size_t>(m_data->m_numWheels);
    m_wheelsInfo.assign(wheels, WheelInfo());
    m_isFixed.assign(wheels, false);
    m_wheelsSteeringAngle.assign(wheels, 0.0f);
    m_wheelCollide->init(this);
}

void hkVehicleInstance::resetForwardSlip() {
    for (AxleStatus &axle : m_axles)
        axle.forwardSlip = 0;
}

void hkVehicleInstance::updateWheels(float dt, CdInfo *cdInfo) {
    const hkTransform &place = m_chassis->getTransform();
    for (size_t i = 0; i < m_wheelsInfo.size(); i++) {
        WheelInfo &wheel = m_wheelsInfo[i];
        const hkVehicleSuspension::SuspensionWheelParameters &spring = m_suspension->m_wheelParams[i];
        wheel.m_suspensionDirectionWs = place.m_rotation * spring.m_directionCs;
        wheel.m_hardPointWs = place.transform(spring.m_hardpointCs);
        wheel.m_rayEndPointWs = wheel.m_hardPointWs + wheel.m_suspensionDirectionWs * (spring.m_length + m_data->m_wheelParams[i].m_radius);
    }
    m_wheelCollide->collideWheels(dt, this, cdInfo);

    const float speed = ForwardVelocity(*this);
    for (size_t i = 0; i < m_wheelsInfo.size(); i++) {
        WheelInfo &wheel = m_wheelsInfo[i];
        wheel.m_contactPoint = cdInfo[i].m_contactPoint;
        wheel.m_contactFriction = cdInfo[i].m_contactFriction;
        wheel.m_contactBody = cdInfo[i].m_contactBody;
        wheel.m_contactShapeKey = cdInfo[i].m_contactShapeKey;
        wheel.m_currentSuspensionLength = cdInfo[i].m_currentSuspensionLength;
        wheel.m_spinVelocity = m_isFixed[i] ? 0 : (speed + m_axles[m_data->m_wheelParams[i].m_axle].forwardSlip) / m_data->m_wheelParams[i].m_radius;
        wheel.m_spinAngle += wheel.m_spinVelocity * dt;
        const hkVector4 turn = m_suspension->m_wheelParams[i].m_directionCs * (m_wheelsSteeringAngle[i] * 0.5f);
        wheel.m_steeringOrientationCs = hkQuaternion(turn.x, turn.y, turn.z, 1);
        wheel.m_steeringOrientationCs.normalize();
        wheel.m_spinAxisCs = m_data->m_chassisOrientation.m_col2;
        wheel.m_spinAxisWs = place.m_rotation * (hkRotation(wheel.m_steeringOrientationCs) * wheel.m_spinAxisCs);
    }
}

void hkVehicleInstance::applyAction(const hkStepInfo &stepInfo) {
    const float dt = stepInfo.m_deltaTime;
    if (dt <= 0 || m_chassis->isFixed())
        return;
    std::vector<CdInfo> cdInfo(m_wheelsInfo.size());
    updateWheels(dt, cdInfo.data());

    hkVehicleDriverInput::FilteredDriverInputOutput input;
    m_driverInput->calcDriverInput(*this, *m_deviceStatus, input);
    m_tryingToReverse = input.m_tryingToReverse;

    hkVehicleSteering::SteeringAnglesOutput steering{m_mainSteeringAngle, m_wheelsSteeringAngle};
    m_steering->calcSteering(dt, this, input, steering);
    m_mainSteeringAngle = steering.m_mainSteeringAngle;
    m_wheelsSteeringAngle = steering.m_wheelsSteeringAngle;

    hkVehicleDefaultTransmission::TransmissionOutput gears;
    gears.m_isReversing = m_isReversing;
    gears.m_currentGear = m_currentGear;
    gears.m_delayed = m_delayed;
    gears.m_clutchDelayCountdown = m_clutchDelayCountdown;
    m_transmission->calcTransmission(dt, *this, gears);
    m_isReversing = gears.m_isReversing;
    m_currentGear = gears.m_currentGear;
    m_delayed = gears.m_delayed;
    m_clutchDelayCountdown = gears.m_clutchDelayCountdown;

    m_engine->calcEngineInfo(input.m_acceleratorPedalInput, gears.m_transmissionRPM, m_torque, m_rpm);

    std::vector<float> torque;
    m_brake->calcBreakingInfo(dt, *this, input, torque, m_isFixed, m_wheelsTimeSinceMaxPedalInput);
    for (size_t i = 0; i < torque.size(); i++)
        torque[i] += gears.m_wheelsTransmittedTorque[i];

    std::vector<float> suspensionForce(m_wheelsInfo.size());
    m_suspension->calcSuspension(dt, this, cdInfo.data(), suspensionForce.data());

    // Weight and air at once, so that the wheels see them; the world's own share of the weight is taken back
    const hkVector4 weight = m_data->m_gravity * m_chassis->getMass();
    m_chassis->applyForce(dt, -weight);
    m_chassis->applyLinearImpulse((m_aerodynamics->calcForce(*this) + weight) * dt);
    m_velocityDamper->applyVelocityDamping(dt, *m_chassis);
    for (size_t i = 0; i < m_wheelsInfo.size(); i++) {
        const hkVehicleData::WheelComponentParams &wheel = m_data->m_wheelParams[i];
        const hkVector4 impulse = cdInfo[i].m_contactPoint.m_separatingNormal * (suspensionForce[i] * dt);
        if (suspensionForce[i] > 0)
            m_chassis->applyPointImpulse(impulse, m_wheelsInfo[i].m_hardPointWs);
        hkRigidBody *ground = cdInfo[i].m_contactBody;
        if (!ground || ground->isFixedOrKeyframed())
            continue;
        hkVector4 back = -impulse * wheel.m_forceFeedbackMultiplier;
        const float most = ground->getMass() * wheel.m_maxContactBodyAcceleration * dt;
        if (back.lengthSquared3() > most * most) {
            back.normalize3();
            back *= most;
        }
        ground->applyPointImpulse(back, m_wheelsInfo[i].m_hardPointWs);
    }
    applyFriction(dt, cdInfo.data(), suspensionForce.data(), torque);
}

// What an axle does along one direction: the push is on the car, its opposite on the ground
namespace {
struct Body {
    hkVector4 linear, angular;            // now; turns are in the body's own axes
    hkVector4 movedLinear, movedAngular;  // how it went in the last step
    hkVector4 inverse, centre;
    hkRotation rotation;
};
struct Way {
    hkVector4 linear, angular, angularGround;
    float share = 0;

    Way() {}
    Way(const hkVector4 &way, const hkVector4 &at, const Body &car, const Body &ground) : linear(way) {
        angular = car.rotation.transposed((at - car.centre).cross(way));
        angularGround = ground.rotation.transposed(way.cross(at - ground.centre));
        share = couple(*this, car, ground, true) + EPSILON;
    }
    float couple(const Way &other, const Body &car, const Body &ground, bool sameGround) const {
        const auto Turn = [](const hkVector4 &a, const hkVector4 &b, const hkVector4 &inverse) {
            return a.x * b.x * inverse.x + a.y * b.y * inverse.y + a.z * b.z * inverse.z;
        };
        float sum = linear.dot3(other.linear) * car.inverse.w + Turn(angular, other.angular, car.inverse);
        if (sameGround)
            sum += linear.dot3(other.linear) * ground.inverse.w + Turn(angularGround, other.angularGround, ground.inverse);
        return sum;
    }
    float velocity(const Body &car, const Body &ground) const {
        return (car.linear - ground.linear).dot3(linear) + car.angular.dot3(angular) + ground.angular.dot3(angularGround);
    }
    float moved(const Body &car, const Body &ground) const {
        return (car.movedLinear - ground.movedLinear).dot3(linear) + car.movedAngular.dot3(angular) +
                ground.movedAngular.dot3(angularGround);
    }
    void apply(Body &car, Body &ground, float impulse) const {
        const auto Push = [impulse](Body &body, const hkVector4 &way, const hkVector4 &turn, float sign) {
            const hkVector4 &i = body.inverse;
            body.linear += way * (sign * impulse * i.w);
            body.angular += hkVector4(turn.x * i.x, turn.y * i.y, turn.z * i.z) * impulse;
        };
        Push(car, linear, angular, 1);
        Push(ground, linear, angularGround, -1);
    }
};
}  // namespace

// The damping of a step falls due here as well. A car on a recorded path has no mass, so its springs and wheels push nothing; but its
// turn is reckoned in the world's axes and given back as one in the car's own: the original does that, it goes round with every step.
static Body Accumulate(hkMotion &motion, float dt) {
    const bool keyframed = motion.m_type == hkMotion::MOTION_KEYFRAMED;
    if (!keyframed) {
        motion.m_linearVelocity *= std::max(0.0f, 1 - dt * motion.m_linearDamping);
        motion.m_angularVelocity *= std::max(0.0f, 1 - dt * motion.m_angularDamping);
    }
    Body body;
    if (!keyframed)
        body.rotation = motion.m_transform.m_rotation;
    body.centre = motion.m_centerOfMass;
    body.inverse = motion.m_inertiaAndMassInv;
    body.linear = motion.m_linearVelocity;
    body.angular = body.rotation.transposed(motion.m_angularVelocity);
    body.movedLinear = motion.m_movedLinear;
    body.movedAngular = body.rotation.transposed(motion.m_movedAngular);
    return body;
}

// Forward pushes wait for the next step: what an axle wants is found out here, and what it wanted last time is done. To the
// side both axles are solved at once. Over the limit of its friction an axle slides, by the table of its description.
void hkVehicleInstance::applyFriction(float dt, const CdInfo *cdInfo, const float *suspensionForce, const std::vector<float> &driveTorque) {
    struct Axle {
        hkVector4 position, forward, side;
        float friction = 0, viscosity = 0, maxFriction = 0, load = 0, drive = 0;
        bool fixed = false;
        hkRigidBody *ground = nullptr;
        Way ways[2];        // forward, side
        float slip[2], impulse[2], roll = 0, limit = 0, invLimit = 0, freeSlip = 0;
        Body *pGround = nullptr;
    } axles[2];
    const size_t wheels = m_wheelsInfo.size();
    int count[2] = {};
    for (const hkVehicleData::WheelComponentParams &wheel : m_data->m_wheelParams)
        count[wheel.m_axle]++;
    for (size_t i = 0; i < wheels; i++) {
        const hkVehicleData::WheelComponentParams &wheel = m_data->m_wheelParams[i];
        const CdInfo &cd = cdInfo[i];
        Axle &axle = axles[wheel.m_axle];
        const float part = 1 / static_cast<float>(count[wheel.m_axle]);
        const hkVector4 &normal = cd.m_contactPoint.m_separatingNormal, &spin = m_wheelsInfo[i].m_spinAxisWs;
        hkVector4 forward = normal.cross(spin);
        if (forward.lengthSquared3() < EPSILON)
            forward = spin.cross(m_wheelsInfo[i].m_suspensionDirectionWs);
        forward.normalize3();
        axle.position += cd.m_contactPoint.m_position * part;
        axle.forward += forward;
        axle.side += forward.cross(normal);
        axle.friction += cd.m_contactFriction * wheel.m_friction * part;
        axle.viscosity += wheel.m_viscosityFriction * part;
        axle.maxFriction += wheel.m_maxFriction * part;
        axle.load += suspensionForce[i];
        axle.drive += driveTorque[i] / wheel.m_radius;
        axle.fixed |= m_isFixed[i] != 0;
        // The heaviest thing under the axle counts
        if (cd.m_contactBody && (!axle.ground || cd.m_contactBody->getMotion()->m_inertiaAndMassInv.w < axle.ground->getMotion()->m_inertiaAndMassInv.w))
            axle.ground = cd.m_contactBody;
    }

    Body grounds[2];
    const bool sameGround = axles[0].ground && axles[0].ground == axles[1].ground;
    for (int k = 0; k < 2; k++) {
        Axle &axle = axles[k];
        axle.forward.normalize3();
        axle.side.normalize3();
        axle.pGround = &grounds[k];
        if (axle.ground && !axle.ground->isFixedOrKeyframed()) {
            if (k == 1 && sameGround) {
                axle.pGround = &grounds[0];
                continue;
            }
            grounds[k] = Accumulate(*axle.ground->getMotion(), dt);
            // Of the car it counts how far it really went, of the ground only the speed that it has now
            grounds[k].movedLinear = grounds[k].linear;
            grounds[k].movedAngular = grounds[k].angular;
        }
    }
    hkMotion &motion = *m_chassis->getMotion();
    Body car = Accumulate(motion, dt);
    car.inverse = m_data->m_chassisFrictionInertiaInvDiag;
    const hkVector4 &up = m_data->m_chassisOrientation.m_col0;
    car.angular += hkVector4(up.x * car.inverse.x, up.y * car.inverse.y, up.z * car.inverse.z) *
            (m_data->m_extraTorqueFactor * m_mainSteeringAngle * dt);

    const hkVehicleData::AxleDescription *descriptions = m_data->m_axleDescriptions;
    enum { FORWARD, SIDE };
    for (int k = 0; k < 2; k++) {
        Axle &axle = axles[k];
        axle.ways[FORWARD] = Way(axle.forward, axle.position, car, *axle.pGround);
        axle.ways[SIDE] = Way(axle.side, axle.position, car, *axle.pGround);
        axle.roll = axle.ways[FORWARD].share + descriptions[k].surfaceInertiaInv;
        m_axles[k].sideOffset += axle.ways[SIDE].moved(car, *axle.pGround);
        m_axles[k].forwardOffset += axle.ways[FORWARD].moved(car, *axle.pGround);
    }
    const float cross = axles[0].ways[SIDE].couple(axles[1].ways[SIDE], car, *axles[0].pGround, axles[0].pGround == axles[1].pGround);
    const float invDeterminant = 1 / (axles[0].ways[SIDE].share * axles[1].ways[SIDE].share - cross * cross);
    for (int k = 0; k < 2; k++)
        if (m_axles[k].forwardImpulse != 0)
            axles[k].ways[FORWARD].apply(car, *axles[k].pGround, m_axles[k].forwardImpulse);

    const float total = axles[0].load + axles[1].load;
    for (int k = 0; k < 2; k++) {
        Axle &axle = axles[k];
        AxleStatus &status = m_axles[k];
        status.skidEnergy = 0;
        // Part of the load goes where a standing car has it
        const float load = std::fabs(axle.load * descriptions[k].loadFactor + total * descriptions[k].loadSumFactor) * dt;
        const float speed = axle.ways[FORWARD].velocity(car, *axle.pGround);
        axle.freeSlip = speed;
        axle.slip[SIDE] = status.sideOffset * 0.25f + axle.ways[SIDE].velocity(car, *axle.pGround);
        float turned, want;
        if (axle.fixed) {
            // Blocked wheels hold the place too, by what their friction gives
            const float most = axle.friction * axle.roll * load;
            turned = -speed;
            want = -speed - std::clamp((status.forwardOffset * 0.5f + speed) * (axle.roll / axle.ways[SIDE].share) * 0.5f, -most, most);
        } else {
            status.forwardOffset = 0;
            turned = want = status.forwardSlip;
        }
        float friction = axle.friction;
        if (axle.viscosity != 0)
            friction = std::max(0.0f, std::min(friction + axle.viscosity * std::sqrt(axle.slip[SIDE] * axle.slip[SIDE] + turned * turned),
                                              axle.maxFriction));
        axle.limit = friction * load;
        axle.invLimit = 1 / (axle.limit + EPSILON);
        axle.impulse[FORWARD] = want / axle.roll + (axle.fixed ? 0 : axle.drive * dt);
    }
    for (int k = 0; k < 2; k++)
        axles[k].impulse[SIDE] = -(axles[k].slip[SIDE] * axles[1 - k].ways[SIDE].share - axles[1 - k].slip[SIDE] * cross) * invDeterminant;

    float over[2], slid[2] = {};
    for (int k = 0; k < 2; k++) {
        const float forward = axles[k].impulse[FORWARD] * axles[k].invLimit, side = axles[k].impulse[SIDE] * axles[k].invLimit;
        over[k] = forward * forward + side * side;
    }
    if (std::fabs(axles[0].freeSlip) >= m_data->m_maxVelocityForPositionalFriction)
        for (AxleStatus &status : m_axles)
            status.sideOffset = status.forwardOffset = 0;
    if (over[0] > 1 || over[1] > 1) {
        for (int k = 0; k < 2; k++)
            if (over[k] > 1) {
                m_axles[k].sideOffset *= 1 / over[k];
                m_axles[k].forwardOffset *= 1 / over[k];
            }
        const int first = over[0] > over[1] ? 0 : 1, other = 1 - first;
        for (const int k : {first, other}) {
            Axle &axle = axles[k];
            axle.impulse[SIDE] = -axle.slip[SIDE] / axle.ways[SIDE].share;
            const float forward = axle.impulse[FORWARD] * axle.invLimit, side = axle.impulse[SIDE] * axle.invLimit;
            if (forward * forward + side * side >= 1) {
                // Between the two entries of the table where the circle is crossed
                const hkVehicleData::AxleDescription &description = descriptions[k];
                float x = side * description.tableStart, y = forward * description.table[0], now = x * x + y * y;
                float lastX = 0, lastY = 0, last = 0;
                for (int i = 1; !(now > 1) && i < 16; i++) {
                    lastX = x, lastY = y, last = now;
                    x *= description.tableStep;
                    y = forward * description.table[i];
                    now = x * x + y * y;
                }
                const float after = std::sqrt(now) - 1, before = std::sqrt(last) - 1, scale = 1 / (after - before);
                const float a = after * scale, b = -(before * scale);
                const float newSide = (lastX * a + x * b) * axle.limit, newForward = (lastY * a + y * b) * axle.limit;
                const float lostSide = (axle.impulse[SIDE] - newSide) * axle.ways[SIDE].share * axle.limit;
                const float lostForward = (axle.impulse[FORWARD] - newForward) * axle.roll * axle.limit;
                slid[k] = axle.impulse[FORWARD] - newForward;
                axle.impulse[SIDE] = newSide;
                axle.impulse[FORWARD] = newForward;
                m_axles[k].skidEnergy = std::sqrt((lostSide * lostSide + lostForward * lostForward) /
                        (axle.freeSlip * axle.freeSlip + axle.slip[SIDE] * axle.slip[SIDE]));
            }
            axles[other].slip[SIDE] += cross * axle.impulse[SIDE];
        }
        for (int k = 0; k < 2; k++) {
            m_axles[k].sideSlip = axles[k].slip[SIDE];
            m_axles[k].forwardSlip = axles[k].roll * slid[k];
        }
    } else {
        for (AxleStatus &status : m_axles)
            status.sideSlip = status.forwardSlip = 0;
    }
    for (int k = 0; k < 2; k++) {
        m_axles[k].forwardImpulse = axles[k].impulse[FORWARD];
        m_axles[k].sideForce = axles[k].impulse[SIDE] / dt;
        axles[k].ways[SIDE].apply(car, *axles[k].pGround, axles[k].impulse[SIDE]);
    }

    m_chassis->setAngularVelocity(motion.m_transform.m_rotation * car.angular);
    m_chassis->setLinearVelocity(car.linear);
    for (int k = 0; k < 2; k++) {
        hkRigidBody *ground = axles[k].ground;
        if (!ground || ground->isFixedOrKeyframed() || (k == 1 && sameGround))
            continue;
        const float most = dt * 10;
        const auto Toward = [most](const hkVector4 &from, const hkVector4 &to) {
            const hkVector4 d = to - from;
            return from + hkVector4(std::clamp(d.x, -most, most), std::clamp(d.y, -most, most), std::clamp(d.z, -most, most));
        };
        ground->setAngularVelocity(Toward(ground->getAngularVelocity(), grounds[k].rotation * grounds[k].angular));
        ground->setLinearVelocity(Toward(ground->getLinearVelocity(), grounds[k].linear));
    }
    for (size_t i = 0; i < wheels; i++) {
        WheelInfo &wheel = m_wheelsInfo[i];
        const AxleStatus &status = m_axles[m_data->m_wheelParams[i].m_axle];
        wheel.m_skidEnergyDensity = wheel.m_contactBody && wheel.m_contactBody->isFixedOrKeyframed() ? status.skidEnergy : 0;
        wheel.m_sideForce = status.sideForce;
        wheel.m_forwardSlipVelocity = status.forwardSlip;
        wheel.m_sideSlipVelocity = status.sideSlip;
    }
}

}  // namespace fswth
