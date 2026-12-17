#pragma once
// The Havok 2 vehicle kit's coupled axle friction (statically linked in SLES_531.14, after linear/hkVector4.cpp):
//
//   hkVehicleFrictionDescriptionInitValues 0x3c1c10  RaycastVehicle::reinitializeInternal 0x3bcfc0 builds the
//                       description once, at the vehicle's creation (RaycastVehicle +0x3c, 0xd8 bytes)
//   hkVehicleFrictionApplyVehicleFriction 0x3c1f30   RaycastVehicle::doSimulationStep 0x3bde98, every world step of
//                       an active chassis: two axles, each one contact point / side / forward direction (the mean of
//                       its wheels), solved together against the chassis' velocities; the per-axle status
//                       (RaycastVehicle +0x114, 2 x 16 bytes) carries the skid velocity and the forward impulse to
//                       the next step
//
// Pure functions on the values the kit hands over, so they can be checked against the numbers in PAL RAM (MOUT1's
// parked truck: description, status, wheel infos).
#include "scene/scene_math.h"

namespace fsw::game::vehiclekit {

// A symmetric 3x3 matrix as its three columns (rows 0xb..0xd of the solver's chassis accumulator).
struct Mat3 {
    scene::Vec3 c[3];
    scene::Vec3 Apply(const scene::Vec3& v) const { return c[0] * v.x + c[1] * v.y + c[2] * v.z; }
    // R diag(d) R^T for the rotation whose rows are the local axes in world space (the port's matrices):
    // hkMatrix3::setMulInverse of the rotation's columns scaled by d
    static Mat3 Rotated(const scene::Mat4& rotation, const scene::Vec3& d);
};

struct FrictionAxleDescription {      // description +0x10 + 0x64 x axle
    float yTable[16] = {};            // +0x00 the friction circle's forward limits
    float xStep = 0, xStart = 0;      // +0x40, +0x44
    float wheelSurfaceInertia = 0;    // +0x48 sum(radius x wheel mass) / radius
    float wheelSurfaceInertiaInv = 0; // +0x4c
    float wheelChassisMassRatio = 0;  // +0x50 the axle's effective side mass factor x the inertia
    float wheelRadius = 0, wheelRadiusInv = 0;          // +0x54, +0x58
    float wheelDownForceFactor = 0;                     // +0x5c 1 - the friction equalizer
    float wheelDownForceSumFactor = 0;                  // +0x60 the other axle's lever x the equalizer
};

struct FrictionDescription {
    float wheelDistance = 0;   // +0x08
    float chassisMassInv = 0;  // +0x0c
    FrictionAxleDescription axle[2];
};

// reinitializeInternal's construction info (its stack rows 0..10)
struct FrictionCinfo {
    scene::Vec3 wheelPosition[2];   // the axle's last wheel: hardpoint + suspension direction x length (local)
    scene::Vec3 massCentre;         // the body's local centre of mass at that time
    scene::Vec3 side, forward, up;  // hkRaycastVehicleBP's chassis axes (+0x30, +0x10, +0x20 of its data)
    Mat3 inverseInertia;            // world, from the friction inertia (RaycastVehicle +0x150) at creation
    float chassisMassInv = 0;
    float wheelInertia[2] = {};     // sum over the axle's wheels of radius x wheel mass
    float wheelRadius[2] = {};      // the axle's last wheel's radius
    float frictionEqualizer = 0;    // hkRaycastVehicleBP +0x30
};
void InitValues(const FrictionCinfo& cinfo, FrictionDescription& out);

// doSimulationStep's per-axle accumulation of its wheels (stack, 0x50 bytes each)
struct AxleParams {
    scene::Vec3 contactPoint;      // the wheels' mean contact point
    scene::Vec3 constraintNormal;  // side: normalised sum of forward x contact normal
    scene::Vec3 forwardDir;        // normalised sum of contact normal x spin axis
    float frictionCoefficient = 0;          // mean of wheel friction x surface friction
    float viscosityFrictionCoefficient = 0; // mean of the wheels' viscosity friction
    float wheelDownForce = 0;               // sum of the suspension forces
    float forwardForce = 0;                 // sum of (brake + transmission torque) / radius
    bool wheelFixed = false;                // a wheel blocked by the brake / hand brake
};

// The chassis velocity accumulator (rows 0xa..0x10)
struct Chassis {
    scene::Vec3 linear, angular, massCentre;
    float inverseMass = 0;
    Mat3 inverseInertia;
};

struct AxleStatus {               // RaycastVehicle +0x114 + 0x10 x axle
    float skidVelocity = 0;       // the forward impulse the circle cut off, as a velocity (wheel infos +0x9c)
    float slip = 0;               // +0x94
    float sideForce = 0;          // +0x98
    float delayedForwardImpulse = 0;  // applied at the start of the next step
};

void ApplyVehicleFriction(float dt, float invDt, const FrictionDescription& description, const AxleParams axles[2],
                          Chassis& chassis, AxleStatus status[2]);

}  // namespace fsw::game::vehiclekit
