#include "fswth/libraries/physics/Constraints.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <utility>

#include "fswth/libraries/zero/ZeroMathTypes.h"

namespace fswth {

namespace {
constexpr float kFar = 1.0e6f;

hkTransform Frame(const hkVector4 &pivot, const hkVector4 &first, const hkVector4 &second) {
    hkMatrix3 m;
    m.m_col0 = first;
    m.m_col0.normalize3();
    m.m_col1 = second - m.m_col0 * m.m_col0.dot3(second);
    m.m_col1.normalize3();
    m.m_col2 = m.m_col0.cross(m.m_col1);
    return {m, pivot};
}

// The joints measure their angles roughly: up to 0.005 beside the arc tangent, which moves their limits by as much
float Angle(float y, float x) {
    const float small = std::min(std::fabs(x), std::fabs(y)), big = std::max(std::fabs(x), std::fabs(y));
    const float t = small / (big + FLT_EPSILON), part = t - t * t * 0.121079f - t * t * t * 0.09352282f;
    float angle = std::fabs(y) > std::fabs(x) ? 1.5707964f - part : part;
    if (x < 0)
        angle = 3.1415927f - angle;
    return y < 0 ? -angle : angle;
}

// How far planeA is turned from planeB about the middle of the twist axes
float RelativeAngle(const hkVector4 &twistA, const hkVector4 &twistB, const hkVector4 &planeA, const hkVector4 &planeB,
        hkVector4 &axis) {
    axis = twistA + twistB;
    if (axis.length3() > 1e-16f)
        axis.normalize3();
    else
        axis = twistB;
    const hkVector4 side = axis.cross(planeB);
    return Angle(side.dot3(planeA), side.cross(axis).dot3(planeA));
}

hkVector4 AnyPerpendicular(hkVector4 v) {
    v.normalize3();
    int least = std::fabs(v.x) <= std::fabs(v.y) ? 0 : 1, more = 1 - least, last = 2;
    if (std::fabs(v.z) < std::fabs(v[least]))
        std::swap(least, last);
    hkVector4 p;
    p[more] = v[last];
    p[last] = -v[more];
    p.normalize3();
    return v.cross(p);
}
}  // namespace

// ---- hkRowBuilder

hkRowBuilder::hkRowBuilder(const hkConstraintInstance &c, const hkStepInfo &step, std::vector<hkSolverRow> &rows)
    : ta(c.m_entities[0]->getMotion()->m_transform), tb(c.getTransformB()), dt(step.m_deltaTime), m_constraint(c), m_rows(rows) {}

hkSolverRow &hkRowBuilder::add() {
    hkSolverRow &r = m_rows.emplace_back();
    r.a = m_constraint.m_entities[0];
    r.b = m_constraint.m_entities[1];
    const int i = std::min(m_next++, hkConstraintInstance::kMaxRows - 1);
    r.impulse = &m_constraint.m_impulses[i];
    r.left = &m_constraint.m_left[i];
    return r;
}

void hkRowBuilder::linear(const hkVector4 &pa, const hkVector4 &pb, const hkVector4 &axis) {
    hkSolverRow &r = add();
    r.linear = axis;
    r.angularA = (pa - r.a->getMotion()->m_centerOfMass).cross(axis);
    if (r.b)
        r.angularB = -(pb - r.b->getMotion()->m_centerOfMass).cross(axis);
    r.target = -(pa - pb).dot3(axis) / dt;
}

void hkRowBuilder::linearLimit(const hkVector4 &pa, const hkVector4 &pb, const hkVector4 &axis, float min, float max) {
    const float d = (pa - pb).dot3(axis);
    linear(pa, pb, axis);
    hkSolverRow &r = m_rows.back();
    r.kind = hkSolverRow::LIMIT;
    r.target = (min - d) / dt;
    r.targetMax = (max - d) / dt;
}

void hkRowBuilder::angular(const hkVector4 &axis, float error) {
    hkSolverRow &r = add();
    r.angularA = axis;
    r.angularB = -axis;
    r.target = -error / dt;
}

void hkRowBuilder::angularLimit(const hkVector4 &axis, float angle, float min, float max) {
    angular(axis, 0);
    hkSolverRow &r = m_rows.back();
    r.kind = hkSolverRow::LIMIT;
    r.target = (min - angle) / dt;
    r.targetMax = (max - angle) / dt;
    r.tau = r.share = 0.5f;
}

void hkRowBuilder::friction(const hkVector4 &axis, float maxTorque, int i) {
    angular(axis, -m_constraint.m_left[i]);
    hkSolverRow &r = m_rows.back();
    r.kind = hkSolverRow::FRICTION;
    r.maxImpulse = maxTorque * dt;
}

// A part of the way to the target of the last step and a constant one more, what that step left, and how far the
// target went on since
void hkRowBuilder::motor(const hkVector4 &axis, float angle, float target, const hkPositionConstraintMotor &motor, int i,
        float &lastTarget) {
    const float left = m_constraint.m_left[i], on = target - lastTarget;
    const float way = lastTarget - angle, most = std::fabs(way);
    const float part = way * motor.m_proportionalRecoveryVelocity * dt, rest = way - part,
                constant = motor.m_constantRecoveryVelocity * dt;
    const float step = std::fabs(rest) > constant ? part + std::copysign(constant, rest) : way;
    angular(axis, -left);
    hkSolverRow &r = m_rows.back();
    r.kind = hkSolverRow::MOTOR;
    r.recovery = (std::clamp(step + left, -most, most) - left + on) / dt;
    r.maxImpulse = motor.m_maxForce * dt;
    r.tau = motor.m_tau;
    r.damp = motor.m_damping;
    lastTarget = target;
}

// ---- hkConstraintInstance

hkConstraintInstance::hkConstraintInstance(hkEntity *pA, hkEntity *pB, hkConstraintData *pData)
    : m_data(pData), m_entities{pA, pB} {
    pData->addReference();
    for (hkEntity *p : m_entities)
        if (p)
            p->addReference();
}

hkConstraintInstance::~hkConstraintInstance() {
    m_data->removeReference();
    for (hkEntity *p : m_entities)
        if (p)
            p->removeReference();
}

const hkTransform &hkConstraintInstance::getTransformB() const {
    static const hkTransform s_World;
    return m_entities[1] ? m_entities[1]->getMotion()->m_transform : s_World;
}

// ---- The constraints

namespace {
void Pivot(hkRowBuilder &rows, const hkVector4 &pa, const hkVector4 &pb) {
    rows.linear(pa, pb, {1, 0, 0});
    rows.linear(pa, pb, {0, 1, 0});
    rows.linear(pa, pb, {0, 0, 1});
}
}  // namespace

void hkBallAndSocketConstraintData::setInBodySpace(const hkVector4 &pivotA, const hkVector4 &pivotB) {
    m_pivotA = pivotA;
    m_pivotB = pivotB;
}

void hkBallAndSocketConstraintData::build(hkRowBuilder &rows, const hkConstraintInstance &) const {
    Pivot(rows, rows.ta.transform(m_pivotA), rows.tb.transform(m_pivotB));
}

void hkHingeConstraintData::setInBodySpace(const hkVector4 &pivotA, const hkVector4 &pivotB, const hkVector4 &axisA,
        const hkVector4 &axisB) {
    m_frameA = Frame(pivotA, axisA, AnyPerpendicular(axisA));
    m_frameB = Frame(pivotB, axisB, AnyPerpendicular(axisB));
}

void hkHingeConstraintData::buildAxle(hkRowBuilder &rows, const hkTransform &a, const hkTransform &b) {
    const hkVector4 &axle = b.m_rotation.m_col0;
    rows.angular(-a.m_rotation.m_col2, axle.dot3(a.m_rotation.m_col1));
    rows.angular(a.m_rotation.m_col1, axle.dot3(a.m_rotation.m_col2));
}

void hkHingeConstraintData::build(hkRowBuilder &rows, const hkConstraintInstance &c) const {
    hkTransform a, b;
    a.setMul(rows.ta, m_frameA);
    b.setMul(rows.tb, m_frameB);
    buildAxle(rows, a, b);
    buildAngles(rows, c);
    Pivot(rows, a.m_translation, b.m_translation);
}

void hkLimitedHingeConstraintData::setInBodySpace(const hkVector4 &pivotA, const hkVector4 &pivotB, const hkVector4 &axisA,
        const hkVector4 &axisB, const hkVector4 &perpA, const hkVector4 &perpB) {
    m_frameA = Frame(pivotA, axisA, perpA);
    m_frameB = Frame(pivotB, axisB, perpB);
}

float hkLimitedHingeConstraintData::getAngle(const hkConstraintInstance &c) const {
    const hkVector4 perp = c.getEntityA()->getMotion()->m_transform.m_rotation * m_frameA.m_rotation.m_col1;
    const hkRotation &b = c.getTransformB().m_rotation;
    return Angle(perp.dot3(b * m_frameB.m_rotation.m_col2), perp.dot3(b * m_frameB.m_rotation.m_col1));
}

void hkLimitedHingeConstraintData::buildAngles(hkRowBuilder &rows, const hkConstraintInstance &c) const {
    // Goes on past half a turn
    float angle = getAngle(c);
    if (c.m_lastAngle - angle > 3.1415927f)
        angle += 6.2831855f;
    else if (angle - c.m_lastAngle > 3.1415927f)
        angle -= 6.2831855f;
    c.m_lastAngle = angle;
    rows.angularLimit(rows.ta.m_rotation * m_frameA.m_rotation.m_col0, angle, m_min, m_max);
}

void hkLimitedHingeConstraintData::build(hkRowBuilder &rows, const hkConstraintInstance &c) const {
    hkHingeConstraintData::build(rows, c);
    if (m_maxFrictionTorque != 0)
        rows.friction(rows.ta.m_rotation * m_frameA.m_rotation.m_col0, m_maxFrictionTorque, 6);
}

hkPoweredHingeConstraintData::~hkPoweredHingeConstraintData() {
    if (m_motor)
        m_motor->removeReference();
}

void hkPoweredHingeConstraintData::setMotor(hkPositionConstraintMotor *pMotor) {
    if (pMotor)
        pMotor->addReference();
    if (m_motor)
        m_motor->removeReference();
    m_motor = pMotor;
}

void hkPoweredHingeConstraintData::build(hkRowBuilder &rows, const hkConstraintInstance &c) const {
    hkTransform a, b;
    a.setMul(rows.ta, m_frameA);
    b.setMul(rows.tb, m_frameB);
    buildAxle(rows, a, b);
    Pivot(rows, a.m_translation, b.m_translation);
    // Whole turns are counted on their own here
    float angle = getAngle(c);
    if (angle < 0)
        angle += 6.2831855f;
    const float step = angle - c.m_lastAngle;
    if (step < -3.1415927f)
        c.m_turns++;
    else if (step > 3.1415927f)
        c.m_turns--;
    c.m_lastAngle = angle;
    angle += c.m_turns * 6.2831855f;
    const hkVector4 &axle = a.m_rotation.m_col0;
    if (m_motor && m_motorActive)
        rows.motor(axle, angle, m_targetAngle, *m_motor, 5, c.m_lastTargets[0]);
    else if (m_maxFrictionTorque != 0)
        rows.friction(axle, m_maxFrictionTorque, 5);
    if (!m_ignoreLimits)
        rows.angularLimit(axle, angle, m_min, m_max);
}

void hkRagdollConstraintData::setInBodySpace(const hkVector4 &pivotA, const hkVector4 &pivotB, const hkVector4 &planeA,
        const hkVector4 &planeB, const hkVector4 &twistA, const hkVector4 &twistB) {
    m_frameA = Frame(pivotA, twistA, planeA);
    m_frameB = Frame(pivotB, twistB, planeB);
}

void hkRagdollConstraintData::build(hkRowBuilder &rows, const hkConstraintInstance &) const {
    hkTransform a, b;
    a.setMul(rows.ta, m_frameA);
    b.setMul(rows.tb, m_frameB);
    buildAngles(rows, a, b);
    Pivot(rows, a.m_translation, b.m_translation);
    if (m_maxFrictionTorque > 0 && !isPowered())
        for (int i = 0; i < 3; i++)
            rows.friction(rows.ta.m_rotation.columns()[i], m_maxFrictionTorque, 6 + i);
}

void hkRagdollConstraintData::buildAngles(hkRowBuilder &rows, const hkTransform &a, const hkTransform &b) const {
    const hkVector4 &ta = a.m_rotation.m_col0, &tb = b.m_rotation.m_col0, &plane = b.m_rotation.m_col1;
    // How far the twist axis leans from the parent's; no row while they are one
    hkVector4 axis = tb.cross(ta);
    if (axis.lengthSquared3() >= FLT_EPSILON) {
        const float sine = axis.normalize3();
        rows.angularLimit(axis, Angle(sine, ta.dot3(tb)), -kFar, m_cone);
    }
    // And how far out of the parent's plane
    axis = ta.cross(plane);
    if (axis.lengthSquared3() >= FLT_EPSILON) {
        const float cosine = axis.normalize3();
        rows.angularLimit(axis, Angle(ta.dot3(plane), cosine), m_planeMin, m_planeMax);
    }
    const float twist = RelativeAngle(ta, tb, a.m_rotation.m_col1, plane, axis);
    rows.angularLimit(axis, twist, m_twistMin, m_twistMax);
}

void hkGenericConstraintData::build(hkRowBuilder &rows, const hkConstraintInstance &) const {
    hkTransform a, b;
    a.setMul(rows.ta, m_frameA);
    b.setMul(rows.tb, m_frameB);
    const hkVector4 *axes = b.m_rotation.columns();
    for (int i = 0; i < 3; i++)
        rows.linearLimit(a.m_translation, b.m_translation, axes[i], m_linearMin[i], m_linearMax[i]);
    const hkVector4 &ta = a.m_rotation.m_col0, &tb = b.m_rotation.m_col0;
    hkVector4 axis;
    const float twist = RelativeAngle(ta, tb, a.m_rotation.m_col1, b.m_rotation.m_col1, axis);
    rows.angularLimit(axis, twist, m_twistMin, m_twistMax);
    // The lean goes by its cosine here
    axis = ta.cross(tb);
    if (axis.normalize3() > 3.4526698e-4f)
        rows.angularLimit(axis, ta.dot3(tb), Zero_cos(m_cone), 100.0f);
}

hkPoweredRagdollConstraintData::~hkPoweredRagdollConstraintData() {
    for (hkPositionConstraintMotor *p : m_motors)
        if (p)
            p->removeReference();
}

void hkPoweredRagdollConstraintData::setMotor(int i, hkPositionConstraintMotor *p) {
    if (p)
        p->addReference();
    if (m_motors[i])
        m_motors[i]->removeReference();
    m_motors[i] = p;
}

void hkPoweredRagdollConstraintData::setTargetFromRelativeFrame(const hkRotation &aToB) {
    m_target = hkRotation(m_frameB.m_rotation.transpose() * (aToB * m_frameA.m_rotation));
}

void hkPoweredRagdollConstraintData::build(hkRowBuilder &rows, const hkConstraintInstance &c) const {
    hkRagdollConstraintData::build(rows, c);
    if (!m_motorsActive)
        return;
    // Each brings one angle to that of the target: the twist, then those about the plane's normal and the third axis
    hkTransform a, b;
    a.setMul(rows.ta, m_frameA);
    b.setMul(rows.tb, m_frameB);
    const hkRotation target(b.m_rotation * m_target);
    const auto motor = [&](int i, const hkVector4 &turnA, const hkVector4 &turnTo, const hkVector4 &turnB, const hkVector4 &sideA,
                               const hkVector4 &sideTo, const hkVector4 &sideB) {
        if (!m_motors[i])
            return;
        hkVector4 axis;
        const float angle = RelativeAngle(turnA, turnB, sideA, sideB, axis), to = RelativeAngle(turnTo, turnB, sideTo, sideB, axis);
        rows.motor(axis, angle, to, *m_motors[i], 6 + i, c.m_lastTargets[i]);
    };
    const hkRotation &ra = a.m_rotation, &rb = b.m_rotation;
    motor(0, ra.m_col0, target.m_col0, rb.m_col0, ra.m_col1, target.m_col1, rb.m_col1);
    motor(1, ra.m_col1, target.m_col1, rb.m_col1, ra.m_col0, target.m_col0, rb.m_col0);
    motor(2, ra.m_col2, target.m_col2, rb.m_col2, ra.m_col0, target.m_col0, rb.m_col0);
}

hkBreakableConstraintData::hkBreakableConstraintData(hkConstraintData *pChild) : m_constraintData(pChild) {
    pChild->addReference();
}

hkBreakableConstraintData::~hkBreakableConstraintData() {
    m_constraintData->removeReference();
}

void hkBreakableConstraintData::build(hkRowBuilder &rows, const hkConstraintInstance &c) const {
    if (!m_isBroken)
        m_constraintData->build(rows, c);
}

void hkBreakableConstraintData::solved(hkConstraintInstance &c, float dt) {
    if (m_isBroken)
        return;
    m_constraintData->solved(c, dt);
    float sum = 0;
    for (float f : c.m_impulses)
        sum += f * f;
    if (sum <= m_solverResultLimit * m_solverResultLimit)
        return;
    m_isBroken = true;
    if (m_listener) {
        hkBreakableConstraintEvent event{&c, std::sqrt(sum), m_removeWhenBroken};
        m_listener->constraintBrokenCallback(event);
    }
    if (m_removeWhenBroken && c.m_world)
        c.m_world->removeConstraint(&c);
}

}  // namespace fswth
