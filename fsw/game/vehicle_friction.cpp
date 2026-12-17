#include "game/vehicle_friction.h"

#include "scene/det_math.h"

#include <cmath>

namespace fsw::game::vehiclekit {

using scene::Cross;
using scene::Dot;
using scene::Vec3;

Mat3 Mat3::Rotated(const scene::Mat4& rotation, const Vec3& d) {
    // column j of R diag(d) R^T = sum_i axis_i x d_i x axis_i[j]
    const Vec3 a[3] = {rotation.Row(0), rotation.Row(1), rotation.Row(2)};
    const float s[3] = {d.x, d.y, d.z};
    Mat3 out;
    for (int j = 0; j < 3; ++j) {
        Vec3 column;
        for (int i = 0; i < 3; ++i) {
            const float k = s[i] * (j == 0 ? a[i].x : j == 1 ? a[i].y : a[i].z);
            column = column + a[i] * k;
        }
        out.c[j] = column;
    }
    return out;
}

// hkVehicleFrictionDescriptionInitValues 0x3c1c10
void InitValues(const FrictionCinfo& in, FrictionDescription& out) {
    out = {};
    out.chassisMassInv = in.chassisMassInv;
    const float front = Dot(in.wheelPosition[0], in.forward), rear = Dot(in.wheelPosition[1], in.forward);
    out.wheelDistance = std::fabs(front - rear);
    const float inverseDistance = 1 / out.wheelDistance;
    out.axle[0].wheelDownForceFactor = 1 - in.frictionEqualizer;
    out.axle[0].wheelDownForceSumFactor = std::fabs(-rear * inverseDistance) * in.frictionEqualizer;
    out.axle[1].wheelDownForceFactor = 1 - in.frictionEqualizer;
    out.axle[1].wheelDownForceSumFactor = std::fabs(front * inverseDistance) * in.frictionEqualizer;
    float sideMass[2];
    for (int a = 0; a < 2; ++a) {
        auto& axle = out.axle[a];
        axle.wheelRadius = in.wheelRadius[a];
        axle.wheelRadiusInv = 1 / in.wheelRadius[a];
        axle.wheelSurfaceInertia = in.wheelInertia[a] * axle.wheelRadiusInv;
        axle.wheelSurfaceInertiaInv = 1 / axle.wheelSurfaceInertia;
        // the chassis' effective inverse mass for a side impulse at the axle's contact (the wheel position lowered
        // by the radius along the chassis' up axis)
        const Vec3 r = in.wheelPosition[a] - in.massCentre - in.up * in.wheelRadius[a];
        const Vec3 arm = Cross(r, in.side);
        sideMass[a] = in.chassisMassInv + Dot(in.inverseInertia.Apply(arm), arm);
    }
    for (int a = 0; a < 2; ++a) {
        auto& axle = out.axle[a];
        const float ratio = sideMass[a] * axle.wheelSurfaceInertia;
        axle.wheelChassisMassRatio = ratio;
        float x = ratio * 0.0625f;
        axle.xStart = x;
        axle.xStep = scene::det::Pow(1 / x, 0.06666667f);
        for (int i = 0; i < 15; ++i) {
            axle.yTable[i] = 1 - scene::det::Pow(1 - x, 1 / ratio);
            x *= axle.xStep;
        }
        axle.yTable[15] = 1;
    }
}

// hkVehicleFrictionApplyVehicleFriction 0x3c1f30
void ApplyVehicleFriction(float dt, float invDt, const FrictionDescription& description, const AxleParams axles[2],
                          Chassis& chassis, AxleStatus status[2]) {
    struct Work {
        Vec3 forwardArm, sideArm, sideTurn;  // r x forward, r x side, I^-1 (r x side)
        float forwardVelocity = 0, skid = 0, sideVelocity = 0, downForce = 0, invSideMass = 0, sideMass = 0;
        float forwardImpulse = 0, sideImpulse = 0, maxImpulse = 0, maxSideImpulse = 0, invMax = 0, invMaxSide = 0;
        float excess = 0;
    } w[2];
    // the forward impulses of the previous step first
    for (int a = 0; a < 2; ++a) {
        const Vec3 r = axles[a].contactPoint - chassis.massCentre;
        w[a].forwardArm = Cross(r, axles[a].forwardDir);
        const float f = status[a].delayedForwardImpulse;
        if (f != 0) {
            chassis.linear = chassis.linear + axles[a].forwardDir * (f * chassis.inverseMass);
            chassis.angular = chassis.angular + chassis.inverseInertia.Apply(w[a].forwardArm) * f;
        }
    }
    const float total = axles[0].wheelDownForce + axles[1].wheelDownForce;
    w[0].downForce = description.axle[0].wheelDownForceFactor * axles[0].wheelDownForce +
                     description.axle[0].wheelDownForceSumFactor * total;
    w[1].downForce = description.axle[1].wheelDownForceFactor * axles[1].wheelDownForce +
                     description.axle[1].wheelDownForceSumFactor * total;
    status[0].slip = status[1].slip = 0;
    // the two side constraints' mass matrix (its off-diagonal takes |n0|^2: vmul vf3, vf3)
    const Vec3 n0 = axles[0].constraintNormal, n1 = axles[1].constraintNormal;
    w[0].sideArm = Cross(axles[0].contactPoint - chassis.massCentre, n0);
    w[1].sideArm = Cross(axles[1].contactPoint - chassis.massCentre, n1);
    w[0].sideTurn = chassis.inverseInertia.Apply(w[0].sideArm);
    w[1].sideTurn = chassis.inverseInertia.Apply(w[1].sideArm);
    const float k00 = chassis.inverseMass + Dot(w[0].sideTurn, w[0].sideArm);
    const float k11 = chassis.inverseMass + Dot(w[1].sideTurn, w[1].sideArm);
    const float k01 = chassis.inverseMass * Dot(n0, n0) + Dot(w[0].sideTurn, w[1].sideArm);
    w[0].sideMass = k00;
    w[1].sideMass = k11;
    w[0].invSideMass = 1 / k00;
    w[1].invSideMass = 1 / k11;
    float det = k00 * k11 - k01 * k01;
    float inv[4] = {};
    if (0 <= det * det) {
        det = 1 / det;
        inv[0] = k11 * det;
        inv[1] = -k01 * det;
        inv[2] = -k01 * det;
        inv[3] = k00 * det;
    }
    for (int a = 0; a < 2; ++a) {
        const auto& axle = axles[a];
        const auto& d = description.axle[a];
        auto& s = w[a];
        s.forwardVelocity = Dot(axle.forwardDir, chassis.linear) + Dot(s.forwardArm, chassis.angular);
        s.sideVelocity = Dot(axle.constraintNormal, chassis.linear) + Dot(s.sideArm, chassis.angular);
        const float base = std::fabs(s.downForce) * dt;
        float forwardForce = axle.forwardForce;
        if (!axle.wheelFixed) {
            s.skid = status[a].skidVelocity;
        } else {
            // a blocked wheel: the tyre's forward grip takes the forward velocity out, within its friction
            s.skid = -s.forwardVelocity;
            float take = s.forwardVelocity * d.wheelSurfaceInertiaInv / chassis.inverseMass;
            const float limit = base * axle.frictionCoefficient * d.wheelSurfaceInertiaInv;
            if (limit < std::fabs(take)) take = take <= 0 ? -limit : limit;
            s.skid -= take;
            forwardForce = 0;
        }
        float maxImpulse = base * axle.frictionCoefficient;
        if (axle.viscosityFrictionCoefficient != 0) {
            maxImpulse += base * std::sqrt(s.skid * s.skid + s.sideVelocity * s.sideVelocity) *
                          axle.viscosityFrictionCoefficient;
            maxImpulse = maxImpulse > 0 ? maxImpulse : 0;
        }
        s.maxImpulse = s.maxSideImpulse = maxImpulse;
        s.invMax = s.invMaxSide = 1 / (maxImpulse + 1.1920929e-07f);
        s.forwardImpulse = s.skid * d.wheelSurfaceInertia + dt * forwardForce;
    }
    // the side impulses that stop both axles' side velocities together
    w[0].sideImpulse = -(inv[0] * w[0].sideVelocity + inv[1] * w[1].sideVelocity);
    w[1].sideImpulse = -(inv[2] * w[0].sideVelocity + inv[3] * w[1].sideVelocity);
    float outside[2];
    for (int a = 0; a < 2; ++a) {
        const float x = w[a].forwardImpulse * w[a].invMax, y = w[a].sideImpulse * w[a].invMaxSide;
        outside[a] = x * x + y * y - 1;
    }
    if (0 < outside[0] || 0 < outside[1]) {
        // an axle outside its friction circle: the worse one first, each alone, its side impulse then moving the
        // other's side velocity
        const int second = outside[1] < outside[0] ? 1 : 0;
        int a = outside[1] >= outside[0] ? 1 : 0;
        for (int pass = 0; pass < 2; ++pass) {
            auto& s = w[a];
            const auto& d = description.axle[a];
            const float x = s.forwardImpulse * s.invMax;
            float y = -s.sideVelocity * s.invSideMass * s.invMaxSide;
            s.sideImpulse = -s.sideVelocity * s.invSideMass;
            if (y * y + x * x < 1) {
                s.excess = 0;
            } else {
                // the friction curve: step out from the inside until the point leaves the unit circle, then
                // interpolate the crossing
                y = d.xStart * y;
                float fx = d.yTable[0] * x;
                float length = y * y + fx * fx;
                float px = 0, py = 0, plength = 0;
                if (length <= 1) {
                    for (int i = 1; i < 16; ++i) {
                        px = fx;
                        py = y;
                        plength = length;
                        y = py * d.xStep;
                        fx = d.yTable[i] * x;
                        length = y * y + fx * fx;
                        if (1 < length) break;
                    }
                }
                const float out = std::sqrt(length) - 1, in = std::sqrt(plength) - 1;
                const float k = 1 / (out - in);
                const float wi = -in * k, wo = out * k;
                const float forward = (fx * wi + px * wo) * s.maxImpulse;
                const float side = (y * wi + py * wo) * s.maxSideImpulse;
                const float alone = s.sideImpulse;
                s.excess = s.forwardImpulse - forward;
                s.forwardImpulse = forward;
                s.sideImpulse = side;
                const float sideLoss = (alone - side) * s.maxSideImpulse * s.sideMass;
                const float forwardLoss = s.excess * d.wheelSurfaceInertiaInv * s.maxImpulse;
                status[a].slip = std::sqrt((forwardLoss * forwardLoss + sideLoss * sideLoss) *
                                           (1 / (s.forwardVelocity * s.forwardVelocity +
                                                 s.sideVelocity * s.sideVelocity)));
            }
            w[second].sideVelocity += s.sideImpulse * k01;
            a = second;
        }
        status[0].skidVelocity = w[0].excess * description.axle[0].wheelSurfaceInertiaInv;
        status[1].skidVelocity = w[1].excess * description.axle[1].wheelSurfaceInertiaInv;
    } else {
        status[0].skidVelocity = status[1].skidVelocity = 0;
    }
    for (int a = 0; a < 2; ++a) {
        status[a].delayedForwardImpulse = w[a].forwardImpulse;
        status[a].sideForce = w[a].sideImpulse * invDt;
    }
    for (int a = 0; a < 2; ++a) {
        chassis.angular = chassis.angular + w[a].sideTurn * w[a].sideImpulse;
        chassis.linear = chassis.linear + axles[a].constraintNormal * (chassis.inverseMass * w[a].sideImpulse);
    }
}

}  // namespace fsw::game::vehiclekit
