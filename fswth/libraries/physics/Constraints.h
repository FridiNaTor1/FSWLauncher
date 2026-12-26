#pragma once
#include "fswth/libraries/physics/World.h"

namespace fswth {

// The lines of a constraint for one step
class hkRowBuilder {
public:
    hkRowBuilder(const hkConstraintInstance &c, const hkStepInfo &step, std::vector<hkSolverRow> &rows);
    // Holds the points together along the axis (from B to A)
    void linear(const hkVector4 &pointA, const hkVector4 &pointB, const hkVector4 &axis);
    void linearLimit(const hkVector4 &pointA, const hkVector4 &pointB, const hkVector4 &axis, float min, float max);
    // The error is an angle of A against B about the axis, to be brought to 0
    void angular(const hkVector4 &axis, float error);
    void angularLimit(const hkVector4 &axis, float angle, float min, float max);
    // These take back what row i of the last step left to do
    void friction(const hkVector4 &axis, float maxTorque, int i);
    void motor(const hkVector4 &axis, float angle, float target, const hkPositionConstraintMotor &motor, int i, float &lastTarget);

    const hkTransform &ta, &tb;
    const float dt;

private:
    hkSolverRow &add();

    const hkConstraintInstance &m_constraint;
    std::vector<hkSolverRow> &m_rows;
    int m_next = 0;
};

class hkConstraintData : public hkReferencedObject {
public:
    virtual void build(hkRowBuilder &rows, const hkConstraintInstance &c) const = 0;
    virtual bool isGeneric() const { return false; }
    // The impulses of the last step
    virtual void solved(hkConstraintInstance &c, float dt) {}
};

class hkConstraintInstance : public hkReferencedObject {
public:
    // Without B: to the world
    hkConstraintInstance(hkEntity *pA, hkEntity *pB, hkConstraintData *pData);
    ~hkConstraintInstance() override;
    hkConstraintData *getData() const { return m_data; }
    hkEntity *getEntityA() const { return m_entities[0]; }
    hkEntity *getEntityB() const { return m_entities[1]; }
    const hkTransform &getTransformB() const;

    static constexpr int kMaxRows = 16;
    hkConstraintData *m_data;
    hkEntity *m_entities[2];
    hkWorld *m_world = nullptr;
    hkEntity *m_master = nullptr;  // that solves it
    void *m_userData = nullptr;
    uint32_t m_uid = 0;
    mutable float m_impulses[kMaxRows] = {};
    mutable float m_left[kMaxRows] = {};  // what the last step left to do, by row
    mutable float m_lastAngle = 0, m_turns = 0;  // of a hinge
    mutable float m_lastTargets[3] = {};          // of the motors
};

class hkPositionConstraintMotor : public hkReferencedObject {
public:
    explicit hkPositionConstraintMotor(float maxForce) : m_maxForce(maxForce) {}

    float m_maxForce, m_tau = 0.8f, m_damping = 1.0f, m_proportionalRecoveryVelocity = 2.0f, m_constantRecoveryVelocity = 1.0f;
};

class hkBallAndSocketConstraintData : public hkConstraintData {
public:
    void setInBodySpace(const hkVector4 &pivotA, const hkVector4 &pivotB);
    void build(hkRowBuilder &rows, const hkConstraintInstance &c) const override;

    hkVector4 m_pivotA, m_pivotB;
};

class hkHingeConstraintData : public hkConstraintData {
public:
    void setInBodySpace(const hkVector4 &pivotA, const hkVector4 &pivotB, const hkVector4 &axisA, const hkVector4 &axisB);
    void build(hkRowBuilder &rows, const hkConstraintInstance &c) const override;

    hkTransform m_frameA, m_frameB;  // the first axis is the hinge's

protected:
    virtual void buildAngles(hkRowBuilder &rows, const hkConstraintInstance &c) const {}
    static void buildAxle(hkRowBuilder &rows, const hkTransform &a, const hkTransform &b);
};

class hkLimitedHingeConstraintData : public hkHingeConstraintData {
public:
    void setInBodySpace(const hkVector4 &pivotA, const hkVector4 &pivotB, const hkVector4 &axisA, const hkVector4 &axisB,
            const hkVector4 &perpA, const hkVector4 &perpB);
    void setMinAngularLimit(float f) { m_min = f; }
    void setMaxAngularLimit(float f) { m_max = f; }
    void setMaxFrictionTorque(float f) { m_maxFrictionTorque = f; }
    float getAngle(const hkConstraintInstance &c) const;
    void build(hkRowBuilder &rows, const hkConstraintInstance &c) const override;

    float m_min = -3.1415927f, m_max = 3.1415927f, m_maxFrictionTorque = 0;

protected:
    void buildAngles(hkRowBuilder &rows, const hkConstraintInstance &c) const override;
};

class hkPoweredHingeConstraintData : public hkLimitedHingeConstraintData {
public:
    ~hkPoweredHingeConstraintData() override;
    void setMotor(hkPositionConstraintMotor *pMotor);
    void setMotorActive(bool b) { m_motorActive = b; }
    void setTargetAngle(float f) { m_targetAngle = f; }
    void build(hkRowBuilder &rows, const hkConstraintInstance &c) const override;

    hkPositionConstraintMotor *m_motor = nullptr;
    bool m_motorActive = true, m_ignoreLimits = true;
    float m_targetAngle = 0;
};

// The first axis is the twist's, the second the plane's normal
class hkRagdollConstraintData : public hkConstraintData {
public:
    void setInBodySpace(const hkVector4 &pivotA, const hkVector4 &pivotB, const hkVector4 &planeA, const hkVector4 &planeB,
            const hkVector4 &twistA, const hkVector4 &twistB);
    void setConeAngularLimit(float f) { m_cone = f; }
    void setPlaneMinAngularLimit(float f) { m_planeMin = f; }
    void setPlaneMaxAngularLimit(float f) { m_planeMax = f; }
    void setTwistMinAngularLimit(float f) { m_twistMin = f; }
    void setTwistMaxAngularLimit(float f) { m_twistMax = f; }
    void setMaxFrictionTorque(float f) { m_maxFrictionTorque = f; }
    void build(hkRowBuilder &rows, const hkConstraintInstance &c) const override;

    virtual bool isPowered() const { return false; }  // then the motors take the place of the friction
    void buildAngles(hkRowBuilder &rows, const hkTransform &a, const hkTransform &b) const;

    hkTransform m_frameA, m_frameB;
    float m_cone = 1.0f, m_planeMin = -0.025f, m_planeMax = 0.025f;  // the game never sets the first
    float m_twistMin = -0.5236f, m_twistMax = 0.5236f, m_maxFrictionTorque = 0;
};

class hkPoweredRagdollConstraintData : public hkRagdollConstraintData {
public:
    ~hkPoweredRagdollConstraintData() override;
    void setTwistMotor(hkPositionConstraintMotor *p) { setMotor(0, p); }
    void setPlaneMotor(hkPositionConstraintMotor *p) { setMotor(1, p); }
    void setConeMotor(hkPositionConstraintMotor *p) { setMotor(2, p); }
    void setMotorsActive(bool b) { m_motorsActive = b; }
    bool getMotorsActive() const { return m_motorsActive; }
    bool isPowered() const override { return m_motorsActive; }
    // The rotation of A's body in B's
    void setTargetFromRelativeFrame(const hkRotation &aToB);
    void build(hkRowBuilder &rows, const hkConstraintInstance &c) const override;

    hkPositionConstraintMotor *m_motors[3] = {};
    bool m_motorsActive = true;
    hkRotation m_target;  // of frame A in frame B

private:
    void setMotor(int i, hkPositionConstraintMotor *p);
};

// Limits along B's three axes instead of a fixed point
class hkGenericConstraintData : public hkRagdollConstraintData {
public:
    bool isGeneric() const override { return true; }
    void setLinearLimit(int axis, float min, float max) {
        m_linearMin[axis] = min;
        m_linearMax[axis] = max;
    }
    void build(hkRowBuilder &rows, const hkConstraintInstance &c) const override;

    float m_linearMin[3] = {}, m_linearMax[3] = {};
};

struct hkBreakableConstraintEvent {
    hkConstraintInstance *m_constraintInstance;
    float m_forceMagnitude;
    bool m_removed;
};

class hkBreakableListener {
public:
    virtual ~hkBreakableListener() {}
    virtual void constraintBrokenCallback(hkBreakableConstraintEvent &kEvent) = 0;
};

// Gives up when the impulses of a step are larger than the limit
class hkBreakableConstraintData : public hkConstraintData {
public:
    explicit hkBreakableConstraintData(hkConstraintData *pChild);
    ~hkBreakableConstraintData() override;
    void build(hkRowBuilder &rows, const hkConstraintInstance &c) const override;
    void solved(hkConstraintInstance &c, float dt) override;

    hkConstraintData *m_constraintData;
    float m_solverResultLimit = 10.0f;
    bool m_isBroken = false, m_removeWhenBroken = false;
    hkBreakableListener *m_listener = nullptr;
};

}  // namespace fswth
