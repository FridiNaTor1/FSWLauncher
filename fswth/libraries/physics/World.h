#pragma once
#include <algorithm>
#include <atomic>
#include <cfloat>
#include <functional>
#include <iterator>
#include <map>
#include <type_traits>
#include <utility>
#include <vector>

#include "engine/platform/prefetch.h"
#include "fswth/libraries/physics/Shapes.h"

namespace fswth {

class hkStepInfo {
public:
    float m_startTime = 0, m_endTime = 0, m_deltaTime = 0, m_invDeltaTime = 0;
};

enum hkEntityActivation : int { HK_ENTITY_ACTIVATION_DO_NOT_ACTIVATE, HK_ENTITY_ACTIVATION_DO_ACTIVATE };

union hkPropertyValue {
    hkPropertyValue() : m_ptr(nullptr) {}
    explicit hkPropertyValue(int i) : m_ptr(nullptr) { m_int = i; }
    explicit hkPropertyValue(float f) : m_ptr(nullptr) { m_float = f; }
    explicit hkPropertyValue(void *p) : m_ptr(p) {}

    void *m_ptr;
    int m_int;
    float m_float;
};

class hkCollidable : public hkCdBody {
public:
    uint32_t m_collisionFilterInfo = 0;
    hkWorldObject *m_owner = nullptr;
    int m_proxy = -1;  // in the world's tree
};

// Bodies and phantoms
class hkWorldObject : public hkReferencedObject {
public:
    explicit hkWorldObject(const hkShape *pShape);
    ~hkWorldObject() override;
    virtual bool isPhantom() const { return false; }
    void addProperty(uint32_t type, hkPropertyValue value);
    hkPropertyValue removeProperty(uint32_t type);
    hkPropertyValue getProperty(uint32_t type) const;  // 0 without it
    void editProperty(uint32_t type, hkPropertyValue value);
    bool hasProperty(uint32_t type) const;
    hkWorld *getWorld() const { return m_world; }
    const hkCollidable *getCollidable() const { return &m_collidable; }
    hkCollidable *getCollidable() { return &m_collidable; }

    hkWorld *m_world = nullptr;
    hkCollidable m_collidable;
    std::vector<std::pair<uint32_t, hkPropertyValue>> m_properties;
    uint32_t m_uid = 0;  // counted by the world: the order of everything in it
};

class hkMotion {
public:
    enum MotionType : int {
        MOTION_INVALID, MOTION_DYNAMIC, MOTION_SPHERE_INERTIA, MOTION_STABILIZED_SPHERE_INERTIA, MOTION_BOX_INERTIA,
        MOTION_STABILIZED_BOX_INERTIA, MOTION_KEYFRAMED, MOTION_FIXED,
    };

    float getMass() const { return m_inertiaAndMassInv.w == 0 ? 0.0f : 1.0f / m_inertiaAndMassInv.w; }
    void setMass(float mass) { m_inertiaAndMassInv.w = mass == 0 ? 0.0f : 1.0f / mass; }
    void getInertiaLocal(hkMatrix3 &out) const;
    void setInertiaLocal(const hkMatrix3 &inertia);  // only the diagonal counts
    void setCenterOfMassInLocal(const hkVector4 &com);
    void setTransform(const hkTransform &t);
    void setRotation(const hkQuaternion &q);
    hkVector4 mulInvInertia(const hkVector4 &v) const;  // in the world's axes
    hkVector4 mulInertia(const hkVector4 &v) const;
    hkVector4 getPointVelocity(const hkVector4 &p) const { return m_linearVelocity + m_angularVelocity.cross(p - m_centerOfMass); }
    // The place moves by v and w, which are the mean speeds of the step
    void integrate(float dt, hkVector4 v, hkVector4 w);

    MotionType m_type = MOTION_INVALID;
    hkTransform m_transform;
    hkQuaternion m_rotation;
    hkVector4 m_centerOfMassLocal, m_centerOfMass;
    hkVector4 m_linearVelocity, m_angularVelocity;
    hkVector4 m_movedLinear, m_movedAngular;  // the speeds the last step really moved it with
    hkVector4 m_inertiaAndMassInv;
    float m_linearDamping = 0, m_angularDamping = 0, m_maxLinearVelocity = 200, m_maxAngularVelocity = 200;
};

using hkRigidMotion = hkMotion;

class hkRigidBodyCinfo {
public:
    uint32_t m_collisionFilterInfo = 0;
    const hkShape *m_shape = nullptr;
    hkVector4 m_position;
    hkQuaternion m_rotation;
    hkVector4 m_linearVelocity, m_angularVelocity;
    hkMatrix3 m_inertiaTensor = hkMatrix3::diagonal(1, 1, 1);
    hkVector4 m_centerOfMass;
    float m_mass = 1, m_linearDamping = 0, m_angularDamping = 0.05f, m_friction = 0.5f, m_restitution = 0.4f;
    float m_maxLinearVelocity = 200, m_maxAngularVelocity = 200;
    hkMotion::MotionType m_motionType = hkMotion::MOTION_DYNAMIC;
    bool m_neverDeactivate = false;
};

struct hkContactPointMaterial {
    float m_friction = 0.5f, m_restitution = 0;
};

struct hkContactPoint {
    hkVector4 m_position;
    hkVector4 m_separatingNormal;  // from B to A; w: the distance
};

struct hkContactPointAddedEvent {
    const hkCdBody &m_bodyA, &m_bodyB;
    hkEntity *m_callbackFiredFrom;
    hkContactPoint *m_contactPoint;
    hkContactPointMaterial *m_contactPointMaterial;
    float m_projectedVelocity;  // along the normal, negative when they meet
    bool m_accept = true;
};

// The library never fires the last two: every handler of the game is empty
struct hkContactPointConfirmedEvent {};
struct hkContactPointRemovedEvent {};

class hkCollisionListener {
public:
    virtual ~hkCollisionListener() {}
    virtual void contactPointAddedCallback(hkContactPointAddedEvent &kEvent) = 0;
    virtual void contactPointConfirmedCallback(hkContactPointConfirmedEvent &kEvent) {}
    virtual void contactPointRemovedCallback(hkContactPointRemovedEvent &kEvent) {}
};

class hkEntityActivationListener {
public:
    virtual ~hkEntityActivationListener() {}
    virtual void entityDeactivatedCallback(hkEntity *pEntity) {}
    virtual void entityActivatedCallback(hkEntity *pEntity) {}
};

class hkEntityListener {
public:
    virtual ~hkEntityListener() {}
    virtual void entityAddedCallback(hkEntity *pEntity) {}
    virtual void entityRemovedCallback(hkEntity *pEntity) {}
    virtual void entityDeletedCallback(hkEntity *pEntity) {}
};

class hkAction;
class Beside;
// Bodies that overlap or hang together: they sleep and wake together. A fixed one belongs to none.
struct hkBodyPair;

struct hkSimulationIsland {
    std::vector<hkEntity *> m_entities;
    std::vector<hkBodyPair *> m_track;  // its pairs in the order they are looked at: the last one takes the place of one that goes
    std::vector<hkAction *> m_actions;
    size_t m_place = 0;     // among those awake or those asleep
    bool m_marked = false;  // m_wanted was set, since the last step
    bool m_active = false;
    bool m_wanted = false;  // what the next step makes of m_active
    bool m_splitCheckRequested = false;
    bool m_held = false;  // by a contact or a constraint, in this step
    uint8_t m_quietChecks[2] = {};  // in a row
    float m_quietTime[2] = {};
};

class hkEntity : public hkWorldObject {
public:
    explicit hkEntity(const hkShape *pShape) : hkWorldObject(pShape) {}
    ~hkEntity() override;
    bool isActive() const { return m_island && m_island->m_wanted; }
    bool isFixed() const { return m_motion.m_type == hkMotion::MOTION_FIXED; }
    bool isFixedOrKeyframed() const { return m_motion.m_type >= hkMotion::MOTION_KEYFRAMED; }
    void activate();  // with the next step
    void touch();     // before somebody else than the step changes how it moves
    int prefetch() const;
    void catchUp() const;
    // As it is by now, whether its steps were made up for or not
    const hkMotion *getMotion() const {
        if (m_apart)
            catchUp();
        return &m_motion;
    }
    hkMotion *getMotion() { return const_cast<hkMotion *>(std::as_const(*this).getMotion()); }
    void addCollisionListener(hkCollisionListener *p) { m_collisionListeners.push_back(p); }
    void removeCollisionListener(hkCollisionListener *p) { std::erase(m_collisionListeners, p); }
    void addEntityListener(hkEntityListener *p) { m_entityListeners.push_back(p); }
    void removeEntityListener(hkEntityListener *p) { std::erase(m_entityListeners, p); }
    void addEntityActivationListener(hkEntityActivationListener *p) { m_activationListeners.push_back(p); }
    void removeEntityActivationListener(hkEntityActivationListener *p) { std::erase(m_activationListeners, p); }

    hkMotion m_motion;
    std::unique_ptr<hkMotion> m_storedDynamicMotion;  // of a keyframed or fixed body that was dynamic
    float m_friction = 0.5f, m_restitution = 0.4f;
    bool m_neverDeactivate = false;
    std::vector<hkCollisionListener *> m_collisionListeners;
    std::vector<hkEntityListener *> m_entityListeners;
    std::vector<hkEntityActivationListener *> m_activationListeners;
    std::vector<hkConstraintInstance *> m_constraints;

    // Of the world: the joints and contacts that are solved with this body, in this order
    struct Held {
        hkConstraintInstance *joint;
        hkBodyPair *pair;
    };
    std::vector<Held> m_held;
    // Sleeping
    hkSimulationIsland *m_island = nullptr;
    hkVector4 m_quietPosition[2] = {{FLT_MAX, FLT_MAX, FLT_MAX}, {FLT_MAX, FLT_MAX, FLT_MAX}};
    hkQuaternion m_quietRotation[2];
    float m_radius = 0;  // half the box's diagonal and its middle's way from the centre of mass
    bool m_warped = false;  // put elsewhere since the last step
    bool m_apart = false;   // hkWorld::findApart
    int m_sweep = -1;       // its turn among the bodies that move in this step
    int m_nPairs = 0;       // how many of the world's pairs it is in
    std::pair<uint32_t, uint32_t> m_filterThen;  // its number and the table, when it was last looked at for being put elsewhere
};

class hkRigidBody : public hkEntity {
public:
    explicit hkRigidBody(const hkRigidBodyCinfo &info);
    void setMotionType(hkMotion::MotionType eType, hkEntityActivation eActivation = HK_ENTITY_ACTIVATION_DO_ACTIVATE);
    const hkMotion *getStoredDynamicMotion() const { return isFixedOrKeyframed() ? m_storedDynamicMotion.get() : nullptr; }
    const hkTransform &getTransform() const { return getMotion()->m_transform; }
    void setTransform(const hkTransform &t);
    void setPosition(const hkVector4 &p);
    void setPositionAndRotation(const hkVector4 &p, const hkQuaternion &q);
    const hkVector4 &getPosition() const { return getMotion()->m_transform.m_translation; }
    const hkQuaternion &getRotation() const { return getMotion()->m_rotation; }
    const hkVector4 &getLinearVelocity() const { return getMotion()->m_linearVelocity; }
    const hkVector4 &getAngularVelocity() const { return getMotion()->m_angularVelocity; }
    void setLinearVelocity(const hkVector4 &v);
    void setAngularVelocity(const hkVector4 &v);
    float getMass() const { return m_motion.getMass(); }
    void setMass(float mass) { m_motion.setMass(mass); }
    void setInertiaLocal(const hkMatrix3 &m) { m_motion.setInertiaLocal(m); }
    void setCenterOfMassLocal(const hkVector4 &p);
    void measure();  // m_radius, from the shape and the centre of mass
    const hkVector4 &getCenterOfMassInWorld() const { return getMotion()->m_centerOfMass; }
    // These wake the body
    void applyLinearImpulse(const hkVector4 &i);
    void applyAngularImpulse(const hkVector4 &i);
    void applyPointImpulse(const hkVector4 &i, const hkVector4 &p);
    void applyForce(float dt, const hkVector4 &f) { applyLinearImpulse(f * dt); }
    void applyForce(float dt, const hkVector4 &f, const hkVector4 &p) { applyPointImpulse(f * dt, p); }
    void applyTorque(float dt, const hkVector4 &t) { applyAngularImpulse(t * dt); }

private:
    bool isAt(const hkTransform &t) const;
    void moved();
};

// Which layers (the low 5 bits) meet. Above them: two numbers of a part inside its group, then the group.
class hkGroupFilter : public hkReferencedObject {
public:
    hkGroupFilter();
    static uint32_t calcFilterInfo(int layer, int group = 0, int part = 0, int notPart = 0) {
        return static_cast<uint32_t>(group) << 16 | notPart << 10 | part << 5 | layer;
    }
    int getNewSystemGroup() { return ++m_nextFreeSystemGroup; }
    void enableCollisionsBetween(int a, int b);
    void disableCollisionsBetween(int a, int b);
    void enableCollisionsUsingBitfield(uint32_t a, uint32_t b);
    void disableCollisionsUsingBitfield(uint32_t a, uint32_t b);
    bool isCollisionEnabled(uint32_t a, uint32_t b) const;

    int m_nextFreeSystemGroup = 0;
    uint32_t m_collisionLookupTable[32];
    uint32_t m_changes = 0;  // of the table
};

struct hkCollidableAddedEvent {
    hkPhantom *m_phantom;
    const hkCollidable *m_collidable;
    mutable bool m_accept = true;
};

struct hkCollidableRemovedEvent {
    hkPhantom *m_phantom;
    const hkCollidable *m_collidable;
    bool m_collidableWasAdded;
};

class hkPhantomOverlapListener {
public:
    virtual ~hkPhantomOverlapListener() {}
    virtual void collidableAddedCallback(const hkCollidableAddedEvent &event) = 0;
    virtual void collidableRemovedCallback(const hkCollidableRemovedEvent &event) = 0;
};

struct hkWorldRayCastInput {
    hkVector4 m_from, m_to;
    bool m_enableShapeCollectionFilter = false;
    bool m_bAnyHit = false;     // the collector only wants to know whether there is a hit
    bool m_bSkipFixed = false;  // past what never moves
    bool m_bLongWay = false;    // through the tree of all bodies and the meshes' trees of pairs, to compare
    uint32_t m_filterInfo = 0;
};

struct hkWorldRayCastOutput : hkShapeRayCastOutput {
    const hkCollidable *m_rootCollidable = nullptr;
    bool hasHit() const { return m_rootCollidable != nullptr; }
};

// What a search in the tree of boxes found around an object: all that it can meet with boxes in `box`, but for those that were put
// into the tree since each kind had `seen` insertions
struct hkNearList {
    hkAabb box;
    uint32_t seen[3] = {};
    uint32_t forgotten = 0;
    uint8_t kinds = 0;  // it was made for; 0: none yet
    std::vector<int> leaves;
};

// A volume that knows which objects touch its box
class hkPhantom : public hkWorldObject {
public:
    using hkWorldObject::hkWorldObject;
    bool isPhantom() const override { return true; }
    virtual void calcAabb(hkAabb &out) const = 0;
    // Whether somebody goes by its list in each of a frame's steps. If not, all but the last leave it until it's asked for
    virtual bool isFollowed() const { return true; }
    void addPhantomOverlapListener(hkPhantomOverlapListener *p) { getOverlappingCollidables(), m_overlapListeners.push_back(p); }
    void removePhantomOverlapListener(hkPhantomOverlapListener *p) { std::erase(m_overlapListeners, p); }
    const std::vector<hkCollidable *> &getOverlappingCollidables() const;

    std::vector<hkPhantomOverlapListener *> m_overlapListeners;
    std::vector<hkCollidable *> m_overlappingCollidables;  // by number
    bool m_overlapsDue = false;                            // they are those of an earlier step
    hkNearList m_near;
};

class hkAabbPhantom : public hkPhantom {
public:
    hkAabbPhantom(const hkAabb &aabb, uint32_t filterInfo);
    void calcAabb(hkAabb &out) const override { out = m_aabb; }
    void setAabb(const hkAabb &aabb);
    void castRay(const hkWorldRayCastInput &input, hkWorldRayCastOutput &output) const;

    hkAabb m_aabb;
};

struct hkLinearCastInput {
    hkVector4 m_to;
    float m_maxExtraPenetration = 1.1920929e-7f, m_startPointTolerance = 1.1920929e-7f;
};

// Where a moving shape (A) meets another (B); the contact's distance is the fraction of the way
struct hkCdPoint {
    hkContactPoint m_contact;
    const hkCdBody &m_cdBodyA, &m_cdBodyB;
};

class hkClosestCdPointCollector {
public:
    virtual ~hkClosestCdPointCollector() {}
    virtual void addCdPoint(const hkCdPoint &kPointInfo);
    bool hasHit() const { return m_rootCollidableB != nullptr; }

    float m_earlyOutDistance = 1.0f;
    hkContactPoint m_contact;
    const hkCollidable *m_rootCollidableB = nullptr;
    unsigned int m_shapeKeyB = HK_INVALID_SHAPE_KEY;
};

// A ball that is moved by the game and asks what is in its way. That search doesn't go by the list
class hkSimpleShapePhantom : public hkPhantom {
public:
    hkSimpleShapePhantom(const hkConvexShape *pShape, const hkTransform &t, uint32_t filterInfo);
    bool isFollowed() const override { return !m_overlapListeners.empty(); }
    void calcAabb(hkAabb &out) const override { m_collidable.m_shape->getAabb(m_transform, 0, out); }
    void setTransform(const hkTransform &t);
    void setPositionAndLinearCast(const hkVector4 &kFrom, const hkLinearCastInput &input, hkClosestCdPointCollector &collector);

    hkTransform m_transform;
};

class hkAction : public hkReferencedObject {
public:
    virtual void applyAction(const hkStepInfo &stepInfo) = 0;
    virtual void getEntities(std::vector<hkEntity *> &out) const = 0;  // it runs while one of them is awake

    hkWorld *m_world = nullptr;
    hkSimulationIsland *m_island = nullptr;  // of its first body that is not fixed
};

class hkUnaryAction : public hkAction {
public:
    explicit hkUnaryAction(hkEntity *pBody = nullptr) : m_body(pBody) {
        if (pBody)
            pBody->addReference();
    }
    ~hkUnaryAction() override {
        if (m_body)
            m_body->removeReference();
    }
    void getEntities(std::vector<hkEntity *> &out) const override { out.push_back(m_body); }

    hkEntity *m_body;
};

class hkWorldPostSimulationListener {
public:
    virtual ~hkWorldPostSimulationListener() {}
    virtual void postSimulationCallback(hkWorld *pWorld, const hkStepInfo &kStepInfo) = 0;
};

class hkBroadPhaseBorder {
public:
    virtual ~hkBroadPhaseBorder() {}
    virtual void maxPositionExceededCallback(hkEntity *pEntity) = 0;
};

class hkWorldCinfo {
public:
    hkVector4 m_gravity{0, -9.8f, 0};
    hkAabb m_broadPhaseWorldAabb{{-500, -500, -500}, {500, 500, 500}};
    float m_collisionTolerance = 0.1f, m_solverTau = 0.6f, m_solverDamp = 1.0f;
    int m_solverIterations = 4;
    hkGroupFilter *m_collisionFilter = nullptr;
    uint32_t m_apartForRays = 0;  // the layers that hardly a ray can meet: hkBroadPhaseTree::setApartForRays
};

// A balanced tree of the boxes of the world's objects. The boxes are the original's: rounded outwards to a grid of 65532
// cells over the world, which decides when two bodies count as near.
class hkBroadPhaseTree {
public:
    enum Kind : uint8_t { FIXED = 1, KEYFRAMED = 2, DYNAMIC = 4, ANY = 7 };

    explicit hkBroadPhaseTree(const hkAabb &world);
    int add(const hkAabb &box, hkCollidable *p, Kind kind);
    void remove(int proxy);
    // It meets others than before: another kind, or anything else that `wants` below goes by. Not known which: forgetNear
    void changed(int proxy, Kind kind);
    void forgetNear() { m_forgotten++; }
    // The box is kept a little larger, so that small moves change nothing. A leaf that moves stays where it is in the tree, and only
    // after many moves, or a far one, gets the best place anew: the men's bodies move at every step, hundreds of them
    void update(int proxy, const hkAabb &box);
    void query(const hkAabb &box, std::vector<hkCollidable *> &out) const;  // unsorted
    const hkAabb &getBox(int proxy) const { return m_nodes[proxy].tight; }
    const hkAabb &getBoxBefore(int proxy) const { return m_nodes[proxy].before; }  // its last update
    // The same for the box of an object, without the boxes that only touch it: what is near stays known from the last time, and only
    // objects that were put elsewhere in the tree since are looked at. `wants` is asked when one comes into the list and before
    // each visit: what it refuses at first is not looked at again until one of the two has changed.
    template <class Wants, class Visit>
    void queryNear(int proxy, unsigned kinds, Wants &&wants, Visit &&visit) {
        if (m_near.size() < m_nodes.size())
            m_near.resize(m_nodes.size());
        queryNear(m_near[proxy], m_nodes[proxy].tight, kinds, wants, visit);
    }
    template <class Wants, class Visit>
    void queryNear(hkNearList &near, const hkAabb &exact, unsigned kinds, Wants &&wants, Visit &&visit);
    void prefetch(int proxy) const {
        if (proxy >= 0)
            fsw::PrefetchAll(&m_nodes[proxy]);
    }
    void prefetchNear(int proxy) const {
        if (proxy >= 0 && proxy < static_cast<int>(m_near.size()))
            fsw::PrefetchAll(&m_near[proxy]);
    }
    // Whether one of them could get into this box while it keeps its place in the tree
    template <class Wants>
    bool couldEnter(int proxy, const hkAabb &all, unsigned kinds, Wants &&wants);
    // The objects that were put into the tree since: `wants` is asked for each until it says yes, and an unknown one counts for yes
    struct Moment {
        uint32_t inserted[3] = {}, forgotten = 0;
    };
    Moment getMoment() const { return {{m_nInserted[0], m_nInserted[1], m_nInserted[2]}, m_forgotten}; }
    template <class Wants>
    bool hasNew(const Moment &since, unsigned kinds, Wants &&wants) const;
    hkAabb snap(const hkAabb &box) const;
    void query(const hkVector4 &from, const hkVector4 &dir, std::vector<std::pair<float, hkCollidable *>> &out) const;
    // The same for a ray that can meet these layers alone (what is of others may be missing), without what is fixed if nobody wants that
    void query(const hkVector4 &from, const hkVector4 &dir, uint32_t layers, bool bFixed, std::vector<std::pair<float, hkCollidable *>> &out);
    // Rays that can meet none of these layers have places of their own to search, below. Before anything is added
    void setApartForRays(uint32_t layers);
    // Its layer is another one: `changed` does this as well
    void placeForRays(int proxy);

private:
    // The places for rays. Only a bullet can meet the parts of men, which are most of all bodies and move at every step. Without them
    // nearly all that is left is fixed: it stands in a tree of its own, and the few others lie in a row of the same nodes. Who moves goes
    // from the tree into the row. When the rays have looked there at as many fixed ones as a new tree costs, they get one
    static constexpr int32_t NOWHERE = -1, STANDS = 1 << 28;  // else its number in the row; with STANDS: in the tree

    // What a search reads of each comes first, a line of the cache for the box and one for the ways on
    struct alignas(32) Node {
        hkAabb box;
        int left = -1, right = -1, parent = -1, height = 0;
        hkCollidable *object = nullptr;
        uint8_t kind = 0;    // number of the bit
        uint8_t moves = 0;   // of a leaf, since it has this place
        bool fixedInRow = false;
        bool stale = false;  // a leaf below it has moved: settle()
        int32_t place = NOWHERE;
        hkAabb tight, before;
    };
    // The boxes above the leaves that have moved, each worked out once, by the first who searches after it
    void settle() const;
    // To the leaves below boxes that `passes`
    template <class Passes, class Leaf>
    void walk(Passes &&passes, Leaf &&leaf) const;
    // The same for a tree that isn't a leaf alone, asked for two at a time: `pass` gives bit 0 and 1
    template <class Pass, class Leaf>
    void walkPairs(Pass &&pass, Leaf &&leaf) const;
    void leavePlace(Node &n);
    void standForRays();
    void setBox(Node &n, const hkAabb &box) {
        n.box = box;
        m_bPairs &= hkPairRay::Fits(box);
    }
    template <class Wants>
    void knowNear(hkNearList &near, const hkAabb &exact, unsigned kinds, Wants &&wants);
    int allocate();
    void insertLeaf(int leaf);
    void removeLeaf(int leaf);
    void refit(int node);
    void turn(int node);

    hkVector4 m_from, m_cell, m_scale;  // of the grid
    mutable std::vector<Node> m_nodes;
    mutable std::vector<int> m_stale;  // only its memory
    std::vector<int> m_free;
    int m_root = -1;
    bool m_bPairs = hkPairRay::kThere;  // all its boxes, now and before, were fit for it
    std::vector<hkNearList> m_near;  // by proxy
    int m_inserted[3][64];           // the last leaves of each kind that were put into the tree
    uint32_t m_nInserted[3] = {};
    uint32_t m_forgotten = 0;
    uint32_t m_apartForRays = 0;
    hkWideTree m_standing;
    std::vector<hkWideTree::Node> m_row;
    int m_nRow = 0;
    int m_nRowFixed = 0;  // so many of them are fixed, or were when they came
    size_t m_nDetours = 0;
};

template <class Pass, class Leaf>
void hkBroadPhaseTree::walkPairs(Pass &&pass, Leaf &&leaf) const {
    settle();
    int few[96];
    std::vector<int> many(m_nodes[m_root].height < 95 ? 0 : m_nodes[m_root].height + 2);
    int *stack = many.empty() ? few : many.data(), top = 0;
    stack[top++] = m_root;
    while (top) {
        const Node &n = m_nodes[stack[--top]];
        const Node &a = m_nodes[n.left], &b = m_nodes[n.right];
        const unsigned in = pass(a.box, b.box);
        if (in & 1)
            a.left < 0 ? leaf(a) : void(stack[top++] = n.left);
        if (in & 2)
            b.left < 0 ? leaf(b) : void(stack[top++] = n.right);
    }
}

template <class Passes, class Leaf>
void hkBroadPhaseTree::walk(Passes &&passes, Leaf &&leaf) const {
    if (m_root < 0)
        return;
    settle();
    // One waits for each level at most
    int few[96];
    std::vector<int> many(m_nodes[m_root].height < 95 ? 0 : m_nodes[m_root].height + 2);
    int *stack = many.empty() ? few : many.data(), top = 0;
    stack[top++] = m_root;
    while (top) {
        const Node &n = m_nodes[stack[--top]];
        if (!passes(n.box))
            continue;
        if (n.left < 0) {
            leaf(n);
        } else {
            stack[top++] = n.left;
            stack[top++] = n.right;
        }
    }
}

// All that can be in this box is in the list then
template <class Wants>
void hkBroadPhaseTree::knowNear(hkNearList &near, const hkAabb &exact, unsigned kinds, Wants &&wants) {
    constexpr uint32_t kLast = std::extent_v<decltype(m_inserted), 1>;
    // (A leaf that comes back into the tree elsewhere can be in the list already)
    const auto take = [&](int i) {
        const Node &n = m_nodes[i];
        if (n.object && n.box.overlaps(near.box) && wants(*n.object) && std::ranges::find(near.leaves, i) == near.leaves.end())
            near.leaves.push_back(i);
    };
    bool known = near.kinds == kinds && near.forgotten == m_forgotten && near.box.contains(exact);
    for (int k = 0; k < 3; k++)
        known &= !(kinds >> k & 1) || m_nInserted[k] - near.seen[k] <= kLast;
    if (known) {
        for (int k = 0; k < 3; k++)
            if (kinds >> k & 1)
                for (; near.seen[k] != m_nInserted[k]; near.seen[k]++)
                    take(m_inserted[k][near.seen[k] % kLast]);
    } else {
        near.kinds = static_cast<uint8_t>(kinds);
        near.forgotten = m_forgotten;
        near.box = exact;
        near.box.expandBy(0.5f);
        std::copy(std::begin(m_nInserted), std::end(m_nInserted), near.seen);
        near.leaves.clear();
        walk([&](const hkAabb &box) { return box.overlaps(near.box); }, [&](const Node &n) {
            if (kinds >> n.kind & 1 && wants(*n.object))
                near.leaves.push_back(static_cast<int>(&n - m_nodes.data()));
        });
    }
}

template <class Wants, class Visit>
void hkBroadPhaseTree::queryNear(hkNearList &near, const hkAabb &exact, unsigned kinds, Wants &&wants, Visit &&visit) {
    knowNear(near, exact, kinds, wants);
    // A leaf of then can be free by now, or a node with children: neither has an object. And what was wanted then can have changed since
    for (int i : near.leaves)
        if (const Node &n = m_nodes[i]; n.object && n.tight.overlaps(exact) && wants(*n.object))
            visit(n.object);
}

template <class Wants>
bool hkBroadPhaseTree::couldEnter(int proxy, const hkAabb &all, unsigned kinds, Wants &&wants) {
    if (m_near.size() < m_nodes.size())
        m_near.resize(m_nodes.size());
    hkNearList &near = m_near[proxy];
    const hkAabb box = snap(all);
    knowNear(near, box, kinds, wants);
    return std::ranges::any_of(near.leaves, [&](int i) {
        const Node &n = m_nodes[i];
        return n.object && n.box.overlaps(box) && wants(*n.object);
    });
}

template <class Wants>
bool hkBroadPhaseTree::hasNew(const Moment &since, unsigned kinds, Wants &&wants) const {
    constexpr uint32_t kLast = std::extent_v<decltype(m_inserted), 1>;
    if (since.forgotten != m_forgotten)
        return true;
    for (int k = 0; k < 3; k++) {
        if (!(kinds >> k & 1))
            continue;
        if (m_nInserted[k] - since.inserted[k] > kLast)
            return true;
        for (uint32_t i = since.inserted[k]; i != m_nInserted[k]; i++)
            if (const hkCollidable *p = m_nodes[m_inserted[k][i % kLast]].object; p && wants(*p))
                return true;
    }
    return false;
}

// Where two bodies touch, as the solver has it
struct hkContact {
    hkVector4 position, normal;  // on B; from B to A, with the distance
    float impulse = 0;
    float slack = 0;  // the depth that is let be, 0 or less
    float left = 0;   // the way to the touch that the last step expected to be left
    hkContactPointMaterial material;
    bool fresh = true;
    bool second = false;  // solved together with the one before it
    int id = 0;
};

// The corners of A, then those of B, that a point lies between: a vertex, an edge or a triangle of each
struct hkFeature {
    uint8_t a = 0, b = 0;
    uint16_t v[4] = {};
    bool operator==(const hkFeature &) const = default;
};

// The touching convex parts of two bodies. Their points stay with their features. A new one comes only from a search for
// the nearest feature, and that is only made when the way the bodies went may have brought them together.
struct hkManifold {
    uint64_t key[2];
    uint32_t stamp = 0;
    hkVector4 apart;  // the direction between them, and at least how far
    hkFeature nearest;  // of the last search
    int nPoints = 0;
    struct {
        hkFeature feature;
        int id = -1;  // of the contact; -1: not decided yet
        hkVector4 position, normal;
    } points[4];  // the newest first
    int places[3] = {-1, -1, -1};  // a capsule on a triangle: the contacts at its places. Its points are made anew every step
};

// A convex part over a mesh: the triangles near it, good as long as it stays in the box
struct hkMeshOverlap {
    uint64_t key[2];
    hkAabb box;
    std::vector<unsigned int> near;
    bool seen = false;
};

// Of two bodies that meet or may, in the world. A mesh is B.
struct hkBodyPair {
    hkEntity *a, *b;       // as their parts are looked at
    bool flipped = false;  // the pair itself has b first: the solver and the listeners see it that way
    std::vector<hkManifold> manifolds;  // in the order of the parts
    std::vector<hkMeshOverlap> meshes;
    std::vector<hkContact> contacts;  // the oldest first
    int lastId = 0;
    int axis = 3;         // that the directions of the friction are made from; 3: none yet
    float slid[3] = {};  // along them, still to be taken back; kept while the bodies are apart
    float radius = 0;    // mean distance of the contacts from their middle, as it was when one came or went the last time
    bool regrouped = true;
    hkEntity *master = nullptr;  // that solves it, while they touch

    hkEntity *first() const { return flipped ? b : a; }
    hkEntity *second() const { return flipped ? a : b; }
    // A point is on the second body, its normal from there to the first
    void asPair(hkContactPoint &p) const {
        if (!flipped)
            return;
        const float distance = p.m_separatingNormal.w;
        p.m_position += p.m_separatingNormal * distance;
        p.m_separatingNormal = -p.m_separatingNormal;
        p.m_position.w = 0;
        p.m_separatingNormal.w = distance;
    }
};

struct hkNearest {
    hkFeature feature;  // where the search starts, empty for the first; then what it found
    hkVector4 position, normal;  // on b; from b to a, with the distance of the surfaces
};
// Of a triangle of a mesh, worked out ahead
struct hkMeshSearch {
    unsigned int key;
    hkNearest now;
};
void hkFindNearest(const hkPolytope &a, const hkTransform &ta, const hkPolytope &b, const hkTransform &tb, hkNearest &out);
void hkFindNearestIn(const hkPolytope &a, const hkTransform &ta, const hkPolytope &b, const hkTransform &bInA, hkNearest &out);
// Where a feature is now; false if the two left it, or are farther apart than the tolerance. apart: the direction between them
bool hkFollowFeature(const hkFeature &f, const hkPolytope &a, const hkTransform &ta, const hkPolytope &b, const hkTransform &tb,
        const hkVector4 &apart, float tolerance, hkVector4 &position, hkVector4 &normal);
// The shortest way of a out of two parts at once, as a place and a normal for each of them. false: found none
bool hkWayOutOfBoth(const hkPolytope &a, const hkTransform &ta, const hkPolytope (&b)[2], const hkTransform &tb, hkVector4 (&position)[2],
        hkVector4 (&normal)[2]);

// A capsule on a triangle has three places for points: one for each end, or the nearest and one for each end of an edge that
// lies along it. What is not in use is far away.
struct hkTriangleMeasures {
    explicit hkTriangleMeasures(const hkVector4 (&corners)[3]);
    float perLength[3], perArea, area;  // of its sides, the first opposite of the first corner; and of the parallelogram
};
struct hkCapsulePoint {
    hkVector4 position, normal;  // as in hkNearest
};
void hkCapsuleOnTriangle(const hkVector4 (&ends)[2], float radiusA, const hkVector4 (&corners)[3], float radiusB,
        const hkTriangleMeasures &m, hkCapsulePoint (&out)[3]);

// The way of a ball up to the first touch; a ball that touches already counts only if it moves in. n: from the shape;
// position: on it
bool hkCastSphereConvex(const hkVector4 &from, const hkVector4 &to, float radius, const hkPolytope &b, const hkTransform &tb,
        float &fraction, hkVector4 &n, hkVector4 &position);

// One line of the solver: the relative velocity along it is driven to the target, the way that is left over the time.
// Of a limit it is the least speed, and there is a greatest one: only what breaks them is pushed. Of a friction and of
// a motor the impulse of each part of the step has a limit.
struct hkSolverRow {
    hkVector4 linear, angularA, angularB;  // of A; B gets the opposite of the linear part
    hkVector4 invA, invB;
    hkEntity *a = nullptr, *b = nullptr;
    float invMass = 0;
    float target = 0, targetMax = 0, maxImpulse = 0;
    float tau = 0, damp = 0, share = 1;  // how much of the target, of the speed and of the push
    float recovery = 0;                  // of a motor: more to the target with each part of the step
    float *impulse = nullptr;            // of a constraint
    enum Kind : uint8_t { PLAIN, LIMIT, FRICTION, MOTOR } kind = PLAIN;
    bool movesA = false, movesB = false;  // not what is fixed or keyframed: that can have rows in several islands
    float *left = nullptr;
    hkContact *point = nullptr;
};

// The rows of all points of two bodies: one that only pushes for each point, solved two by two, and three for the
// friction at their middle: two along the plane and the turn about its normal
struct hkContactRows {
    int first = 0, nPoints = 0;
    bool friction = false;
    float maxImpulse = 0;  // of the friction in one part of the step
    float radius = 0;      // 0 without the turn
    float cross = 0;       // couples the first two rows of the friction
    float *errors = nullptr;
};

// A body that its rows move: the sum of its speeds in the parts of the step
struct hkHeldBody {
    hkMotion *motion;
    hkVector4 linear, angular;
};

// The rows of an island and the bodies they move. No two islands share any of them, so that these can be solved in any order
// and beside each other
struct hkIslandRows {
    struct Range {
        size_t first = 0, end = 0;
    } joints, contacts, contactRows, order, bodies;
    size_t size() const { return joints.end - joints.first + contactRows.end - contactRows.first; }
};

class hkWorld : public hkReferencedObject {
public:
    explicit hkWorld(const hkWorldCinfo &info);
    ~hkWorld() override;
    // While the world steps or casts, changes wait until it is done
    void addEntity(hkEntity *pEntity, hkEntityActivation eActivation = HK_ENTITY_ACTIVATION_DO_ACTIVATE);
    void removeEntity(hkEntity *pEntity);
    void addConstraint(hkConstraintInstance *pConstraint);
    void removeConstraint(hkConstraintInstance *pConstraint);
    void addAction(hkAction *pAction);
    void removeAction(hkAction *pAction);
    void addPhantom(hkPhantom *pPhantom);
    void removePhantom(hkPhantom *pPhantom);
    void setGravity(const hkVector4 &g) { m_gravity = g; }
    const hkVector4 &getGravity() const { return m_gravity; }
    void setCollisionFilter(hkGroupFilter *pFilter);
    hkGroupFilter *getCollisionFilter() const { return m_collisionFilter; }
    void setBroadPhaseBorder(hkBroadPhaseBorder *pBorder) { m_border = pBorder; }  // the world deletes it
    void updateCollisionFilterOnEntity(hkEntity *pEntity);
    void addEntityListener(hkEntityListener *p) { m_entityListeners.push_back(p); }
    void removeEntityListener(hkEntityListener *p) { std::erase(m_entityListeners, p); }
    void addEntityActivationListener(hkEntityActivationListener *p) { m_activationListeners.push_back(p); }
    void addCollisionListener(hkCollisionListener *p) { m_collisionListeners.push_back(p); }
    void removeCollisionListener(hkCollisionListener *p) { std::erase(m_collisionListeners, p); }
    void addWorldPostSimulationListener(hkWorldPostSimulationListener *p) { m_postSimulationListeners.push_back(p); }
    void removeWorldPostSimulationListener(hkWorldPostSimulationListener *p) { std::erase(m_postSimulationListeners, p); }
    void castRay(const hkWorldRayCastInput &input, hkWorldRayCastOutput &output) const;
    void castRay(const hkWorldRayCastInput &input, hkRayHitCollector &collector) const;
    // Every ray goes the long way as well, and has to end at the same place
    static bool s_bCheckRays;
    static unsigned int s_nRays, s_nWrongRays;
    // Does the ray meet this triangle of a fixed body with a mesh? Then castRay() finds something in its way too
    bool meets(const hkWorldRayCastInput &input, const hkCollidable &body, unsigned int key) const;
    // Other numbers after every change of what a ray can meet: a body moved, came or went, or counts for others than before. The
    // second one only for what is fixed. No two worlds have the same, so that answers can be kept with them
    struct RayState {
        uint64_t all, fixed;
    };
    RayState getStateForRays();
    // `nMore`: so many steps follow at once, with nothing in between that asks or changes anything
    void stepDeltaTime(float dt, int nMore = 0);
    float getCurrentTime() const { return m_currentTime; }
    bool isWhole() const;  // for tests: each pair stands once on the list of an island, that of both its bodies

    // Of the library
    void lock() { m_lockCount++; }
    void unlock();
    void moved(hkWorldObject *pObject);
    void changed(hkEntity *pEntity);  // its kind of motion or its number for the filter
    void setFixed(hkEntity *pEntity, bool bFixed, hkEntityActivation eActivation);
    void updateOverlaps(hkPhantom *pPhantom);
    void checkRay(hkWorldRayCastInput input) const;

    hkVector4 m_gravity;
    hkAabb m_worldAabb;
    float m_collisionTolerance, m_solverTau, m_solverDamp;
    int m_solverIterations;
    float m_currentTime = 33;
    int m_lockCount = 0;
    Beside *m_beside = nullptr;  // solves islands and looks for the nearest features as well, if there is one
    bool m_leavesOut = true;     // for tests: without, all is done for each body in each step
    std::vector<hkEntity *> m_entities;  // by number
    std::vector<hkConstraintInstance *> m_constraints;
    std::vector<hkAction *> m_actions;
    std::vector<hkPhantom *> m_phantoms;

private:
    friend class hkSimpleShapePhantom;
    friend class hkEntity;
    friend class hkRigidBody;
    void later(hkReferencedObject *pObject, std::function<void()> op);
    void collide(const hkStepInfo &step);
    void collidePair(hkBodyPair &pair, const hkStepInfo &step);
    struct Narrow;
    bool wants(const hkEntity *first, const hkEntity *second) const;
    hkBodyPair *findPair(const hkEntity *a, const hkEntity *b);
    void addPair(hkEntity *first, hkEntity *second);
    void untrack(hkBodyPair &pair);
    void updatePairs(const std::vector<hkEntity *> &moved, const std::vector<hkBodyPair *> &known,
            std::vector<std::pair<hkEntity *, hkEntity *>> &met);
    int addContact(hkBodyPair &pair, const hkCdBody &a, const hkCdBody &b, const hkVector4 &position, const hkVector4 &normal);
    void removeContact(hkBodyPair &pair, int id);
    void buildContact(hkBodyPair &pair, const hkStepInfo &step);
    void solve(const hkStepInfo &step);
    void solveIslands(float dt);
    void solveIsland(const hkIslandRows &island, float dt);
    static hkEntity *hold(hkEntity *a, hkEntity *b, hkConstraintInstance *pJoint, hkBodyPair *pPair);
    static void release(hkBodyPair &pair);
    void holdAgain(hkEntity *pEntity);
    // Those that are stepped and are not apart: the islands as they are sorted, the bodies by number
    const std::vector<hkSimulationIsland *> &busy();
    const std::vector<hkEntity *> &awake();
    // Keyframed bodies that are alone and can meet nothing until the announced steps are over, like those of all men alive, which
    // only rays look for. What a step does to such a body hangs on nothing else: it is made up for all of them when somebody
    // looks, at the latest at the end of the last one
    void findApart(float time);
    bool isApart(const hkEntity &entity) const;
    bool canFallAsleep(const hkSimulationIsland &island) const;
    hkAabb getReach(const hkEntity &entity) const;
    bool couldMeetApart(const hkCollidable &other) const;
    void checkApart();
    void catchUp(bool bLast = false);
    void endApart(bool bLast = false);
    uint32_t getFilterTable() const { return m_collisionFilter ? m_collisionFilter->m_changes : 0; }
    void knowFilter();                       // before the lists of what is near are used
    void changeForRays(bool bFixed);
    hkSimulationIsland &newIsland(bool bActive);
    void removeIsland(hkSimulationIsland *island);
    void sort(hkSimulationIsland &island);
    void unsort(hkSimulationIsland &island);
    void mark(hkSimulationIsland &island);
    void place(hkAction &action);
    void join(hkEntity *pEntity, hkEntityActivation eActivation);
    void leave(hkEntity *pEntity);
    void connect(hkEntity *pEntity);
    void merge(hkEntity *a, hkEntity *b);
    void setIslandActive(hkSimulationIsland &island, bool bActive);
    bool shouldDeactivate(hkSimulationIsland &island, float dt);
    void splitIslands();
    void maintainIslands(const hkStepInfo &step);

    hkGroupFilter *m_collisionFilter = nullptr;
    hkBroadPhaseBorder *m_border = nullptr;
    hkBroadPhaseTree m_tree;
    mutable std::vector<std::pair<float, hkCollidable *>> m_inTheWay;  // of a ray, only for its memory
    std::map<uint64_t, hkBodyPair> m_pairs;  // whose boxes overlap
    std::vector<std::unique_ptr<hkSimulationIsland>> m_islands;
    // Asleep, awake: the last one takes the place of one that leaves. The actions run in this order, which shows where one
    // of them pushes a body of another island.
    std::vector<hkSimulationIsland *> m_sorted[2];
    std::vector<hkSimulationIsland *> m_marked;
    std::vector<hkEntity *> m_awake, m_warped, m_swept;  // m_warped: with that mark; m_swept: with a turn
    std::vector<hkSimulationIsland *> m_busy;
    bool m_awakeKnown = false, m_busyKnown = false;
    std::vector<hkEntity *> m_apart;
    std::vector<uint32_t> m_apartInfos;           // their numbers for the filter, without those of the parts
    std::vector<std::pair<float, bool>> m_due;    // what they are behind: the time of a look for rest, or of a way
    hkBroadPhaseTree::Moment m_apartSince;
    float m_apartTime = 0;
    uint32_t m_filterChanges = 0;  // that the tree knows of
    uint32_t m_filterForRays = 0;
    RayState m_stateForRays{};
    std::vector<hkSolverRow> m_rows, m_contactRows;
    std::vector<hkContactRows> m_contacts;
    std::vector<std::pair<bool, int>> m_order;  // up to which row of the joints, or a contact
    std::vector<float> m_pushes;                // by row of the contacts
    std::vector<hkHeldBody> m_moves;
    std::vector<hkMeshSearch> m_searches;
    std::vector<hkIslandRows> m_islandRows;
    std::atomic<size_t> m_nextIsland = 0;
    std::vector<std::pair<hkReferencedObject *, std::function<void()>>> m_pending;
    std::vector<hkEntityListener *> m_entityListeners;
    std::vector<hkEntityActivationListener *> m_activationListeners;
    std::vector<hkCollisionListener *> m_collisionListeners;
    std::vector<hkWorldPostSimulationListener *> m_postSimulationListeners;
    uint32_t m_nextUid = 0, m_stamp = 0;
};

namespace hkKeyFrameUtility {
// The velocities that bring a keyframed body there in one step
void applyHardKeyFrame(const hkVector4 &position, const hkQuaternion &rotation, float invDeltaTime, hkRigidBody *pBody);
}

// Fixed steps up to the frame's time
class hkVariableTimestepper {
public:
    explicit hkVariableTimestepper(float physicsDelta = 1.0f / 60.0f) : m_physicsDelta(physicsDelta) {}

    float m_physicsDelta;
};

}  // namespace fswth
