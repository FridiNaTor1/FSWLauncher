// The physics library on its own: falling, stacking, sleeping, sliding, rays, constraints, phantoms, and the same
// result bit for bit from the same scene.
#include <algorithm>
#include <bit>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>

#include "fswth/libraries/physics/Closest.h"
#include "fswth/libraries/physics/Constraints.h"
#include "fswth/libraries/zero/ZeroRandom.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/beside.h"

using namespace fswth;

static int failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
            failures++; \
        } \
    } while (0)
static bool Near(float a, float b, float eps) { return std::fabs(a - b) <= eps; }

constexpr float DT = 0.033f * 0.25f;

struct Scene {
    Scene() {
        hkWorldCinfo info;
        info.m_gravity = hkVector4(0, -9, 0);
        info.m_broadPhaseWorldAabb = hkAabb(hkVector4(-750, -30, -750), hkVector4(750, 250, 750));
        info.m_collisionTolerance = 0.03f;
        info.m_solverTau = 0.9f;
        info.m_solverDamp = 1.1f;
        world = new hkWorld(info);
        hkGroupFilter *filter = new hkGroupFilter();
        filter->enableCollisionsUsingBitfield(0xfffff, 0xfffff);
        world->setCollisionFilter(filter);
        filter->removeReference();
    }
    ~Scene() { world->removeReference(); }
    hkRigidBody *Add(hkShape *shape, hkVector4 at, float mass, hkQuaternion rotation = {}, float friction = 0.5f,
            uint32_t filter = 1) {
        hkRigidBodyCinfo info;
        info.m_shape = shape;
        info.m_position = at;
        info.m_rotation = rotation;
        info.m_friction = friction;
        info.m_restitution = 0;
        info.m_collisionFilterInfo = filter;
        info.m_motionType = mass > 0 ? hkMotion::MOTION_BOX_INERTIA : hkMotion::MOTION_FIXED;
        if (mass > 0) {
            hkMassProperties props;
            hkInertiaTensorComputer::computeShapeVolumeMassProperties(shape, mass, props);
            info.m_mass = props.m_mass;
            info.m_inertiaTensor = props.m_inertiaTensor;
            info.m_centerOfMass = props.m_centerOfMass;
        }
        hkRigidBody *body = new hkRigidBody(info);
        shape->removeReference();
        world->addEntity(body);
        body->removeReference();
        return body;
    }
    void Step(float seconds) {
        for (int n = int(seconds / DT + 0.5f); n; n--)
            world->stepDeltaTime(DT);
    }
    uint32_t Hash() const {
        uint32_t h = 2166136261u;
        for (const hkEntity *e : world->m_entities) {
            const hkTransform &t = e->m_motion.m_transform;
            for (float f : {t.m_translation.x, t.m_translation.y, t.m_translation.z, t.m_rotation.m_col0.x,
                         t.m_rotation.m_col1.y, t.m_rotation.m_col2.z})
                h = (h ^ std::bit_cast<uint32_t>(f)) * 16777619u;
        }
        return h;
    }
    hkWorld *world;
};

static hkRigidBody *Ground(Scene &s, float friction = 0.8f) {
    return s.Add(new hkBoxShape(hkVector4(50, 1, 50), 0.01f), hkVector4(0, -1, 0), 0, {}, friction);
}

// Two triangles of a floor at y = 0
static const ZeroVector3 FLOOR[] = {{-50, 0, -50}, {-50, 0, 50}, {50, 0, 50}, {50, 0, -50}};
static const unsigned short FLOOR_TRIANGLES[] = {0, 1, 2, 0x1000, 0, 2, 3, 0x2000};
static hkShape *Floor() {
    hkMeshShape *mesh = new hkMeshShape(0.01f);
    mesh->addSubpart({FLOOR, 4, FLOOR_TRIANGLES, 2});
    hkShape *shape = new hkMoppBvTreeShape(mesh, hkMoppBvTreeShape::LEVEL_REACH);
    mesh->removeReference();
    return shape;
}

static void Falling() {
    Scene s;
    hkRigidBody *body = s.Add(new hkSphereShape(0.5f), hkVector4(0, 100, 0), 2);
    s.Step(1);
    CHECK(Near(body->getPosition().y, 100 - 4.5f, 0.2f));
    CHECK(Near(body->getMass(), 2, 1e-5f));
}

static void Stack(bool mesh) {
    Scene s;
    if (mesh)
        s.Add(Floor(), hkVector4(), 0, {}, 0.8f);
    else
        Ground(s);
    hkRigidBody *boxes[5];
    for (int i = 0; i < 5; i++)
        boxes[i] = s.Add(new hkBoxShape(hkVector4(0.5f, 0.5f, 0.5f), 0.01f), hkVector4(3, 0.55f + i * 1.05f, 2), 10);
    s.Step(12);
    for (int i = 0; i < 5; i++) {
        const hkVector4 p = boxes[i]->getPosition();
        if (!Near(p.y, 0.5f + i, 0.12f) || !Near(p.x, 3, 0.06f) || !Near(p.z, 2, 0.06f) || boxes[i]->isActive()) {
            std::printf("mesh %d box %d: %f %f %f active %d\n", mesh, i, p.x, p.y, p.z, boxes[i]->isActive());
            failures++;
        }
    }
    // A push wakes all of it
    boxes[4]->applyPointImpulse(hkVector4(60, 0, 0), boxes[4]->getPosition());
    CHECK(boxes[4]->isActive());
    s.Step(12);
    CHECK(boxes[4]->getPosition().x > 3.5f && boxes[4]->getPosition().y < 1.0f);
    for (hkRigidBody *box : boxes)
        CHECK(!box->isActive() && box->getPosition().y > 0.4f);
}

static void Shapes() {
    // Every shape rests on the floor at its own height
    Scene s;
    s.Add(Floor(), hkVector4(), 0, {}, 0.8f);
    hkRigidBody *ball = s.Add(new hkSphereShape(0.3f), hkVector4(0, 1, 0), 1);
    hkRigidBody *capsule = s.Add(new hkCapsuleShape(hkVector4(-0.5f, 0, 0), hkVector4(0.5f, 0, 0), 0.2f), hkVector4(3, 1, 0), 1);
    static const ZeroVector3 CORNERS[] = {{-1, -0.5f, -1}, {1, -0.5f, -1}, {1, -0.5f, 1}, {-1, -0.5f, 1}, {0, 1, 0}};
    std::vector<hkVector4> planes{{0, -1, 0, -0.5f}};
    for (int i = 0; i < 4; i++) {
        const float x = i == 0 ? 1.5f : i == 1 ? -1.5f : 0, z = i == 2 ? 1.5f : i == 3 ? -1.5f : 0;
        const float l = std::sqrt(1.5f * 1.5f + 1);
        planes.emplace_back(x / l, 1 / l, z / l, -1 / l);
    }
    hkConvexVerticesShape *pyramid = new hkConvexVerticesShape(CORNERS, 5, planes, 0.01f);
    CHECK(pyramid->m_faces.size() == 5 && pyramid->m_faces[0].count == 4 && pyramid->m_faces[1].count == 3);
    hkRigidBody *hull = s.Add(pyramid, hkVector4(-4, 2, 0), 5, hkQuaternion(0.1f, 0, 0, 0.99499f));
    hkShape *parts[] = {new hkConvexTranslateShape(new hkBoxShape(hkVector4(0.5f, 0.1f, 0.5f), 0.01f), hkVector4(0, 0.5f, 0)),
            new hkConvexTranslateShape(new hkBoxShape(hkVector4(0.1f, 0.5f, 0.1f), 0.01f), hkVector4(0, 0, 0))};
    hkRigidBody *table = s.Add(new hkListShape(parts, 2), hkVector4(0, 0.7f, 5), 10);
    s.Step(10);
    CHECK(Near(ball->getPosition().y, 0.3f, 0.03f));
    CHECK(Near(capsule->getPosition().y, 0.2f, 0.03f));
    CHECK(Near(hull->getPosition().y, 0.5f, 0.05f) && hull->getTransform().m_rotation.m_col1.y > 0.999f);
    CHECK(table->getPosition().y > 0.4f && table->getPosition().y < 0.7f);
    if (failures)
        std::printf("ball %f capsule %f hull %f (%f) table %f\n", ball->getPosition().y, capsule->getPosition().y,
                hull->getPosition().y, hull->getTransform().m_rotation.m_col1.y, table->getPosition().y);
}

static void Slope() {
    for (float friction : {0.9f, 0.1f}) {
        Scene s;
        hkQuaternion tilt;
        tilt.setAxisAngle(hkVector4(0, 0, 1), 0.35f);
        s.Add(new hkBoxShape(hkVector4(50, 1, 50), 0.01f), hkVector4(0, 0, 0), 0, tilt, friction);
        const hkVector4 up = hkRotation(tilt).m_col1;
        hkRigidBody *box = s.Add(new hkBoxShape(hkVector4(0.5f, 0.5f, 0.5f), 0.01f), up * 1.52f, 5, tilt, friction);
        s.Step(2);
        const float moved = (box->getPosition() - up * 1.5f).length3();
        CHECK(friction > 0.5f ? moved < 0.1f : moved > 2.0f);  // tan 0.35 = 0.365
    }
}

static void Rays() {
    Scene s;
    s.Add(Floor(), hkVector4(), 0);
    hkRigidBody *box = s.Add(new hkBoxShape(hkVector4(1, 2, 3), 0.01f), hkVector4(10, 5, 0), 0, {}, 0.5f, 2);
    hkRigidBody *ball = s.Add(new hkSphereShape(1), hkVector4(0, 5, 10), 0, {}, 0.5f, 3);
    const auto Cast = [&](hkVector4 from, hkVector4 to, uint32_t filter = 1) {
        hkWorldRayCastInput in;
        in.m_from = from;
        in.m_to = to;
        in.m_filterInfo = filter;
        hkWorldRayCastOutput out;
        s.world->castRay(in, out);
        return out;
    };
    hkWorldRayCastOutput hit = Cast({5, 10, 5}, {5, -10, 5});
    CHECK(hit.hasHit() && Near(hit.m_hitFraction, 0.5f, 1e-4f) && Near(hit.m_normal.y, 1, 1e-4f) && hit.m_shapeKey == 0);
    CHECK(Cast({5, 10, -5}, {5, -10, -5}).m_shapeKey == 1);
    hit = Cast({0, 5, 1}, {20, 5, 1});
    CHECK(hit.m_rootCollidable == &box->m_collidable && Near(hit.m_hitFraction, 0.4495f, 1e-4f) && Near(hit.m_normal.x, -1, 1e-4f));
    CHECK(!Cast({10, 5, 0}, {20, 5, 0}).hasHit());  // from inside
    hit = Cast({0, 10, 10}, {0, 0, 10});
    CHECK(hit.m_rootCollidable == &ball->m_collidable && Near(hit.m_hitFraction, 0.4f, 1e-4f));
    s.world->getCollisionFilter()->disableCollisionsBetween(5, 3);
    hit = Cast({0, 10, 10}, {0, -10, 10}, 5);
    CHECK(hit.hasHit() && hit.m_rootCollidable != &ball->m_collidable && Near(hit.m_hitFraction, 0.5f, 1e-4f));
}

// A ray past the end of a wall, 0.6 mm from it (Ten Hammers' second mission: a man at the corner of a house): a triangle's
// edges reach out by a ten thousandth, and so the wall stops it, also from behind; 1 mm further it passes
static void PastTheCorner() {
    static const ZeroVector3 WALL[] = {{-233.307373f, 1.99281323f, 23.4002533f}, {-233.307373f, -0.00718641281f, 31.2703629f},
            {-233.307373f, -0.00718641514f, 23.4002533f}};
    static const unsigned short TRIANGLE[] = {0, 1, 2, 0};
    hkMeshShape *mesh = new hkMeshShape(0.01f);
    mesh->addSubpart({WALL, 3, TRIANGLE, 1});
    const hkMoppBvTreeShape shape(mesh, hkMoppBvTreeShape::LEVEL_REACH);
    mesh->removeReference();
    for (const bool back : {false, true})
        for (const float away : {0.0f, 0.001f}) {
            hkVector4 man(-236.640152f, 1.89999998f, 23.3630638f - away), other(-189.942368f, 1.89999998f, 23.8753147f - away);
            hkShapeRayCastInput in;
            in.m_from = back ? other : man;
            in.m_to = back ? man : other;
            hkShapeRayCastOutput out;
            CHECK(shape.castRay(in, out) == (away == 0));
            CHECK(away || Near(out.m_hitFraction, back ? 0.92863f : 0.07137f, 1e-4f));
        }
}

static void Constraints() {
    Scene s;
    // A pendulum of five links from the world
    std::vector<hkRigidBody *> links;
    for (int i = 0; i < 5; i++) {
        links.push_back(s.Add(new hkBoxShape(hkVector4(0.5f, 0.1f, 0.1f), 0.01f), hkVector4(0.5f + i, 20, 0), 2, {}, 0.5f,
                hkGroupFilter::calcFilterInfo(1, 1, i + 1, i)));
        hkBallAndSocketConstraintData *data = new hkBallAndSocketConstraintData();
        data->setInBodySpace(hkVector4(-0.5f, 0, 0), i ? hkVector4(0.5f, 0, 0) : hkVector4(0, 20, 0));
        hkConstraintInstance *c = new hkConstraintInstance(links[i], i ? links[i - 1] : nullptr, data);
        s.world->addConstraint(c);
        c->removeReference();
        data->removeReference();
    }
    float worst = 0;
    for (int n = 0; n < 400; n++) {
        s.world->stepDeltaTime(DT);
        hkVector4 before(0, 20, 0);
        for (hkRigidBody *link : links) {
            worst = std::max(worst, (link->getTransform().transform(hkVector4(-0.5f, 0, 0)) - before).length3());
            before = link->getTransform().transform(hkVector4(0.5f, 0, 0));
        }
    }
    CHECK(worst < 0.1f);
    CHECK(links[4]->getPosition().y < 19);
    // Its swing does not grow (the pull back to the pivots does some work), and it comes to rest hanging down
    const auto Energy = [&] {
        float e = 0;
        for (const hkRigidBody *link : links) {
            const hkMotion &m = link->m_motion;
            e += m.m_linearVelocity.lengthSquared3() + 0.5f * m.m_angularVelocity.dot3(m.mulInertia(m.m_angularVelocity)) +
                    18 * m.m_centerOfMass.y;
        }
        return e;
    };
    const float energy = Energy();
    for (int i = 0; i < 10; i++) {
        s.Step(1);
        CHECK(Energy() < energy + 5);
    }
    CHECK(Energy() < energy);
    for (hkRigidBody *link : links)
        link->m_motion.m_linearDamping = link->m_motion.m_angularDamping = 1;
    s.Step(20);
    CHECK(Near(links[4]->getPosition().y, 20 - 4.5f, 0.3f));

    // A door: only about its axis, and within the limits
    hkLimitedHingeConstraintData *hinge = new hkLimitedHingeConstraintData();
    hinge->setInBodySpace(hkVector4(-0.5f, 0, 0), hkVector4(100, 10, 0), hkVector4(0, 1, 0), hkVector4(0, 1, 0),
            hkVector4(1, 0, 0), hkVector4(1, 0, 0));
    hinge->setMinAngularLimit(-0.5f);
    hinge->setMaxAngularLimit(1.0f);
    hkRigidBody *door = s.Add(new hkBoxShape(hkVector4(0.5f, 1, 0.05f), 0.01f), hkVector4(100.5f, 10, 0), 10);
    hkConstraintInstance *c = new hkConstraintInstance(door, nullptr, hinge);
    s.world->addConstraint(c);
    for (float push : {30.0f, -30.0f}) {
        door->applyAngularImpulse(hkVector4(0, push, 0));
        float min = 0, max = 0;
        for (int n = 0; n < 200; n++) {
            s.world->stepDeltaTime(DT);
            min = std::min(min, hinge->getAngle(*c));
            max = std::max(max, hinge->getAngle(*c));
        }
        CHECK(min > -0.55f && max < 1.05f && (push > 0 ? max > 0.95f : min < -0.45f));
        CHECK(door->getTransform().m_rotation.m_col1.y > 0.999f);
        CHECK((door->getTransform().transform(hkVector4(-0.5f, 0, 0)) - hkVector4(100, 10, 0)).length3() < 0.02f);
    }
    c->removeReference();
    hinge->removeReference();

    // A motor holds its angle against gravity
    hkPoweredHingeConstraintData *motor = new hkPoweredHingeConstraintData();
    motor->setInBodySpace(hkVector4(-0.5f, 0, 0), hkVector4(200, 10, 0), hkVector4(0, 0, 1), hkVector4(0, 0, 1),
            hkVector4(1, 0, 0), hkVector4(1, 0, 0));
    hkPositionConstraintMotor *power = new hkPositionConstraintMotor(1000);
    motor->setMotor(power);
    motor->setMotorActive(true);
    motor->setTargetAngle(0.7f);
    hkRigidBody *arm = s.Add(new hkBoxShape(hkVector4(0.5f, 0.1f, 0.1f), 0.01f), hkVector4(200.5f, 10, 0), 5);
    c = new hkConstraintInstance(arm, nullptr, motor);
    s.world->addConstraint(c);
    s.Step(4);
    CHECK(Near(motor->getAngle(*c), 0.7f, 0.05f));
    c->removeReference();
    motor->removeReference();
    power->removeReference();

    // Breaks under a load it does not hold
    for (float limit : {0.01f, 1000.0f}) {
        hkBallAndSocketConstraintData *pin = new hkBallAndSocketConstraintData();
        pin->setInBodySpace(hkVector4(), hkVector4(300, 50, limit > 1 ? 10 : 0));
        hkBreakableConstraintData *weak = new hkBreakableConstraintData(pin);
        weak->m_solverResultLimit = limit;
        weak->m_removeWhenBroken = true;
        hkRigidBody *weight = s.Add(new hkSphereShape(0.5f), hkVector4(300, 50, limit > 1 ? 10 : 0), 10);
        c = new hkConstraintInstance(weight, nullptr, weak);
        s.world->addConstraint(c);
        s.Step(1);
        CHECK(limit > 1 ? Near(weight->getPosition().y, 50, 0.05f) : weight->getPosition().y < 46);
        CHECK((c->m_world != nullptr) == (limit > 1));
        c->removeReference();
        weak->removeReference();
        pin->removeReference();
    }
}

struct Overlaps : hkPhantomOverlapListener {
    void collidableAddedCallback(const hkCollidableAddedEvent &) override { added++; }
    void collidableRemovedCallback(const hkCollidableRemovedEvent &) override { removed++; }
    int added = 0, removed = 0;
};

struct Border : hkBroadPhaseBorder {
    explicit Border(int &n) : count(n) {}
    void maxPositionExceededCallback(hkEntity *pEntity) override {
        count++;
        static_cast<hkRigidBody *>(pEntity)->setMotionType(hkMotion::MOTION_FIXED);
    }
    int &count;
};

struct Remover : hkCollisionListener {
    void contactPointAddedCallback(hkContactPointAddedEvent &event) override {
        count++;
        event.m_callbackFiredFrom->m_world->removeEntity(victim);
    }
    hkEntity *victim = nullptr;
    int count = 0;
};

static void Listeners() {
    Scene s;
    int left = 0;
    s.world->setBroadPhaseBorder(new Border(left));
    Overlaps overlaps;
    hkAabbPhantom *phantom = new hkAabbPhantom(hkAabb(hkVector4(-5, 40, -5), hkVector4(5, 45, 5)), 1);
    phantom->addPhantomOverlapListener(&overlaps);
    s.world->addPhantom(phantom);
    hkRigidBody *ball = s.Add(new hkSphereShape(0.5f), hkVector4(0, 50, 0), 1);
    s.Step(1.3f);  // 7.6 m
    CHECK(overlaps.added == 1 && overlaps.removed == 0 && phantom->getOverlappingCollidables().size() == 1);
    s.Step(1);
    CHECK(overlaps.added == 1 && overlaps.removed == 1 && phantom->getOverlappingCollidables().empty());
    s.Step(5);
    CHECK(left == 1 && ball->isFixed() && ball->getPosition().y < -28);
    phantom->removeReference();

    Scene t;
    Ground(t);
    Remover remover;
    remover.victim = t.Add(new hkBoxShape(hkVector4(0.5f, 0.5f, 0.5f), 0.01f), hkVector4(0, 2, 0), 1);
    remover.victim->addReference();
    t.world->addCollisionListener(&remover);
    t.Step(2);
    CHECK(remover.count > 0 && !remover.victim->m_world);
    remover.victim->removeReference();
}

// Held where it is until something frees it: then it falls as if nothing had been, and can be held again
static void FixedAndFree() {
    Scene s, other;
    hkRigidBody *body = s.Add(new hkBoxShape(hkVector4(0.5f, 0.5f, 0.5f), 0.01f), hkVector4(0, 10, 0), 1);
    hkRigidBody *free = other.Add(new hkBoxShape(hkVector4(0.5f, 0.5f, 0.5f), 0.01f), hkVector4(0, 10, 0), 1);
    for (int i = 0; i < 3; i++) {
        body->setMotionType(hkMotion::MOTION_FIXED);
        s.Step(0.2f);
        CHECK(body->getPosition().y == free->getPosition().y);
        body->setMotionType(hkMotion::MOTION_DYNAMIC);
        body->setLinearVelocity(hkVector4());
        free->setLinearVelocity(hkVector4());
        s.Step(0.4f);
        other.Step(0.4f);
        CHECK(body->getPosition().y == free->getPosition().y && body->getPosition().y < 9.5f - 0.7f * static_cast<float>(i));
    }
}

// A hit is found in the middle of a step: what it frees moves from the end of the step on, with a change of its layer it is
// the same
struct Freer : hkCollisionListener {
    void contactPointAddedCallback(hkContactPointAddedEvent &event) override {
        for (const hkCdBody *p : {&event.m_bodyA, &event.m_bodyB}) {
            hkRigidBody *body = static_cast<hkRigidBody *>(static_cast<hkEntity *>(p->getRootCollidable()->m_owner));
            if (!body->isFixed() || !body->getStoredDynamicMotion())
                continue;
            body->setMotionType(hkMotion::MOTION_DYNAMIC);
            CHECK(body->isFixed());
            if (++count % 3 == 0) {
                body->m_collidable.m_collisionFilterInfo = 2;
                body->m_world->updateCollisionFilterOnEntity(body);
            }
        }
    }
    int count = 0;
};

static void FreedByAHit() {
    uint32_t hashes[2];
    for (uint32_t &hash : hashes) {
        Scene s;
        Ground(s);
        Freer freer;
        s.world->addCollisionListener(&freer);
        std::vector<hkRigidBody *> crates;
        for (int i = 0; i < 64; i++) {
            const hkVector4 at(static_cast<float>(i % 8) * 1.01f, 0.52f + static_cast<float>(i / 8) * 1.01f, 0);
            crates.push_back(s.Add(new hkBoxShape(hkVector4(0.5f, 0.5f, 0.5f), 0.01f), at, 10));
            crates.back()->setMotionType(hkMotion::MOTION_FIXED);
        }
        hkRigidBody *ball = s.Add(new hkSphereShape(0.8f), hkVector4(3.5f, 5, -8), 200);
        ball->setLinearVelocity(hkVector4(0, 2, 40));
        for (int i = 0; i < 120; i++) {
            s.world->stepDeltaTime(DT);
            CHECK(s.world->isWhole());
        }
        const auto moved = std::count_if(crates.begin(), crates.end(), [](const hkRigidBody *p) { return std::fabs(p->getPosition().z) > 0.2f; });
        CHECK(freer.count > 10 && moved > 10);
        hash = s.Hash();
    }
    CHECK(hashes[0] == hashes[1]);
}

// A box and a segment, each worked out by itself
static bool Enters(const hkAabb &box, const hkVector4 &from, const hkVector4 &dir, float fMax, float &tEnter) {
    float t0 = 0, t1 = fMax;
    for (int i = 0; i < 3; i++) {
        if (dir[i] == 0) {
            if (from[i] < box.m_min[i] || from[i] > box.m_max[i])
                return false;
            continue;
        }
        const float inv = 1.0f / dir[i];
        float a = (box.m_min[i] - from[i]) * inv, b = (box.m_max[i] - from[i]) * inv;
        if (a > b) {
            const float t = a;
            a = b;
            b = t;
        }
        if (a > t0)
            t0 = a;
        if (b < t1)
            t1 = b;
        if (t0 > t1)
            return false;
    }
    tEnter = t0;
    return true;
}

// Numbers as they come and those that a division, a product or a comparison treats in its own way
static float AnyNumber(ZeroRandom &random) {
    static constexpr float ODD[] = {0.0f, -0.0f, FLT_MIN, -FLT_MIN, FLT_TRUE_MIN, -FLT_TRUE_MIN, 1e-40f, -1e-40f, 1.5f, -1.5f, 1e-30f, -1e-30f,
            FLT_MAX, -FLT_MAX, INFINITY, -INFINITY, NAN, 0x1p-60f, -0x1p-60f, 0x1.fffffep-61f, 0x1.fffffep59f, -0x1p60f, 0x1p40f, -0x1p39f};
    const uint32_t what = random.GetRand(40u);
    if (what < std::size(ODD))
        return ODD[what];
    const float f = random.GetRandFloat() * 2 - 1;
    return what < 30 ? std::floor(f * 8) * 0.25f : f * 10;
}

static void RaysAndBoxes() {
    ZeroRandom random(11);
    int entered = 0, wrong = 0, hidden = 0;
    const auto Any = [&] { return hkVector4(AnyNumber(random), AnyNumber(random), AnyNumber(random)); };
    for (int round = 0; round < 200000; round++) {
        const hkVector4 from = Any(), dir = Any();
        const hkBoxRay ray(from, dir);
        for (int k = 0; k < 8; k++) {
            hkAabb box;
            box.include(Any());
            box.include(Any());
            const float fMax = k & 1 ? 1.0f : random.GetRandFloat();
            float t = -1, is = -1;
            const bool enters = ray.enters(box, fMax, t), should = Enters(box, from, dir, fMax, is);
            entered += should;
            wrong += enters != should || std::memcmp(&t, &is, sizeof t) != 0;
            // Whoever enters a box enters what lies around it, and no later: a tree may be built as it likes
            hkAabb around = box;
            around.include(Any());
            bool isBox = true;  // (without a number for a side it is none)
            for (int i = 0; i < 3; i++)
                isBox &= box.m_min[i] <= box.m_max[i];
            hidden += should && isBox && ray.plain() && !(ray.enters(around, fMax, t) && t <= is);
        }
    }
    std::printf("rays: %d boxes entered, %d wrong, %d hidden by a box around\n", entered, wrong, hidden);
    CHECK(entered > 100000 && wrong == 0 && hidden == 0);
}

// Two boxes at a time give what each gives by itself, up to the smallest and the largest numbers a pair may have. The vector unit takes
// tiny numbers for 0 meanwhile, as the PS Vita's always does: none may come up.
static void TwoBoxesAtATime() {
    static constexpr float LAST[] = {0.0f, -0.0f, 0x1p-60f, -0x1p-60f, 0x1.000002p-60f, -0x1.000002p-60f, 0x1p-37f, 0x1.000002p-37f, 0x1p40f, -0x1p40f,
            0x1.fffffep39f, 0x1.fffffep59f, -0x1.fffffep59f};
    static constexpr float BEYOND[] = {0x1.fffffep-61f, -0x1.fffffep-61f, 0x1p60f, -0x1p60f, 0x1.000002p40f, FLT_MIN, FLT_TRUE_MIN, FLT_MAX, INFINITY, NAN};
    ZeroRandom random(12);
    int pairs = 0, entered[4] = {}, wrong = 0, others = 0;
    for (int round = 0; round < 120000; round++) {
        const uint32_t last = round % 3 ? 4u : 60u, beyond = round % 4 ? 200u : 20u;  // (one number of so many)
        const auto Number = [&]() -> float {
            if (!random.GetRand(last))
                return LAST[random.GetRand(static_cast<uint32_t>(std::size(LAST)))];
            if (!random.GetRand(beyond))
                return BEYOND[random.GetRand(static_cast<uint32_t>(std::size(BEYOND)))];
            const float f = random.GetRandFloat() * 2 - 1;
            return round % 5 ? f * 4 : std::floor(f * 8) * 0.25f;
        };
        const auto Any = [&] { return hkVector4(Number(), Number(), Number()); };
        const hkVector4 from = Any(), dir = Any();
        const hkPairRay pair(hkBoxRay(from, dir));
        for (int k = 0; k < 8; k++) {
            hkAabb box[2];
            bool fits = pair.fits();
            for (hkAabb &b : box) {
                b.include(Any());
                b.include(Any());
                fits &= hkPairRay::Fits(b);
                b.m_min.w = AnyNumber(random), b.m_max.w = AnyNumber(random);  // (nobody's)
            }
            if (!fits) {
                others++;
                continue;
            }
            const float fMax = k & 1 ? 1.0f : random.GetRandFloat();
            float t[2], is;
#if defined(__SSE2__)
            const unsigned mode = _mm_getcsr();
            _mm_setcsr(mode | 0x8040);
#endif
            const unsigned in = pair.enters(&box[0].m_min.x, &box[0].m_max.x, &box[1].m_min.x, &box[1].m_max.x, fMax, t);
#if defined(__SSE2__)
            _mm_setcsr(mode);
#endif
            for (unsigned i = 0; i < 2; i++) {
                const bool should = Enters(box[i], from, dir, fMax, is);
                wrong += should != ((in >> i & 1) != 0) || (should && std::memcmp(&t[i], &is, sizeof is) != 0);
            }
            pairs++, entered[in & 3]++;
        }
    }
    std::printf("two boxes at a time: %d pairs, %d/%d/%d/%d entered, %d wrong, %d for the way one by one\n",
            pairs, entered[0], entered[1], entered[2], entered[3], wrong, others);
    CHECK(wrong == 0);
    CHECK(!hkPairRay::kThere || (pairs > 300000 && entered[1] > 10000 && entered[2] > 10000 && entered[3] > 4000));
}

// What a ray finds in the tree of the objects, and by a look at every object, while they move, come and go. And what it finds in the
// places for rays that can't meet some of the layers
static void RaysAndObjects() {
    using Tree = hkBroadPhaseTree;
    ZeroRandom random(13);
    const auto Around = [&](float f) { return (random.GetRandFloat() * 2 - 1) * f; };
    int found = 0, wrong = 0, pairs = 0, foundApart = 0, wrongApart = 0;
    constexpr uint32_t APART = 0b1100;
    for (int world = 0; world < 24; world++) {
        Tree tree(hkAabb(hkVector4(-100, -100, -100), hkVector4(100, 100, 100)));
        tree.setApartForRays(APART);
        struct Object {
            hkCollidable collidable;
            int proxy = -1;
        };
        std::vector<Object> objects(world < 4 ? static_cast<size_t>(world) : 40u + random.GetRand(200u));
        const auto LayerOf = [](const hkCollidable &c) { return c.m_collisionFilterInfo & 31; };
        const auto IsFixed = [&](const hkCollidable &c) { return (c.m_collisionFilterInfo >> 16) != 0; };  // (for this test alone)
        const auto NewInfo = [&] { return random.GetRand(4u) | (random.GetRand(3u) ? 1u << 16 : 0u); };
        const auto Box = [&] {
            const hkVector4 at(Around(30), Around(5), Around(30)), half(0.05f + random.GetRandFloat(), 0.05f + random.GetRandFloat() * 2, 0.05f + random.GetRandFloat());
            return hkAabb(at - half, at + half);
        };
        for (int round = 0; round < 60; round++) {
            for (Object &o : objects) {
                const uint32_t what = random.GetRand(6u);
                if (o.proxy < 0) {
                    o.collidable.m_collisionFilterInfo = NewInfo();
                    o.proxy = tree.add(Box(), &o.collidable, IsFixed(o.collidable) ? Tree::FIXED : Tree::DYNAMIC);
                }
                else if (!what)
                    tree.remove(std::exchange(o.proxy, -1));
                else if (what == 1)
                    tree.update(o.proxy, Box());
                else if (what < 4) {
                    hkAabb box = tree.getBox(o.proxy);
                    const hkVector4 way(Around(0.2f), Around(0.2f), Around(0.2f));
                    tree.update(o.proxy, hkAabb(box.m_min + way, box.m_max + way));
                } else if (what == 4 && !random.GetRand(4u)) {
                    o.collidable.m_collisionFilterInfo = NewInfo();
                    tree.changed(o.proxy, IsFixed(o.collidable) ? Tree::FIXED : Tree::DYNAMIC);
                }
            }
            for (int k = 0; k < 40; k++) {
                hkVector4 from(Around(35), Around(6), Around(35));
                hkVector4 to(Around(35), Around(6), Around(35));
                for (int i = 0; i < 3; i++)  // (some along an axis, for which the boxes are asked one by one)
                    if (!random.GetRand(20u))
                        to[i] = from[i];
                const Object *o = objects.empty() ? nullptr : &objects[random.GetRand(static_cast<uint32_t>(objects.size()))];
                const uint32_t odd = random.GetRand(16u);
                if (odd < 2 && o && o->proxy >= 0) {  // from within a box, or along one of its sides
                    const hkAabb box = tree.getBox(o->proxy);
                    from = (box.m_min + box.m_max) * 0.5f;
                    if (odd)
                        for (int i = 0; i < 3; i++)
                            if (random.GetRand(2u))
                                to[i] = from[i] = random.GetRand(2u) ? box.m_min[i] : box.m_max[i];
                } else if (odd == 2) {
                    to = random.GetRand(2u) ? from : hkVector4(from.x, from.y - 40, from.z);
                } else if (odd == 3) {
                    to = from + (to - from) * (random.GetRand(2u) ? 1e5f : 1e-5f);
                }
                const hkVector4 dir = to - from;
                std::vector<std::pair<float, hkCollidable *>> now, is;
                tree.query(from, dir, now);
                float t;
                for (Object &other : objects)
                    if (other.proxy >= 0 && Enters(tree.getBox(other.proxy), from, dir, 1.0f, t))
                        is.push_back({t, &other.collidable});
                std::sort(now.begin(), now.end());
                std::sort(is.begin(), is.end());
                found += static_cast<int>(is.size());
                wrong += now != is;
                pairs += hkPairRay(hkBoxRay(from, dir)).fits();
                const uint32_t layers = random.GetRand(16u) & (k & 3 ? ~APART : ~0u);
                const bool fixed = k & 4;
                now.clear();
                tree.query(from, dir, layers, fixed, now);
                const auto Others = [&](const auto &hit) { return !(layers >> LayerOf(*hit.second) & 1) || (!fixed && IsFixed(*hit.second)); };
                std::erase_if(now, Others);
                std::erase_if(is, Others);
                std::sort(now.begin(), now.end());
                foundApart += static_cast<int>(is.size());
                wrongApart += now != is;
            }
        }
    }
    std::printf("rays and objects: %d found, %d rays wrong, %d fit for two boxes at a time; of some layers %d, %d wrong\n", found, wrong, pairs,
            foundApart, wrongApart);
    CHECK(foundApart > 2500 && wrongApart == 0);
    CHECK(found > 15000 && wrong == 0 && (!hkPairRay::kThere || pairs > 40000));
}

// The first triangle in a ray's way, with each box of the mesh's tree worked out by itself
static bool FirstTriangle(const hkMoppBvTreeShape &shape, const hkShapeRayCastInput &input, hkShapeRayCastOutput &output) {
    const hkVector4 dir = input.m_to - input.m_from;
    const auto meets = [&](int node, float &tEnter) {
        return Enters(shape.m_nodes[static_cast<size_t>(node)].box(), input.m_from, dir, output.m_hitFraction, tEnter);
    };
    float enter;
    if (!meets(0, enter))
        return false;
    bool hit = false;
    std::vector<int> stack = {0};
    while (!stack.empty()) {
        const hkMoppBvTreeShape::Node &node = shape.m_nodes[static_cast<size_t>(stack.back())];
        stack.pop_back();
        for (int i = node.left; i < node.left + node.count; i++) {
            hkShapeRayCastOutput o;
            o.m_hitFraction = output.m_hitFraction;
            const auto key = shape.m_order[static_cast<size_t>(i)];
            const hkTriangleShape triangle = shape.m_child->getTriangle(key);
            const hkVector4 area = (triangle.m_vertices[1] - triangle.m_vertices[0]).cross(triangle.m_vertices[2] - triangle.m_vertices[0]);
            if (triangle.castRay(input, o) && area.dot3(area) >= 1e-7f) {
                output = o;
                output.m_shapeKey = key;
                hit = true;
            }
        }
        if (node.count)
            continue;
        float t[2];
        const bool h[2] = {meets(node.left, t[0]), meets(node.left + 1, t[1])};
        const int nearer = h[0] && h[1] ? t[1] < t[0] : h[1];
        if (h[0] && h[1])
            stack.push_back(node.left + 1 - nearer);
        if (h[0] || h[1])
            stack.push_back(node.left + nearer);
    }
    return hit;
}

// Rays through meshes of a level's size and place: anywhere, past the edges and corners of the triangles by up to 3 mm, and along
// the axes or nearly so from the sides of the boxes
static void RaysAndTriangles() {
    ZeroRandom random(12);
    int hits = 0, grazed = 0, wrong = 0;
    const auto Around = [&](float f) { return (random.GetRandFloat() * 2 - 1) * f; };
    for (int mesh = 0; mesh < 60; mesh++) {
        const hkVector4 middle(Around(240), Around(10), Around(240));
        const auto Place = [&](float f) { return hkVector4(middle.x + Around(f), middle.y + Around(f), middle.z + Around(f)); };
        const uint32_t count = 1 + random.GetRand(mesh % 3 ? 600u : 12u);
        std::vector<ZeroVector3> corners;
        std::vector<unsigned short> indices;
        for (uint32_t i = 0; i < count; i++) {
            const hkVector4 at = Place(20);
            for (int k = 0; k < 3; k++) {
                // Half of them walls and floors: a box without a thickness
                hkVector4 corner = at + hkVector4(Around(3), Around(3), Around(3));
                if (i & 1)
                    corner[static_cast<int>(i >> 1) % 3] = at[static_cast<int>(i >> 1) % 3];
                corners.push_back({corner.x, corner.y, corner.z});
                indices.push_back(static_cast<unsigned short>(corners.size() - 1));
            }
            indices.push_back(0);
        }
        hkMeshShape *child = new hkMeshShape(0.01f);
        child->addSubpart({corners.data(), static_cast<int>(corners.size()), indices.data(), static_cast<int>(count)});
        const hkMoppBvTreeShape shape(child, hkMoppBvTreeShape::LEVEL_REACH);
        child->removeReference();
        for (int round = 0; round < 6000; round++) {
            hkShapeRayCastInput in;
            in.m_from = Place(40);
            in.m_to = Place(40);
            const uint32_t what = random.GetRand(6u);
            if (what > 3) {  // in the plane of a triangle, or from a point in it: also very far, very short and nowhere
                const size_t triangle = random.GetRand(count) * 3u;
                const auto In = [&](float f) {
                    const float u = Around(f), v = Around(f);
                    const ZeroVector3 &a = corners[triangle], &b = corners[triangle + 1], &c = corners[triangle + 2];
                    return hkVector4(a.x + (b.x - a.x) * u + (c.x - a.x) * v, a.y + (b.y - a.y) * u + (c.y - a.y) * v, a.z + (b.z - a.z) * u + (c.z - a.z) * v);
                };
                in.m_from = In(random.GetRand(2u) ? 1.0f : 4.0f);
                if (what == 4)
                    in.m_to = In(4.0f);
                static constexpr float LONG[] = {0.0f, 1e-6f, 1e-3f, 1.0f, 1.0f, 1.0f, 1e3f, 1e5f};
                in.m_to = in.m_from + (in.m_to - in.m_from) * LONG[random.GetRand(8u)];
            } else if (what < 2) {  // by a corner, or by a point of an edge
                const size_t triangle = random.GetRand(count) * 3u;
                const ZeroVector3 &a = corners[triangle + random.GetRand(3u)], &b = corners[triangle + random.GetRand(3u)];
                const float along = what ? random.GetRandFloat() : 0;
                const hkVector4 past(a.x + (b.x - a.x) * along + Around(0.003f), a.y + (b.y - a.y) * along + Around(0.003f),
                        a.z + (b.z - a.z) * along + Around(0.003f));
                in.m_to = in.m_from + (past - in.m_from) * (1.0f + random.GetRandFloat());
            } else if (what == 2) {
                const hkMoppBvTreeShape::Node &node = shape.m_nodes[random.GetRand(static_cast<uint32_t>(shape.m_nodes.size()))];
                for (int i = 0; i < 3; i++) {
                    const uint32_t odd = random.GetRand(6u);
                    if (odd < 3)
                        in.m_from[i] = random.GetRand(2u) ? node.low[i] : node.high[i];
                    if (odd < 4)
                        in.m_to[i] = in.m_from[i];
                }
            }
            hkShapeRayCastOutput now, is;
            const bool hit = shape.castRay(in, now), should = FirstTriangle(shape, in, is);
            hits += should;
            grazed += should && what < 2;
            wrong += hit != should || (should && (std::memcmp(&now.m_hitFraction, &is.m_hitFraction, sizeof(float)) != 0 ||
                            std::memcmp(&now.m_normal, &is.m_normal, sizeof(float[3])) != 0 || now.m_shapeKey != is.m_shapeKey));
        }
    }
    std::printf("rays and triangles: %d hits, %d of rays past an edge, %d wrong\n", hits, grazed, wrong);
    CHECK(hits > 50000 && grazed > 40000 && wrong == 0);
}

// What is near an object, by the lists that the tree keeps and by a look at every object: while they move, come, go, change to
// another kind or another layer, and while the layers that meet change for all
static void NearLists() {
    using Tree = hkBroadPhaseTree;
    struct Object {
        hkCollidable collidable;
        hkAabb box;
        Tree::Kind kind = Tree::FIXED;
        hkNearList near;  // for a box of its own, as a phantom has it
    };
    constexpr Tree::Kind KINDS[] = {Tree::FIXED, Tree::KEYFRAMED, Tree::DYNAMIC};
    constexpr int LAYERS = 4;
    Tree tree(hkAabb(hkVector4(-100, -100, -100), hkVector4(100, 100, 100)));
    ZeroRandom random(7);
    std::vector<Object> objects(120);
    uint32_t meets[LAYERS] = {0xf, 0x7, 0xb, 0x5};
    const auto Between = [&](float a, float b) { return a + (b - a) * random.GetRandFloat(); };
    const auto Place = [&](Object &o, const hkVector4 &at) {
        const float half = Between(0.2f, 1.5f);
        o.box = hkAabb(at - hkVector4(half, half, half), at + hkVector4(half, half, half));
    };
    const auto Anywhere = [&] { return hkVector4(Between(-12, 12), Between(-2, 2), Between(-12, 12)); };
    const auto Enter = [&](Object &o) {
        o.kind = KINDS[random.GetRand(3u)];
        o.collidable.m_collisionFilterInfo = random.GetRand(uint32_t{LAYERS});
        Place(o, Anywhere());
        o.collidable.m_proxy = tree.add(o.box, &o.collidable, o.kind);
        o.near = {};
    };
    for (uint32_t i = 0; i < objects.size(); i++) {
        objects[i].collidable.m_shapeKey = i;
        Enter(objects[i]);
    }

    int found = 0, wrong = 0, met = 0, missed = 0;
    for (int round = 0; round < 4000; round++) {
        // A ray through all of them: some along an axis, or nearly so and from the side of one, where 0 times infinity comes up
        hkVector4 from = Anywhere(), dir = Anywhere() - from;
        for (int i = 0; i < 3; i++) {
            const uint32_t odd = random.GetRand(8u);
            if (odd < 2) {
                dir[i] = 0;
            } else if (odd < 4) {
                dir[i] = odd == 2 ? 1e-40f : -FLT_TRUE_MIN;
                const int at = objects[random.GetRand(static_cast<uint32_t>(objects.size()))].collidable.m_proxy;
                if (at >= 0)
                    from[i] = random.GetRand(2u) ? tree.getBox(at).m_min[i] : tree.getBox(at).m_max[i];
            }
        }
        using Way = std::vector<std::pair<float, const hkCollidable *>>;
        std::vector<std::pair<float, hkCollidable *>> way;
        tree.query(from, dir, way);
        Way asks(way.begin(), way.end()), is;
        float t;
        for (const Object &other : objects)
            if (other.collidable.m_proxy >= 0 && Enters(tree.getBox(other.collidable.m_proxy), from, dir, 1.0f, t))
                is.push_back({t, &other.collidable});
        std::ranges::sort(asks);
        std::ranges::sort(is);
        met += static_cast<int>(is.size());
        missed += asks != is;

        Object &o = objects[random.GetRand(static_cast<uint32_t>(objects.size()))];
        int &proxy = o.collidable.m_proxy;
        const uint32_t what = random.GetRand(100u);
        if (proxy < 0) {
            Enter(o);
        } else if (what < 70) {
            const hkVector4 way(Between(-0.3f, 0.3f), Between(-0.1f, 0.1f), Between(-0.3f, 0.3f));
            o.box = hkAabb(o.box.m_min + way, o.box.m_max + way);
            tree.update(proxy, o.box);
        } else if (what < 78) {
            Place(o, Anywhere());
            tree.update(proxy, o.box);
        } else if (what < 86) {
            tree.remove(proxy);
            proxy = -1;
        } else if (what < 96) {
            o.kind = KINDS[random.GetRand(3u)];
            o.collidable.m_collisionFilterInfo = random.GetRand(uint32_t{LAYERS});
            tree.changed(proxy, o.kind);
            o.near = {};  // a phantom's layer stays what it is
        } else {
            meets[random.GetRand(uint32_t{LAYERS})] ^= 1u << random.GetRand(uint32_t{LAYERS});
            tree.forgetNear();
        }

        Object &asked = objects[random.GetRand(static_cast<uint32_t>(objects.size()))];
        if (asked.collidable.m_proxy < 0)
            continue;
        const auto Wants = [&](unsigned kinds, const hkCollidable &c) {
            const Object &other = objects[c.m_shapeKey];
            return &other != &asked && (other.kind & kinds) && (meets[asked.collidable.m_collisionFilterInfo] >> c.m_collisionFilterInfo & 1);
        };
        for (bool own : {false, true}) {
            const unsigned kinds = own || asked.kind == Tree::DYNAMIC ? Tree::ANY : asked.kind == Tree::FIXED ? Tree::DYNAMIC : Tree::FIXED | Tree::DYNAMIC;
            const hkAabb box = tree.getBox(asked.collidable.m_proxy);
            std::vector<const hkCollidable *> lists, all;
            const auto Visit = [&](const hkCollidable *c) { lists.push_back(c); };
            const auto Want = [&](const hkCollidable &c) { return Wants(kinds, c); };
            if (own)
                tree.queryNear(asked.near, box, kinds, Want, Visit);
            else
                tree.queryNear(asked.collidable.m_proxy, kinds, Want, Visit);
            for (const Object &other : objects)
                if (other.collidable.m_proxy >= 0 && tree.getBox(other.collidable.m_proxy).overlaps(box) && Wants(kinds, other.collidable))
                    all.push_back(&other.collidable);
            std::ranges::sort(lists);
            found += static_cast<int>(all.size());
            wrong += lists != all;
        }
    }
    std::printf("near: %d found, %d wrong; rays: %d met, %d wrong\n", found, wrong, met, missed);
    CHECK(found > 4000 && wrong == 0 && met > 4000 && missed == 0);
}

struct Counter : hkCollisionListener {
    void contactPointAddedCallback(hkContactPointAddedEvent &) override { count++; }
    int count = 0;
};

// Two boxes in a world of their own, put into each other again and again
struct Couple : Scene {
    Couple() {
        world->setGravity(hkVector4());
        world->addCollisionListener(&counter);
        for (int i = 0; i < 2; i++)
            boxes[i] = Add(new hkBoxShape(hkVector4(0.5f, 0.5f, 0.5f), 0.01f), hkVector4(static_cast<float>(i * 10), 0, 0), 1, {}, 0.5f, i + 1u);
    }
    bool Meet(const hkMotion::MotionType (&kinds)[2], bool layers) {
        boxes[1]->setPosition(hkVector4(10, 0, 0));
        for (int i = 0; i < 2; i++)
            boxes[i]->setMotionType(kinds[i]);
        if (layers)
            world->getCollisionFilter()->enableCollisionsBetween(1, 2);
        else
            world->getCollisionFilter()->disableCollisionsBetween(1, 2);
        world->stepDeltaTime(DT);
        counter.count = 0;
        boxes[0]->setPosition(hkVector4());
        boxes[1]->setPosition(hkVector4(0.4f, 0.9f, 0.1f));
        world->stepDeltaTime(DT);
        return counter.count > 0;
    }
    Counter counter;
    hkRigidBody *boxes[2];
};

struct Below : hkBroadPhaseBorder {
    void maxPositionExceededCallback(hkEntity *pEntity) override {
        hkRigidBody *body = static_cast<hkRigidBody *>(pEntity);
        body->setPosition(hkVector4(0, -20, 0));
        body->setMotionType(hkMotion::MOTION_FIXED);
        CHECK(body->getPosition().y == -20 && !body->isFixed());
    }
};

// What leaves the world is put below it and held there, before the contacts of the same step are looked for
static void OutOfTheWorld() {
    Scene s;
    Counter counter;
    s.world->setBroadPhaseBorder(new Below);
    s.world->addCollisionListener(&counter);
    s.Add(new hkBoxShape(hkVector4(1, 1, 1), 0.01f), hkVector4(0, -20.8f, 0), 0);
    hkRigidBody *ball = s.Add(new hkSphereShape(0.5f), hkVector4(0, 248, 0), 1);
    ball->setLinearVelocity(hkVector4(0, 100, 0));
    s.Step(0.2f);
    CHECK(ball->isFixed() && ball->getPosition().y == -20 && counter.count == 0 && s.world->isWhole());
}

// What they were before doesn't matter: free, moved by an animation or fixed, their layers meet or not
static void KindOfMotion() {
    constexpr hkMotion::MotionType KINDS[] = {hkMotion::MOTION_BOX_INERTIA, hkMotion::MOTION_KEYFRAMED, hkMotion::MOTION_FIXED};
    Couple old;
    ZeroRandom random(3);
    int met = 0;
    for (int i = 0; i < 300; i++) {
        const hkMotion::MotionType kinds[2] = {KINDS[random.GetRand(3u)], KINDS[random.GetRand(3u)]};
        const bool layers = random.GetRand(4u) != 0;
        Couple young;
        const bool expected = young.Meet(kinds, layers);
        CHECK(old.Meet(kinds, layers) == expected);
        CHECK(!expected || (layers && (kinds[0] == KINDS[0] || kinds[1] == KINDS[0] || kinds[0] != kinds[1])));
        met += expected;
    }
    CHECK(met > 80 && met < 280);
}

// Bricks, balls and capsules thrown on a heap
// Hulls at random against the slow way: the widest gap along every normal and every cross product of edges
// The slow way: every corner over every face, every edge against every edge. Only of two that are apart
static float Distance(const hkPolytope &a, const hkTransform &ta, const hkPolytope &b, const hkTransform &tb) {
    float best = FLT_MAX;
    const hkPolytope *p[2] = {&a, &b};
    const hkTransform *t[2] = {&ta, &tb};
    const auto At = [&](int s, int face, int i) {
        const auto &f = p[s]->faces[face];
        return t[s]->transform(p[s]->verts[p[s]->loop[f.first + i % f.count]]);
    };
    for (int s = 0; s < 2; s++)
        for (int face = 0; face < p[s]->nFaces; face++) {
            const hkVector4 n = t[s]->m_rotation * p[s]->faces[face].plane;
            for (int k = 0; k < p[!s]->nVerts; k++) {
                const hkVector4 v = t[!s]->transform(p[!s]->verts[k]);
                bool over = true;
                for (int i = 0; i < p[s]->faces[face].count && over; i++)
                    over = (At(s, face, i + 1) - At(s, face, i)).cross(v - At(s, face, i)).dot3(n) >= 0;
                if (over)
                    best = std::min(best, std::fabs(n.dot3(v - At(s, face, 0))));
            }
        }
    for (int f = 0; f < a.nFaces; f++)
        for (int i = 0; i < a.faces[f].count; i++)
            for (int g = 0; g < b.nFaces; g++)
                for (int k = 0; k < b.faces[g].count; k++) {
                    const hkVector4 o = At(0, f, i), u = At(0, f, i + 1) - o, q = At(1, g, k), v = At(1, g, k + 1) - q, w = o - q;
                    const float uu = u.dot3(u), uv = u.dot3(v), vv = v.dot3(v), uw = u.dot3(w), vw = v.dot3(w), det = uu * vv - uv * uv;
                    const auto Try = [&](float x, float y) { best = std::min(best, (w + u * x - v * y).length3()); };
                    const auto Unit = [](float x) { return std::clamp(x, 0.0f, 1.0f); };
                    if (det > 1e-6f * uu * vv) {
                        const float x = (uv * vw - vv * uw) / det, y = (uu * vw - uv * uw) / det;
                        if (x >= 0 && x <= 1 && y >= 0 && y <= 1)
                            Try(x, y);
                    }
                    Try(0, Unit(vw / vv));
                    Try(1, Unit((vw + uv) / vv));
                    Try(Unit(-uw / uu), 0);
                    Try(Unit((uv - uw) / uu), 1);
                }
    return best;
}

static void Contacts() {
    ZeroRandom rand(7);
    double ms = 0;
    int touching = 0, wrong = 0;
    float off = 0;
    const auto Hull = [&](int corners) {
        std::vector<ZeroVector3> v;
        while (int(v.size()) < corners) {
            hkVector4 p(rand.GetRandCentered(), rand.GetRandCentered(), rand.GetRandCentered());
            if (p.normalize3() > 0.01f)
                v.push_back(p.zero3());
        }
        return new hkConvexVerticesShape(v.data(), corners, {}, 0);
    };
    for (int n = 0; n < 400; n++) {
        const hkConvexShape *shapes[2] = {Hull(8 + n % 40),
                n % 4 ? static_cast<hkConvexShape *>(Hull(6 + n % 17)) : new hkTriangleShape({-3, 0, -2}, {0, 0, 4}, {3, 0.2f, -2}, 0)};
        hkVector4 axis(rand.GetRandCentered(), rand.GetRandCentered(), rand.GetRandCentered());
        axis.normalize3();
        const float half = rand.GetRandFloat() * 3;
        axis = axis * std::sin(half);
        const hkTransform ta(hkRotation(hkQuaternion(axis.x, axis.y, axis.z, std::cos(half))),
                hkVector4(rand.GetRandCentered(), rand.GetRandCentered(), rand.GetRandCentered()) * 2.2f), tb;
        const hkPolytope a = shapes[0]->getPolytope(), b = shapes[1]->getPolytope();
        const auto Gap = [&](const hkVector4 &d) {
            float low = FLT_MAX, high = -FLT_MAX;
            for (int i = 0; i < a.nVerts; i++)
                low = std::min(low, d.dot3(ta.transform(a.verts[i])));
            for (int i = 0; i < b.nVerts; i++)
                high = std::max(high, d.dot3(b.verts[i]));
            return low - high;
        };
        float best = -FLT_MAX;
        for (int i = 0; i < a.nFaces; i++)
            best = std::max(best, Gap(-(ta.m_rotation * a.faces[i].plane)));
        for (int i = 0; i < b.nFaces; i++)
            best = std::max(best, Gap(b.faces[i].plane));
        for (int i = 0; i < a.nEdges; i++)
            for (int k = 0; k < b.nEdges; k++) {
                hkVector4 d = (ta.m_rotation * a.edges[i]).cross(b.edges[k]);
                if (d.normalize3() > 0.01f)
                    best = std::max({best, Gap(d), Gap(-d)});
            }
        const float distance = best > 0 ? Distance(a, ta, b, tb) : best;
        hkNearest now;
        const auto start = std::chrono::steady_clock::now();
        hkFindNearest(a, ta, b, tb, now);
        ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        touching += distance < 0;
        if (distance < 0)
            off = std::max(off, std::fabs(now.normal.w - distance));
        // The point is on B, and the feature leads to the same place again
        hkVector4 position, normal;
        const hkVector4 way(now.normal.x, now.normal.y, now.normal.z);
        const bool same = hkFollowFeature(now.feature, a, ta, b, tb, now.normal, 0.05f, position, normal);
        const bool followed = same && Near((position - now.position).length3(), 0, 1e-3f) && Near(normal.w, now.normal.w, 1e-3f);
        if (!Near(now.normal.w, distance, 1e-3f) || !Near(way.length3(), 1, 1e-4f) || !Near(Gap(way), distance, 2e-3f) ||
                (distance < 0.04f && !followed)) {
            if (wrong++ < 5)
                std::printf("contact %d: %.5f along a gap of %.5f, should be %.5f; %d + %d corners, followed %d %.5f\n", n, now.normal.w,
                        Gap(way), distance, now.feature.a, now.feature.b, same, normal.w);
        }
        // From another feature it comes to the same distance
        hkNearest again;
        again.feature = {1, 1, {uint16_t(n % a.nVerts), uint16_t(n % b.nVerts)}};
        hkFindNearest(a, ta, b, tb, again);
        if (!Near(again.normal.w, distance, 1e-3f))
            wrong++;
        for (const hkConvexShape *shape : shapes)
            shape->removeReference();
    }
    std::printf("contacts: %d of 400 pairs touch, %d wrong, the way out off by up to %.2f mm, %.1f us each\n", touching, wrong, off * 1000,
            ms * 1000 / 400);
    CHECK(wrong == 0 && touching > 100 && off < 0.00011f);
}

// Which of several corners that are as far counts
static void Corners() {
    const auto farthest = [](const hkConvexShape &shape, const hkVector4 &way) {
        const hkPolytope p = shape.getPolytope();
        return hkCornersOf{p.verts, p.verts, p.nVerts, nullptr, p.box}.farthest(way);
    };
    const hkBoxShape box({1, 2, 3}, 0);
    CHECK(farthest(box, {0, 0, 0}) == 0 && farthest(box, {-1, 0, 0}) == 1 && farthest(box, {0, -1, 0}) == 2 && farthest(box, {1, 1, -1}) == 4);
    const hkTriangleShape triangle({0, 0, 0}, {1, 0, 0}, {0, 0, 1}, 0);
    CHECK(farthest(triangle, {0, 1, 0}) == 1 && farthest(triangle, {-1, 0, 0}) == 2 && farthest(triangle, {-1, 0, -1}) == 0);
    const hkCapsuleShape capsule({0, 0, 0}, {0, 1, 0}, 0.1f);
    CHECK(farthest(capsule, {1, 0, 0}) == 1 && farthest(capsule, {0, -1, 0}) == 0);
    // Of one four the last, of several fours the first
    const std::vector<hkVector4> corners{{0, 1, 0}, {1, 1, 0}, {0, 0, 0}, {1, 0, 0}, {0, 1, 1}, {1, 1, 1}};
    const hkCornersOf hull{corners.data(), corners.data(), 6, nullptr, false};
    CHECK(hull.farthest({0, 1, 0}) == 1 && hull.farthest({1, 0, 0}) == 3 && hull.farthest({0, 0, 1}) == 5);
}

// The nearest of a capsule's points on a triangle, against the general way; the others are no nearer and really lie there
static void Capsules() {
    ZeroRandom rand(23);
    int touching = 0, through = 0, wrong = 0;
    for (int n = 0; n < 4000; n++) {
        const auto Point = [&](float size) {
            return hkVector4(rand.GetRandCentered(), rand.GetRandCentered(), rand.GetRandCentered()) * size;
        };
        const hkVector4 middle = Point(1), half = Point(n % 3 ? 0.4f : 0.04f), corners[3] = {Point(1), Point(1), Point(1)};
        const hkVector4 ends[2] = {middle - half, middle + half};
        const float radius = 0.07f;
        hkCapsulePoint points[3];
        hkCapsuleOnTriangle(ends, radius, corners, 0, hkTriangleMeasures(corners), points);
        hkCapsuleShape capsule(ends[0], ends[1], radius);
        hkTriangleShape triangle(corners[0], corners[1], corners[2], 0);
        hkNearest nearest;
        hkFindNearest(capsule.getPolytope(), hkTransform(), triangle.getPolytope(), hkTransform(), nearest);
        float best = FLT_MAX;
        for (const hkCapsulePoint &p : points) {
            best = std::min(best, p.normal.w);
            if (p.normal.w < 1 && !Near(p.normal.length3(), 1, 1e-3f))
                wrong++;
        }
        if (nearest.normal.w < -radius + 1e-4f) {
            through++;  // the axis itself: the way out may be another one
            if (best > -radius + 1e-3f && wrong++ < 5)
                std::printf("capsule %d: %.5f, should be under %.5f\n", n, best, -radius);
            continue;
        }
        touching += best < 0;
        // (Farther away it may miss the nearest edge; contacts begin at 0.03)
        const bool same = nearest.normal.w < 0.05f ? Near(best, nearest.normal.w, 1e-3f) : best > nearest.normal.w - 1e-3f;
        if (!same && wrong++ < 5)
            std::printf("capsule %d: %.5f, should be %.5f\n", n, best, nearest.normal.w);
    }
    std::printf("capsules: %d of 4000 touch, %d more go through, %d wrong\n", touching, through, wrong);
    CHECK(wrong == 0 && touching > 100 && through > 50);
}

// A body that is the same all around keeps its spin while it turns, whatever its shape
static void Spin() {
    Scene s;
    hkVector4 half(0.5f, 0.5f, 0.5f);
    hkRigidBody *body = s.Add(new hkBoxShape(half, 0), hkVector4(0, 100, 0), 1);
    body->setMotionType(hkMotion::MOTION_SPHERE_INERTIA, HK_ENTITY_ACTIVATION_DO_ACTIVATE);
    const hkVector4 spin(3, 1, -2);
    body->setAngularVelocity(spin);
    s.world->stepDeltaTime(DT);
    const float left = 1 - DT * body->m_motion.m_angularDamping;
    CHECK((body->getAngularVelocity() - spin * left).length3() < 1e-3f);
}

// A ball on its way to a hull, against the same way in small steps
static void BallCast() {
    ZeroRandom rand(11);
    int hit = 0, wrong = 0;
    for (int n = 0; n < 400; n++) {
        std::vector<ZeroVector3> v;
        while (int(v.size()) < 6 + n % 20) {
            hkVector4 p(rand.GetRandCentered(), rand.GetRandCentered(), rand.GetRandCentered());
            if (p.normalize3() > 0.01f)
                v.push_back(p.zero3());
        }
        const hkConvexShape *shape = n % 4 ? static_cast<hkConvexShape *>(new hkConvexVerticesShape(v.data(), int(v.size()), {}, 0))
                                           : new hkTriangleShape({-1.5f, 0, -1}, {0, 0, 2}, {1.5f, 0.1f, -1}, 0);
        const hkPolytope b = shape->getPolytope();
        const auto Point = [&](float size) {
            hkVector4 p(rand.GetRandCentered(), rand.GetRandCentered(), rand.GetRandCentered());
            p.normalize3();
            return p * size;
        };
        const hkVector4 from = Point(3), to = Point(rand.GetRandFloat() * 3);
        const float radius = 0.06f + rand.GetRandFloat() * 0.3f;
        // The distance of a point from the hull: a tiny ball that only just reaches it
        hkSphereShape ball(radius);
        float fraction = 1, slow = 1;
        hkVector4 normal, position;
        const bool found = hkCastSphereConvex(from, to, radius, b, hkTransform(), fraction, normal, position);
        const hkPolytope a = ball.getPolytope();
        for (int i = 0; i <= 3000 && slow == 1; i++) {
            const float t = float(i) / 3000;
            hkNearest now;
            hkFindNearest(a, hkTransform(hkRotation(), from + (to - from) * t), b, hkTransform(), now);
            if (now.normal.w <= 0)
                slow = t;
        }
        hit += found;
        const bool grazing = !found && slow < 1 ? false : true;
        if ((found && !Near(fraction, slow, 0.01f)) || !grazing) {
            if (wrong++ < 5)
                std::printf("cast %d: %d at %.4f, in steps %.4f\n", n, found, fraction, slow);
        }
        if (found && normal.dot3(to - from) > 1e-3f)
            wrong++;
        shape->removeReference();
    }
    std::printf("ball: %d of 400 ways hit, %d wrong\n", hit, wrong);
    CHECK(wrong <= 4 && hit > 80);  // a ball that only grazes
}

// How many bodies of two worlds aren't the same to the bit
static int CountOthers(const Scene &one, const Scene &two) {
    int other = 0;
    for (size_t i = 0; i < one.world->m_entities.size(); i++) {
        const hkMotion &a = one.world->m_entities[i]->m_motion, &b = two.world->m_entities[i]->m_motion;
        other += std::memcmp(&a.m_transform, &b.m_transform, sizeof a.m_transform) != 0 ||
                 std::memcmp(&a.m_linearVelocity, &b.m_linearVelocity, sizeof a.m_linearVelocity) != 0 ||
                 std::memcmp(&a.m_angularVelocity, &b.m_angularVelocity, sizeof a.m_angularVelocity) != 0;
    }
    return other;
}

// Chains, stacks and a body that is moved through them: the same to the bit when another thread solves islands as well
static void IslandsBeside() {
    struct Many : Scene {
        Many() {
            Add(Floor(), hkVector4(), 0, {}, 0.6f);
            for (int chain = 0; chain < 6; chain++) {
                hkRigidBody *last = nullptr;
                for (int i = 0; i < 9; i++) {
                    const float x = static_cast<float>(i) * 0.5f - 2;
                    hkRigidBody *link = Add(new hkCapsuleShape(hkVector4(-0.2f, 0, 0), hkVector4(0.2f, 0, 0), 0.08f),
                            hkVector4(x, 1.5f + static_cast<float>(chain % 3), static_cast<float>(chain) * 1.5f), 2 + static_cast<float>(i % 3));
                    if (last) {
                        auto *pin = new hkBallAndSocketConstraintData();
                        pin->setInBodySpace(hkVector4(0.25f, 0, 0), hkVector4(-0.25f, 0, 0));
                        auto *joint = new hkConstraintInstance(last, link, pin);
                        pin->removeReference();
                        world->addConstraint(joint);
                        joint->removeReference();
                    }
                    last = link;
                }
            }
            for (int i = 0; i < 12; i++)
                Add(new hkBoxShape(hkVector4(0.3f, 0.3f, 0.3f), 0.01f),
                        hkVector4(-4 - static_cast<float>(i / 4), 0.35f + static_cast<float>(i % 4) * 0.65f, static_cast<float>(i / 4) * 2), 5);
            mover = Add(new hkBoxShape(hkVector4(0.3f, 0.5f, 0.4f), 0.01f), hkVector4(-6, 0.6f, 0), 20);
            mover->setMotionType(hkMotion::MOTION_KEYFRAMED, HK_ENTITY_ACTIVATION_DO_ACTIVATE);
        }
        hkRigidBody *mover;
    };
    Many alone, together;
    Beside beside;
    together.world->m_beside = &beside;
    int other = 0;
    for (int step = 0; step < 900 && !other; step++) {
        for (Many *s : {&alone, &together}) {
            const float t = static_cast<float>(step) * DT;
            s->mover->setLinearVelocity(hkVector4(2 * std::cos(t), 0, 1.5f));
            s->mover->setAngularVelocity(hkVector4(0, 1, 0));
            s->world->stepDeltaTime(DT);
        }
        other = CountOthers(alone, together);
        if (other)
            std::printf("islands: %d bodies are other ones in step %d\n", other, step);
    }
    CHECK(!other);
}

// Men who walk and stand among things that fall, sleep and are thrown at them, some die and get up again, with rays and changes
// from outside and from inside of a step. The bodies of a man alive are stepped only when somebody looks: the same to the bit as if
// they had gone through each step
struct Crowd : Scene, hkCollisionListener, hkWorldPostSimulationListener, hkPhantomOverlapListener {
    static constexpr int MEN = 14, BONES = 7;
    static constexpr float FRAME = DT * 4;

    explicit Crowd(bool bLeavesOut, uint32_t seed) : random(seed) {
        world->m_leavesOut = bLeavesOut;
        hkGroupFilter &filter = *world->getCollisionFilter();
        for (int layer : {1, 2, 6, 7, 10, 16, 17})
            filter.disableCollisionsBetween(6, layer);
        world->addCollisionListener(this);
        world->addWorldPostSimulationListener(this);
        world->setBroadPhaseBorder(new Edge(*this));
        Add(Floor(), hkVector4(), 0, {}, 0.6f);
        for (int man = 0; man < MEN; man++)
            for (int bone = 0; bone < BONES; bone++) {
                hkRigidBody *p = Add(new hkCapsuleShape(hkVector4(0, -0.12f, 0), hkVector4(0, 0.12f, 0.02f), 0.06f + 0.01f * static_cast<float>(bone)),
                        Place(man, bone, 0), 4, {}, 0.5f, hkGroupFilter::calcFilterInfo(6, man + 1));
                p->setMotionType(hkMotion::MOTION_KEYFRAMED);
                bones[man][bone] = p;
            }
        for (int i = 0; i < 10; i++)
            props.push_back(Add(new hkBoxShape(hkVector4(0.5f, 1, 0.2f), 0.01f), Anywhere(1), 0, Turn(hkVector4(0, 1, 0), Between(-3, 3)), 0.5f, i % 2 ? 17 : 1));
        for (int i = 0; i < 24; i++)
            Throw(false);
        hkSphereShape *sphere = new hkSphereShape(0.9f);
        ball = new hkSimpleShapePhantom(sphere, hkTransform(), 14);
        sphere->removeReference();
        volume = new hkAabbPhantom(hkAabb(hkVector4(-3, 0, -3), hkVector4(2, 2, 2)), 14);
        volume->addPhantomOverlapListener(this);
        world->addPhantom(ball);
        world->addPhantom(volume);
    }
    ~Crowd() override {
        ball->removeReference();
        volume->removeReference();
    }
    void collidableAddedCallback(const hkCollidableAddedEvent &event) override { Tell(event.m_collidable->m_owner->m_uid), came++; }
    void collidableRemovedCallback(const hkCollidableRemovedEvent &event) override { Tell(event.m_collidable->m_owner->m_uid * 3); }
    struct Edge : hkBroadPhaseBorder {
        explicit Edge(Crowd &c) : crowd(c) {}
        void maxPositionExceededCallback(hkEntity *pEntity) override {
            crowd.Tell(pEntity->m_uid * 7);
            crowd.beyond++;
        }
        Crowd &crowd;
    };
    void contactPointAddedCallback(hkContactPointAddedEvent &event) override {
        const uint32_t a = Uid(event.m_bodyA), b = Uid(event.m_bodyB);
        Tell(a), Tell(b);
        met += Layer(event.m_bodyA) == 6 || Layer(event.m_bodyB) == 6;
        switch (random.GetRand(12u)) {
        case 0: Ray(); break;
        case 1: AnyBone()->setLinearVelocity(hkVector4(Between(-1, 1), 0, Between(-1, 1))); break;
        case 2: AnyBone()->setPosition(Anywhere(1)); break;
        case 3: Throw(true); break;
        case 4: props[random.GetRand(static_cast<uint32_t>(props.size()))]->setPosition(Anywhere(1)); break;
        }
    }
    // The world is open here: all of this happens at once, between two steps of a frame
    void postSimulationCallback(hkWorld *, const hkStepInfo &) override {
        for (const hkEntity *p : world->m_entities)
            apart += p->m_apart;
        // Who asks for a list that was left out gets it as it is now. (Only one of the two worlds has such)
        if (frame % 7 == 3 && ball->m_overlapsDue) {
            const std::vector<hkCollidable *> then = ball->m_overlappingCollidables, now = ball->getOverlappingCollidables();
            world->updateOverlaps(ball);
            CHECK(now == ball->m_overlappingCollidables);
            late += now != then;
        }
        hkRigidBody *const bone = AnyBone();
        switch (random.GetRand(120u)) {
        case 0: case 1: case 2: Ray(); break;
        case 3: Throw(true); break;
        case 4:
            for (hkRigidBody *p : bones[random.GetRand(uint32_t{MEN})]) {
                p->m_collidable.m_collisionFilterInfo ^= 1;  // layer 7, which meets other ones, and back
                world->updateCollisionFilterOnEntity(p);
            }
            break;
        case 5:
            bone->addReference();
            world->removeEntity(bone);
            world->addEntity(bone);
            bone->removeReference();
            break;
        case 6: Die(static_cast<int>(random.GetRand(uint32_t{MEN}))); break;
        case 7:
            if (!things.empty() && things.back()->m_constraints.empty())
                Join(things.back(), bone);
            break;
        case 8:
            if (!things.empty() && !things.back()->m_constraints.empty())
                world->removeConstraint(things.back()->m_constraints.back());
            break;
        case 9: Tell(std::bit_cast<uint32_t>(bone->getPosition().x)); break;
        case 10: bone->setMotionType(bone->isFixedOrKeyframed() ? hkMotion::MOTION_BOX_INERTIA : hkMotion::MOTION_KEYFRAMED); break;
        case 11: bone->setTransform(props[0]->getTransform()); break;
        case 12: bone->setPositionAndRotation(Anywhere(1), props[1]->getRotation()); break;
        case 13: bone->applyLinearImpulse(hkVector4(0, 1, 0)); break;
        }
    }
    void Die(int man) {
        if (dead[man])
            return;
        dead[man] = 40;
        for (int bone = 0; bone < BONES; bone++) {
            bones[man][bone]->setMotionType(hkMotion::MOTION_BOX_INERTIA);
            if (bone)
                Join(bones[man][bone - 1], bones[man][bone]);
        }
    }

    void Frame() {
        if (!random.GetRand(20u)) {
            constexpr int LAYERS[][2] = {{6, 1}, {1, 1}, {3, 17}, {5, 17}, {9, 1}};
            const auto &[a, b] = LAYERS[random.GetRand(uint32_t{std::size(LAYERS)})];
            std::invoke(random.GetRand(2u) ? &hkGroupFilter::enableCollisionsBetween : &hkGroupFilter::disableCollisionsBetween,
                    world->getCollisionFilter(), a, b);
        }
        for (int man = 0; man < MEN; man++) {
            if (dead[man] && !--dead[man])
                for (hkRigidBody *p : bones[man]) {
                    while (!p->m_constraints.empty())
                        world->removeConstraint(p->m_constraints.back());
                    p->setMotionType(hkMotion::MOTION_KEYFRAMED);
                }
            if (dead[man])
                continue;
            if (!random.GetRand(400u) && frame > 20) {
                Die(man);
                continue;
            }
            for (int bone = 0; bone < BONES; bone++)
                hkKeyFrameUtility::applyHardKeyFrame(Place(man, bone, frame), Way(man, bone, frame), 1 / FRAME, bones[man][bone]);
        }
        if (!random.GetRand(4u))
            Throw(true);
        if (!random.GetRand(10u) && things.size() > 40) {
            const size_t i = random.GetRand(static_cast<uint32_t>(things.size()));
            world->removeEntity(things[i]);
            things.erase(things.begin() + static_cast<std::ptrdiff_t>(i));
        }
        for (hkRigidBody *p : props) {
            if (!random.GetRand(50u))
                p->setPosition(Anywhere(1));
            p->setTransform(hkTransform(p->getTransform()));  // a prop that plays without moving
        }
        if (!random.GetRand(3u))
            ball->setTransform(AnyBone()->getTransform());
        for (int i = 0; i < 4; i++)
            world->stepDeltaTime(DT, frame % 11 == 5 ? 0 : 3 - i);
        TellOf(*ball), TellOf(*volume);
        for (const hkCollidable *o : ball->getOverlappingCollidables())
            touched += (o->m_collisionFilterInfo & 31) == 6;
        for (int i = 0; i < 3; i++)
            Ray();
        frame++;
    }

    static uint32_t Uid(const hkCdBody &body) { return static_cast<const hkEntity *>(body.getRootCollidable()->m_owner)->m_uid; }
    static uint32_t Layer(const hkCdBody &body) { return body.getRootCollidable()->m_collisionFilterInfo & 31; }
    void Tell(uint32_t what) { told = (told ^ what) * 16777619u; }
    void TellOf(const hkPhantom &phantom) {
        for (const hkCollidable *o : phantom.getOverlappingCollidables())
            Tell(o->m_owner->m_uid);
    }
    float Between(float a, float b) { return a + (b - a) * random.GetRandFloat(); }
    hkVector4 Anywhere(float height) {
        const float x = Between(-12, 12), z = Between(-12, 12);
        return hkVector4(x, height, z);
    }
    static hkQuaternion Turn(const hkVector4 &axis, float angle) {
        hkQuaternion q;
        q.setAxisAngle(axis, angle);
        return q;
    }
    hkRigidBody *AnyBone() {
        const uint32_t man = random.GetRand(uint32_t{MEN});
        return bones[man][random.GetRand(uint32_t{BONES})];
    }
    // The last one goes over the edge of the world and back, every third stands still for a while
    static hkVector4 Place(int man, int bone, int frame) {
        const float phase = static_cast<float>(man), at = static_cast<float>(man % 3 ? frame : std::min(frame, 90)) * FRAME;
        const float height = 0.3f + 0.25f * static_cast<float>(bone);
        if (man == MEN - 1)
            return hkVector4(748 + 3 * std::sin(at), height, 0);
        return hkVector4(-9 + 1.5f * static_cast<float>(man) + std::cos(at * 0.7f + phase), height, 4 * std::sin(at * 0.4f + phase));
    }
    static hkQuaternion Way(int man, int bone, int frame) {
        const float at = static_cast<float>(man % 3 ? frame : std::min(frame, 90)) * FRAME;
        return Turn(hkVector4(bone % 2 ? 1.0f : 0.0f, bone % 2 ? 0.0f : 1.0f, 0), std::sin(at * static_cast<float>(1 + bone) + static_cast<float>(man)));
    }
    void Throw(bool bAtOne) {
        if (things.size() >= 60)
            return;
        const float size = Between(0.1f, 0.4f);
        const uint32_t layers[] = {1, 3, 9, 5};
        hkShape *shape = random.GetRand(2u) ? static_cast<hkShape *>(new hkSphereShape(size)) : new hkBoxShape(hkVector4(size, size, size * 0.7f), 0.01f);
        hkRigidBody *p = Add(shape, Anywhere(Between(1, 6)), Between(1, 20), {}, 0.5f, layers[random.GetRand(4u)]);
        if (bAtOne)
            p->setLinearVelocity((AnyBone()->getPosition() - p->getPosition()) * Between(0.5f, 4));
        things.push_back(p);
    }
    void Join(hkRigidBody *a, hkRigidBody *b) {
        auto *pin = new hkBallAndSocketConstraintData();
        pin->setInBodySpace(hkVector4(0, 0.12f, 0), hkVector4(0, -0.12f, 0));
        auto *joint = new hkConstraintInstance(a, b, pin);
        pin->removeReference();
        world->addConstraint(joint);
        joint->removeReference();
    }
    void Ray() {
        hkWorldRayCastInput input;
        input.m_from = Anywhere(Between(0.1f, 3));
        input.m_to = random.GetRand(3u) ? AnyBone()->getPosition() : Anywhere(1);
        input.m_filterInfo = random.GetRand(4u) ? 14 : 1;
        hkWorldRayCastOutput output;
        world->castRay(input, output);
        rays++;
        if (!output.hasHit())
            return;
        hits += Layer(*output.m_rootCollidable) == 6;
        Tell(Uid(*output.m_rootCollidable));
        Tell(std::bit_cast<uint32_t>(output.m_hitFraction));
        for (int i = 0; i < 3; i++)
            Tell(std::bit_cast<uint32_t>(output.m_normal[i]));
    }

    ZeroRandom random;
    hkRigidBody *bones[MEN][BONES] = {};
    int dead[MEN] = {};
    std::vector<hkRigidBody *> things, props;
    uint32_t told = 2166136261u;
    hkSimpleShapePhantom *ball;  // nobody follows its list
    hkAabbPhantom *volume;
    int frame = 0, beyond = 0, met = 0, rays = 0, hits = 0, touched = 0, came = 0, late = 0;
    long apart = 0;
};

static bool AreSame(const hkEntity &a, const hkEntity &b) {
    const auto same = [](const auto &x, const auto &y) { return !std::memcmp(&x, &y, sizeof(x)); };
    const hkMotion &m = a.m_motion, &n = b.m_motion;
    if (a.m_uid != b.m_uid || m.m_type != n.m_type || !same(m.m_transform, n.m_transform) || !same(m.m_rotation, n.m_rotation) ||
            !same(m.m_centerOfMass, n.m_centerOfMass) || !same(m.m_linearVelocity, n.m_linearVelocity) ||
            !same(m.m_angularVelocity, n.m_angularVelocity) || !same(m.m_movedLinear, n.m_movedLinear) ||
            !same(m.m_movedAngular, n.m_movedAngular) || !same(a.m_quietPosition, b.m_quietPosition) ||
            !same(a.m_quietRotation, b.m_quietRotation) || a.m_nPairs != b.m_nPairs || a.m_warped != b.m_warped || !a.m_island != !b.m_island)
        return false;
    const hkSimulationIsland *i = a.m_island, *j = b.m_island;
    return !i || (i->m_active == j->m_active && i->m_wanted == j->m_wanted && i->m_place == j->m_place && same(i->m_quietChecks, j->m_quietChecks) &&
                         same(i->m_quietTime, j->m_quietTime) && i->m_entities.size() == j->m_entities.size() && i->m_track.size() == j->m_track.size());
}

static void MenApart() {
    long apart = 0;
    int met = 0, hits = 0, beyond = 0, touched = 0, came = 0, late = 0, other = 0;
    for (uint32_t seed = 1; seed <= 8 && !other; seed++) {
        Crowd through(false, seed), now(true, seed);
        for (int frame = 0; frame < 300 && !other; frame++) {
            through.Frame();
            now.Frame();
            const auto &a = through.world->m_entities, &b = now.world->m_entities;
            other = a.size() != b.size() || through.told != now.told || (frame % 16 == 0 && !now.world->isWhole());
            for (size_t i = 0; i < a.size() && !other; i++)
                if ((other = !AreSame(*a[i], *b[i])))
                    std::printf("body %u is another one\n", a[i]->m_uid);
            if (other)
                std::printf("men: seed %u differs in frame %d (%s)\n", seed, frame, through.told != now.told ? "what was told" : "the bodies");
        }
        CHECK(!through.apart);
        apart += now.apart;
        met += now.met, hits += now.hits, beyond += now.beyond, touched += now.touched, came += now.came, late += now.late;
    }
    CHECK(!other);
    std::printf("men: %ld bodies' steps apart, %d contacts with men, %d rays at them, %d times beyond the edge, %d in the ball (%d times others when asked), %d came into the volume\n",
            apart, met, hits, beyond, touched, late, came);
    CHECK(apart > 200000 && met > 5000 && hits > 2000 && beyond > 1000 && touched > 2000 && late > 20 && came > 1000);
}

// Hulls that begin deep in the ground, each over dozens of its triangles, as a car that a script has left there: the same to the
// bit when another thread searches as well
static void DeepInAMesh() {
    constexpr int SIDE = 24;
    std::vector<ZeroVector3> corners;
    std::vector<unsigned short> triangles;
    for (int z = 0; z <= SIDE; z++)
        for (int x = 0; x <= SIDE; x++) {
            const float height = 0.25f * std::sin(1.3f * static_cast<float>(x)) * std::cos(0.9f * static_cast<float>(z));
            corners.push_back({0.5f * static_cast<float>(x) - 6, height, 0.5f * static_cast<float>(z) - 6});
        }
    for (int z = 0; z < SIDE; z++)
        for (int x = 0; x < SIDE; x++) {
            const int a = z * (SIDE + 1) + x, b = a + SIDE + 1;
            for (const int i : {a, b, b + 1, 0x1000, a, b + 1, a + 1, 0x1000})
                triangles.push_back(static_cast<unsigned short>(i));
        }
    struct Hills : Scene {
        Hills(const std::vector<ZeroVector3> &ground, const std::vector<unsigned short> &sides) {
            hkMeshShape *mesh = new hkMeshShape(0.01f);
            mesh->addSubpart({ground.data(), static_cast<int>(ground.size()), sides.data(), static_cast<int>(sides.size() / 4)});
            Add(new hkMoppBvTreeShape(mesh, hkMoppBvTreeShape::LEVEL_REACH), hkVector4(), 0, {}, 0.7f);
            mesh->removeReference();
            ZeroRandom rand(11);
            for (int n = 0; n < 9; n++) {
                std::vector<ZeroVector3> hull;
                while (static_cast<int>(hull.size()) < 6 + n * 5) {
                    hkVector4 p(rand.GetRandCentered(), rand.GetRandCentered(), rand.GetRandCentered());
                    if (p.normalize3() > 0.01f)
                        hull.push_back(hkVector4(p.x * 1.2f, p.y * 0.6f, p.z * 0.8f).zero3());
                }
                hkQuaternion turned(0.05f * static_cast<float>(n % 3), 0.3f * static_cast<float>(n), 0.04f * static_cast<float>(n % 4), 1);
                turned.normalize();
                Add(new hkConvexVerticesShape(hull.data(), static_cast<int>(hull.size()), {}, 0.02f),
                        hkVector4(static_cast<float>(n % 3) * 3 - 3, -0.1f * static_cast<float>(n % 5), static_cast<float>(n / 3) * 3 - 3),
                        50 + 100 * static_cast<float>(n % 4), turned);
            }
        }
    };
    Hills alone(corners, triangles), together(corners, triangles);
    Beside beside;
    together.world->m_beside = &beside;
    int other = 0;
    for (int step = 0; step < 200 && !other; step++) {
        alone.world->stepDeltaTime(DT);
        together.world->stepDeltaTime(DT);
        other = CountOthers(alone, together);
        if (other)
            std::printf("deep in a mesh: %d bodies are other ones in step %d\n", other, step);
    }
    CHECK(!other);
}

static uint32_t Heap(bool shift) {
    std::vector<std::unique_ptr<char[]>> other;  // the addresses must not matter
    Scene s;
    s.Add(Floor(), hkVector4(), 0, {}, 0.6f);
    for (int i = 0; i < 60; i++) {
        if (shift)
            other.emplace_back(new char[size_t(64 + i * 40 % 700)]);
        const hkVector4 at((i % 4) * 0.7f, 2 + i * 0.4f, (i % 3) * 0.6f);
        hkQuaternion q(0.1f * (i % 5), 0.2f, 0.1f * (i % 7), 1);
        q.normalize();
        if (i % 3 == 0)
            s.Add(new hkBoxShape(hkVector4(0.4f, 0.2f, 0.3f), 0.01f), at, 4, q);
        else if (i % 3 == 1)
            s.Add(new hkSphereShape(0.3f), at, 3);
        else
            s.Add(new hkCapsuleShape(hkVector4(-0.3f, 0, 0), hkVector4(0.3f, 0, 0), 0.15f), at, 2, q);
    }
    s.Step(8);
    for (const hkEntity *e : s.world->m_entities)
        CHECK(e->isFixed() || (e->m_motion.m_transform.m_translation.y > 0.1f && e->m_motion.m_transform.m_translation.y < 5));
    return s.Hash();
}

int main() {
    IslandsBeside();
    DeepInAMesh();
    MenApart();
    Falling();
    Stack(false);
    Stack(true);
    Shapes();
    Slope();
    Rays();
    PastTheCorner();
    Constraints();
    Listeners();
    Contacts();
    Corners();
    Capsules();
    Spin();
    BallCast();
    FixedAndFree();
    FreedByAHit();
    RaysAndBoxes();
    TwoBoxesAtATime();
    RaysAndObjects();
    RaysAndTriangles();
    NearLists();
    KindOfMotion();
    OutOfTheWorld();
    const uint32_t hash = Heap(false);
    CHECK(hash == Heap(true));
    std::printf("heap %08x, %d failures\n", hash, failures);
    return failures != 0;
}
