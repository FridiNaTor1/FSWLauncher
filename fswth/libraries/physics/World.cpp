#include "fswth/libraries/physics/World.h"

#include <algorithm>
#include <bit>
#include <iterator>
#include <cfloat>
#include <cstring>
#include <functional>
#include <span>
#include <tuple>
#include <utility>

#include "engine/platform/prefetch.h"
#include "fswth/libraries/physics/Constraints.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/runtime/beside.h"

#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace fswth {

// ---- hkWorldObject

hkWorldObject::hkWorldObject(const hkShape *pShape) {
    m_collidable.m_shape = pShape;
    m_collidable.m_owner = this;
    if (pShape)
        pShape->addReference();
}

hkWorldObject::~hkWorldObject() {
    if (m_collidable.m_shape)
        m_collidable.m_shape->removeReference();
}

void hkWorldObject::addProperty(uint32_t type, hkPropertyValue value) {
    m_properties.push_back({type, value});
}

hkPropertyValue hkWorldObject::removeProperty(uint32_t type) {
    for (size_t i = 0; i < m_properties.size(); i++)
        if (m_properties[i].first == type) {
            const hkPropertyValue v = m_properties[i].second;
            m_properties.erase(m_properties.begin() + i);
            return v;
        }
    return {};
}

hkPropertyValue hkWorldObject::getProperty(uint32_t type) const {
    for (const auto &p : m_properties)
        if (p.first == type)
            return p.second;
    return {};
}

void hkWorldObject::editProperty(uint32_t type, hkPropertyValue value) {
    for (auto &p : m_properties)
        if (p.first == type)
            p.second = value;
}

bool hkWorldObject::hasProperty(uint32_t type) const {
    return std::any_of(m_properties.begin(), m_properties.end(), [&](const auto &p) { return p.first == type; });
}

const hkCollidable *hkCdBody::getRootCollidable() const {
    const hkCdBody *p = this;
    while (p->m_parent)
        p = p->m_parent;
    return static_cast<const hkCollidable *>(p);
}

// ---- hkMotion

void hkMotion::getInertiaLocal(hkMatrix3 &out) const {
    const hkVector4 &i = m_inertiaAndMassInv;
    out = hkMatrix3::diagonal(i.x == 0 ? 0 : 1.0f / i.x, i.y == 0 ? 0 : 1.0f / i.y, i.z == 0 ? 0 : 1.0f / i.z);
}

void hkMotion::setInertiaLocal(const hkMatrix3 &m) {
    float x = m.m_col0.x, y = m.m_col1.y, z = m.m_col2.z;
    if (m_type == MOTION_SPHERE_INERTIA || m_type == MOTION_STABILIZED_SPHERE_INERTIA)
        x = y = z = std::max({x, y, z});
    m_inertiaAndMassInv = {x == 0 ? 0 : 1.0f / x, y == 0 ? 0 : 1.0f / y, z == 0 ? 0 : 1.0f / z, m_inertiaAndMassInv.w};
}

void hkMotion::setCenterOfMassInLocal(const hkVector4 &com) {
    m_centerOfMassLocal = com;
    m_centerOfMass = m_transform.transform(com);
}

void hkMotion::setTransform(const hkTransform &t) {
    m_transform = t;
    m_rotation.set(t.m_rotation);
    m_rotation.normalize();
    m_centerOfMass = t.transform(m_centerOfMassLocal);
    m_movedLinear = m_movedAngular = hkVector4();
}

void hkMotion::setRotation(const hkQuaternion &q) {
    m_rotation = q;
    m_transform.m_rotation.set(q);
    m_centerOfMass = m_transform.transform(m_centerOfMassLocal);
    m_movedLinear = m_movedAngular = hkVector4();
}

hkVector4 hkMotion::mulInvInertia(const hkVector4 &v) const {
    const hkVector4 l = m_transform.m_rotation.transposed(v);
    return m_transform.m_rotation *
           hkVector4(l.x * m_inertiaAndMassInv.x, l.y * m_inertiaAndMassInv.y, l.z * m_inertiaAndMassInv.z);
}

hkVector4 hkMotion::mulInertia(const hkVector4 &v) const {
    hkMatrix3 i;
    getInertiaLocal(i);
    return m_transform.m_rotation * (i * m_transform.m_rotation.transposed(v));
}

void hkMotion::integrate(float dt, hkVector4 v, hkVector4 w) {
    auto limit = [&](hkVector4 &linear, hkVector4 &angular) {
        const float v2 = linear.lengthSquared3(), w2 = angular.lengthSquared3();
        if (v2 > m_maxLinearVelocity * m_maxLinearVelocity)
            linear *= m_maxLinearVelocity / std::sqrt(v2);
        // At most 0.9 of a half turn in a step
        const float maxAngle = std::min(m_maxAngularVelocity * dt, 0.9f) * 3.1415927f;
        if (w2 * dt * dt * 0.25f > maxAngle * maxAngle * 0.25f)
            angular *= maxAngle / (std::sqrt(w2) * dt);
    };
    limit(v, w);
    const hkVector4 spin = m_transform.m_rotation.transposed(m_angularVelocity);
    const hkVector4 from = m_centerOfMass;
    m_centerOfMass += v * dt;
    m_movedLinear = (m_centerOfMass - from) * (1 / dt);
    m_movedAngular = w;
    if (w.lengthSquared3() > 0) {
        m_rotation.addAngularVelocity(w, dt);
        m_transform.m_rotation.set(m_rotation);
    }
    m_transform.m_translation = m_centerOfMass - m_transform.m_rotation * m_centerOfMassLocal;
    if (m_type != MOTION_SPHERE_INERTIA && m_type != MOTION_STABILIZED_SPHERE_INERTIA)
        m_angularVelocity = m_transform.m_rotation * spin;  // turns with the body
}

// ---- hkEntity, hkRigidBody

hkEntity::~hkEntity() {
    for (hkEntityListener *p : std::vector(m_entityListeners))
        p->entityDeletedCallback(this);
}

void hkEntity::touch() {
    if (m_apart)
        m_world->endApart();
}

void hkEntity::catchUp() const {
    m_world->catchUp();
}

void hkEntity::activate() {
    if (!m_island || m_island->m_wanted)
        return;
    m_island->m_wanted = true;
    m_island->m_quietChecks[0] = m_island->m_quietChecks[1] = 0;
    m_world->mark(*m_island);
}

hkRigidBody::hkRigidBody(const hkRigidBodyCinfo &info) : hkEntity(info.m_shape) {
    m_collidable.m_collisionFilterInfo = info.m_collisionFilterInfo;
    m_collidable.m_motion = &m_motion.m_transform;
    m_friction = info.m_friction;
    m_restitution = info.m_restitution;
    m_neverDeactivate = info.m_neverDeactivate;
    m_motion.m_transform.m_translation = info.m_position;
    m_motion.setRotation(info.m_rotation);
    m_motion.m_linearDamping = info.m_linearDamping;
    m_motion.m_angularDamping = info.m_angularDamping;
    m_motion.m_maxLinearVelocity = info.m_maxLinearVelocity;
    m_motion.m_maxAngularVelocity = info.m_maxAngularVelocity;
    m_motion.m_type = info.m_motionType;
    if (info.m_motionType < hkMotion::MOTION_KEYFRAMED) {
        if (info.m_motionType == hkMotion::MOTION_DYNAMIC) {
            const float x = info.m_inertiaTensor.m_col0.x, y = info.m_inertiaTensor.m_col1.y, z = info.m_inertiaTensor.m_col2.z;
            m_motion.m_type = std::fabs(x - y) + std::fabs(x - z) + std::fabs(y - z) < (x + y + z) * 0.1f
                                      ? hkMotion::MOTION_SPHERE_INERTIA
                                      : hkMotion::MOTION_BOX_INERTIA;
        }
        m_motion.setMass(info.m_mass);
        m_motion.setInertiaLocal(info.m_inertiaTensor);
        m_motion.setCenterOfMassInLocal(info.m_centerOfMass);
    }
    if (info.m_motionType != hkMotion::MOTION_FIXED) {
        m_motion.m_linearVelocity = info.m_linearVelocity;
        m_motion.m_angularVelocity = info.m_angularVelocity;
    }
    measure();
}

void hkRigidBody::measure() {
    if (!m_collidable.m_shape)
        return;
    hkAabb box;
    m_collidable.m_shape->getAabb(hkTransform(), 0, box);
    m_radius = (box.m_max - box.m_min).length3() * 0.5f +
               ((box.m_max + box.m_min) * 0.5f - m_motion.m_centerOfMassLocal).length3();
}

void hkRigidBody::setCenterOfMassLocal(const hkVector4 &p) {
    touch();
    m_motion.setCenterOfMassInLocal(p);
    measure();
}

void hkRigidBody::setMotionType(hkMotion::MotionType eType, hkEntityActivation eActivation) {
    if (m_world && m_world->m_lockCount)  // a hit that frees it and what falls out of the world, in the middle of a step
        return m_world->later(this, [=, this] { setMotionType(eType, eActivation); });
    if (eType == m_motion.m_type)
        return;
    touch();
    const bool still = eType >= hkMotion::MOTION_KEYFRAMED;
    const bool wasStill = isFixedOrKeyframed(), wasFixed = isFixed();
    if (still) {
        if (!wasStill)
            m_storedDynamicMotion = std::make_unique<hkMotion>(m_motion);
        m_motion.m_inertiaAndMassInv = hkVector4();
        m_motion.m_linearDamping = m_motion.m_angularDamping = 0;
        if (eType == hkMotion::MOTION_FIXED)
            m_motion.m_linearVelocity = m_motion.m_angularVelocity = hkVector4();
    } else {
        if (wasStill) {
            if (!m_storedDynamicMotion)
                return;  // never had a mass
            hkMotion m = *m_storedDynamicMotion;
            m_storedDynamicMotion.reset();
            m.m_transform = m_motion.m_transform;
            m.m_rotation = m_motion.m_rotation;
            m.setCenterOfMassInLocal(m.m_centerOfMassLocal);
            m.m_linearVelocity = m_motion.m_linearVelocity;
            m.m_angularVelocity = m_motion.m_angularVelocity;
            m_motion = m;
        }
        if (eType == hkMotion::MOTION_DYNAMIC)
            eType = m_motion.m_type;
    }
    m_motion.m_type = eType;
    if (m_world)
        m_world->changed(this);
    if (m_world && wasFixed != isFixed())
        m_world->setFixed(this, !wasFixed, eActivation);
}

void hkRigidBody::moved() {
    if (m_world)
        m_world->moved(this);
}

// A prop that plays without moving puts its body to the same place in every step. Nothing changes by that, for the rays neither
bool hkRigidBody::isAt(const hkTransform &t) const {
    const auto same = [](const auto &a, const auto &b) { return !memcmp(&a, &b, sizeof(a)); };
    if (!isFixed() || !m_world || !m_world->m_leavesOut || m_world->m_lockCount || m_warped || m_nPairs ||
            !same(t, m_motion.m_transform) ||
            m_filterThen != std::pair(m_collidable.m_collisionFilterInfo, m_world->getFilterTable()))
        return false;
    hkMotion there = m_motion;
    there.setTransform(t);
    return same(there.m_rotation, m_motion.m_rotation) && same(there.m_centerOfMass, m_motion.m_centerOfMass) &&
           same(there.m_movedLinear, m_motion.m_movedLinear) && same(there.m_movedAngular, m_motion.m_movedAngular);
}

void hkRigidBody::setTransform(const hkTransform &t) {
    if (isAt(t))
        return;
    touch();
    m_motion.setTransform(t);
    moved();
}

void hkRigidBody::setPosition(const hkVector4 &p) {
    touch();
    m_motion.m_transform.m_translation = p;
    m_motion.setCenterOfMassInLocal(m_motion.m_centerOfMassLocal);
    m_motion.m_movedLinear = m_motion.m_movedAngular = hkVector4();
    moved();
}

void hkRigidBody::setPositionAndRotation(const hkVector4 &p, const hkQuaternion &q) {
    touch();
    m_motion.m_transform.m_translation = p;
    m_motion.setRotation(q);
    moved();
}

void hkRigidBody::setLinearVelocity(const hkVector4 &v) {
    touch();
    activate();
    if (!isFixed())
        m_motion.m_linearVelocity = v;
}

void hkRigidBody::setAngularVelocity(const hkVector4 &v) {
    touch();
    activate();
    if (!isFixed())
        m_motion.m_angularVelocity = v;
}

void hkRigidBody::applyLinearImpulse(const hkVector4 &i) {
    touch();
    activate();
    m_motion.m_linearVelocity += i * m_motion.m_inertiaAndMassInv.w;
}

void hkRigidBody::applyAngularImpulse(const hkVector4 &i) {
    touch();
    activate();
    m_motion.m_angularVelocity += m_motion.mulInvInertia(i);
}

void hkRigidBody::applyPointImpulse(const hkVector4 &i, const hkVector4 &p) {
    touch();
    applyLinearImpulse(i);
    m_motion.m_angularVelocity += m_motion.mulInvInertia((p - m_motion.m_centerOfMass).cross(i));
}

void hkKeyFrameUtility::applyHardKeyFrame(const hkVector4 &position, const hkQuaternion &rotation, float invDeltaTime,
        hkRigidBody *pBody) {
    pBody->touch();
    const hkMotion &m = *pBody->getMotion();
    hkQuaternion turn, to = rotation;
    turn.setMul(to, m.m_rotation.inverse());
    turn.normalize();
    hkVector4 axis;
    turn.getAxis(axis);
    const hkVector4 com = position + hkRotation(to) * m.m_centerOfMassLocal;
    pBody->setLinearVelocity((com - m.m_centerOfMass) * invDeltaTime);
    pBody->setAngularVelocity(axis * (turn.getAngle() * invDeltaTime));
}

// ---- hkGroupFilter

hkGroupFilter::hkGroupFilter() {
    std::fill(std::begin(m_collisionLookupTable), std::end(m_collisionLookupTable), 0xffffffffu);
}

void hkGroupFilter::enableCollisionsBetween(int a, int b) {
    m_changes++;
    m_collisionLookupTable[a] |= 1u << b;
    m_collisionLookupTable[b] |= 1u << a;
}

void hkGroupFilter::disableCollisionsBetween(int a, int b) {
    m_changes++;
    m_collisionLookupTable[a] &= ~(1u << b);
    m_collisionLookupTable[b] &= ~(1u << a);
}

void hkGroupFilter::enableCollisionsUsingBitfield(uint32_t a, uint32_t b) {
    m_changes++;
    for (int i = 0; i < 32; i++) {
        if (a >> i & 1)
            m_collisionLookupTable[i] |= b;
        if (b >> i & 1)
            m_collisionLookupTable[i] |= a;
    }
}

void hkGroupFilter::disableCollisionsUsingBitfield(uint32_t a, uint32_t b) {
    m_changes++;
    for (int i = 0; i < 32; i++) {
        if (a >> i & 1)
            m_collisionLookupTable[i] &= ~b;
        if (b >> i & 1)
            m_collisionLookupTable[i] &= ~a;
    }
}

bool hkGroupFilter::isCollisionEnabled(uint32_t a, uint32_t b) const {
    if (((a ^ b) & 0xffff0000u) || !(a & 0xffff0000u))
        return m_collisionLookupTable[a & 31] >> (b & 31) & 1;
    // Of one group: unless one's part is the other's excluded one
    return ((b >> 5 ^ a) & 0x3e0) && ((a >> 5 ^ b) & 0x3e0);
}

// ---- hkPhantom

const std::vector<hkCollidable *> &hkPhantom::getOverlappingCollidables() const {
    if (m_overlapsDue)
        m_world->updateOverlaps(const_cast<hkPhantom *>(this));
    return m_overlappingCollidables;
}

// ---- hkAabbPhantom

hkAabbPhantom::hkAabbPhantom(const hkAabb &aabb, uint32_t filterInfo) : hkPhantom(nullptr), m_aabb(aabb) {
    m_collidable.m_collisionFilterInfo = filterInfo;
}

void hkAabbPhantom::setAabb(const hkAabb &aabb) {
    m_aabb = aabb;
    if (m_world)
        m_world->moved(this);
}

namespace {
hkShapeRayCastInput Local(const hkCollidable &p, const hkWorldRayCastInput &input, const hkGroupFilter *pFilter) {
    hkShapeRayCastInput local;
    local.m_from = p.m_motion->inverseTransform(input.m_from);
    local.m_to = p.m_motion->inverseTransform(input.m_to);
    local.m_filterInfo = input.m_filterInfo;
    local.m_rayShapeCollectionFilter = input.m_enableShapeCollectionFilter ? pFilter : nullptr;
    local.m_bAnyHit = input.m_bAnyHit;
    local.m_bLongWay = input.m_bLongWay;
    return local;
}

void CastRay(const hkCollidable *p, const hkWorldRayCastInput &input, const hkGroupFilter *pFilter, hkRayHitCollector &collector) {
    if (p->m_shape)
        p->m_shape->castRayWithCollector(Local(*p, input, pFilter), *p, collector);
}

class ClosestHit final : public hkRayHitCollector {
public:
    explicit ClosestHit(hkWorldRayCastOutput &output) : m_output(output) { m_earlyOutHitFraction = output.m_hitFraction; }
    void addRayHit(const hkCdBody &cdBody, const hkShapeRayCastOutput &output) override {
        if (output.m_hitFraction >= m_earlyOutHitFraction)
            return;
        m_earlyOutHitFraction = output.m_hitFraction;
        static_cast<hkShapeRayCastOutput &>(m_output) = output;
        m_output.m_rootCollidable = cdBody.getRootCollidable();
    }

private:
    hkWorldRayCastOutput &m_output;
};

bool ByUid(const hkCollidable *a, const hkCollidable *b) {
    return a->m_owner->m_uid < b->m_owner->m_uid;
}
}  // namespace

void hkAabbPhantom::castRay(const hkWorldRayCastInput &input, hkWorldRayCastOutput &output) const {
    ClosestHit hit(output);
    for (const hkCollidable *p : getOverlappingCollidables())
        CastRay(p, input, m_world->getCollisionFilter(), hit);
}

// ---- hkSimpleShapePhantom

void hkClosestCdPointCollector::addCdPoint(const hkCdPoint &kPointInfo) {
    if (kPointInfo.m_contact.m_separatingNormal.w >= m_earlyOutDistance)
        return;
    m_earlyOutDistance = kPointInfo.m_contact.m_separatingNormal.w;
    m_contact = kPointInfo.m_contact;
    m_rootCollidableB = kPointInfo.m_cdBodyB.getRootCollidable();
    m_shapeKeyB = kPointInfo.m_cdBodyB.m_shapeKey;
}

hkSimpleShapePhantom::hkSimpleShapePhantom(const hkConvexShape *pShape, const hkTransform &t, uint32_t filterInfo)
    : hkPhantom(pShape), m_transform(t) {
    m_collidable.m_motion = &m_transform;
    m_collidable.m_collisionFilterInfo = filterInfo;
}

void hkSimpleShapePhantom::setTransform(const hkTransform &t) {
    m_transform = t;
    if (m_world)
        m_world->moved(this);
}

// ---- hkBroadPhaseTree

namespace {
constexpr float kSlack = 0.1f;
constexpr int kMoves = 16;  // after so many a leaf gets another place in the tree

float Surface(const hkAabb &b) {
    const hkVector4 d = b.m_max - b.m_min;
    return d.x * d.y + d.y * d.z + d.z * d.x;
}

hkAabb Union(const hkAabb &a, const hkAabb &b) {
    hkAabb r = a;
#if defined(__ARM_NEON)
    vst1q_f32(&r.m_min.x, vminq_f32(vld1q_f32(&a.m_min.x), vld1q_f32(&b.m_min.x)));
    vst1q_f32(&r.m_max.x, vmaxq_f32(vld1q_f32(&a.m_max.x), vld1q_f32(&b.m_max.x)));
#else
    r.include(b);
#endif
    return r;
}
}  // namespace

int hkBroadPhaseTree::allocate() {
    if (m_free.empty()) {
        m_nodes.emplace_back();
        return static_cast<int>(m_nodes.size()) - 1;
    }
    const int i = m_free.back();
    m_free.pop_back();
    m_nodes[i] = Node();
    return i;
}

hkBroadPhaseTree::hkBroadPhaseTree(const hkAabb &world) : m_from(world.m_min) {
    const hkVector4 size = world.m_max - world.m_min;
    for (int i = 0; i < 3; i++) {
        const float f = std::max(size[i], 0.001f);
        m_cell[i] = f / 65532.0f;
        m_scale[i] = 65532.0f * (1.0f / f);
    }
}

hkAabb hkBroadPhaseTree::snap(const hkAabb &box) const {
    hkAabb out;
#if defined(__ARM_NEON)
    // The same as below for three numbers at a time (what is too small for the vector unit counts for nothing beside 65536)
    const float32x4_t from = vld1q_f32(&m_from.x), cell = vld1q_f32(&m_cell.x), scale = vld1q_f32(&m_scale.x);
    const uint32x4_t one = vdupq_n_u32(1), base = vdupq_n_u32(65536);
    const auto at = [&](float32x4_t f) {
        f = vminq_f32(vmaxq_f32(vmulq_f32(f, scale), vdupq_n_f32(0)), vdupq_n_f32(65532.0f));
        return vsubq_u32(vcvtq_u32_f32(vaddq_f32(f, vdupq_n_f32(65536.0f))), base);
    };
    const auto back = [&](uint32x4_t n) { return vaddq_f32(from, vmulq_f32(vcvtq_f32_u32(n), cell)); };
    vst1q_f32(&out.m_min.x, back(vbicq_u32(at(vsubq_f32(vld1q_f32(&box.m_min.x), from)), one)));
    vst1q_f32(&out.m_max.x, back(vorrq_u32(at(vaddq_f32(vsubq_f32(vld1q_f32(&box.m_max.x), from), cell)), one)));
#else
    for (int i = 0; i < 3; i++) {
        const float from = m_from[i], cell = m_cell[i], scale = m_scale[i];
        const auto at = [&](float f) {
            f = std::clamp(f * scale, 0.0f, 65532.0f) + 65536.0f;
            return static_cast<uint32_t>(f) - 65536u;
        };
        // The low side is always even and the high one odd
        out.m_min[i] = from + static_cast<float>(at(box.m_min[i] - from) & ~1u) * cell;
        out.m_max[i] = from + static_cast<float>(at(box.m_max[i] - from + cell) | 1u) * cell;
    }
#endif
    return out;
}

int hkBroadPhaseTree::add(const hkAabb &exact, hkCollidable *p, Kind kind) {
    const hkAabb box = snap(exact);
    settle();
    const int leaf = allocate();
    m_nodes[leaf].object = p;
    m_nodes[leaf].before = m_nodes[leaf].tight = m_nodes[leaf].box = box;
    m_nodes[leaf].box.expandBy(kSlack);
    m_bPairs &= hkPairRay::Fits(m_nodes[leaf].box);
    insertLeaf(leaf);
    changed(leaf, kind);
    return leaf;
}

void hkBroadPhaseTree::remove(int proxy) {
    settle();
    leavePlace(m_nodes[proxy]);
    removeLeaf(proxy);
    m_nodes[proxy].object = nullptr;
    m_free.push_back(proxy);
}

void hkBroadPhaseTree::update(int proxy, const hkAabb &exact) {
    Node &n = m_nodes[proxy];
    const hkAabb box = snap(exact);
    n.before = std::exchange(n.tight, box);
    if (n.place != NOWHERE) {
        if (n.place & STANDS)
            placeForRays(proxy);
        else
            m_standing.set(m_row[static_cast<size_t>(n.place) / 4], n.place & 3, box);
    }
    if (n.box.contains(box))
        return;
    m_inserted[n.kind][m_nInserted[n.kind]++ % std::size(m_inserted[0])] = proxy;
    // Larger on the side it moves to, where it will be in the next steps
    hkAabb wide = box;
    wide.expandBy(kSlack);
    for (int i = 0; i < 3; i++) {
        const float way = std::clamp(box.m_min[i] - n.before.m_min[i], -2 * kSlack, 2 * kSlack);
        (way > 0 ? wide.m_max : wide.m_min)[i] += 4 * way;
    }
    if (n.moves < kMoves && n.box.overlaps(box)) {
        n.moves++;
        setBox(n, wide);
        for (int i = n.parent; i >= 0 && !m_nodes[i].stale; i = m_nodes[i].parent)
            m_nodes[i].stale = true;
        return;
    }
    settle();
    removeLeaf(proxy);
    n.moves = 0;
    setBox(n, wide);
    insertLeaf(proxy);
}

void hkBroadPhaseTree::settle() const {
    if (m_root < 0 || !m_nodes[m_root].stale)
        return;
    m_stale.assign(1, m_root);
    for (size_t k = 0; k < m_stale.size(); k++) {
        const Node &n = m_nodes[m_stale[k]];
        for (int child : {n.left, n.right})
            if (m_nodes[child].stale)
                m_stale.push_back(child);
    }
    for (size_t k = m_stale.size(); k-- > 0;) {
        Node &n = m_nodes[m_stale[k]];
        n.box = Union(m_nodes[n.left].box, m_nodes[n.right].box);
        n.stale = false;
    }
}

void hkBroadPhaseTree::insertLeaf(int leaf) {
    if (m_root < 0) {
        m_root = leaf;
        m_nodes[leaf].parent = -1;
        return;
    }
    const hkAabb box = m_nodes[leaf].box;
    int i = m_root;
    while (m_nodes[i].left >= 0) {
        const Node &n = m_nodes[i];
        const float area = Surface(n.box), all = Surface(Union(n.box, box));
        const float here = 2 * all, down = 2 * (all - area);
        auto cost = [&](int c) {
            const float with = Surface(Union(m_nodes[c].box, box));
            return down + (m_nodes[c].left < 0 ? with : with - Surface(m_nodes[c].box));
        };
        const float l = cost(n.left), r = cost(n.right);
        if (here < l && here < r)
            break;
        i = l < r ? n.left : n.right;
    }
    const int parent = allocate(), old = m_nodes[i].parent;
    Node &p = m_nodes[parent];
    p.parent = old;
    p.left = i;
    p.right = leaf;
    m_nodes[i].parent = m_nodes[leaf].parent = parent;
    if (old < 0)
        m_root = parent;
    else
        (m_nodes[old].left == i ? m_nodes[old].left : m_nodes[old].right) = parent;
    refit(parent);
}

void hkBroadPhaseTree::removeLeaf(int leaf) {
    if (leaf == m_root) {
        m_root = -1;
        return;
    }
    const int parent = m_nodes[leaf].parent, up = m_nodes[parent].parent;
    const int other = m_nodes[parent].left == leaf ? m_nodes[parent].right : m_nodes[parent].left;
    m_nodes[other].parent = up;
    if (up < 0)
        m_root = other;
    else
        (m_nodes[up].left == parent ? m_nodes[up].left : m_nodes[up].right) = other;
    m_free.push_back(parent);
    refit(up);
}

void hkBroadPhaseTree::refit(int i) {
    while (i >= 0) {
        turn(i);
        Node &n = m_nodes[i];
        n.height = 1 + std::max(m_nodes[n.left].height, m_nodes[n.right].height);
        n.box = Union(m_nodes[n.left].box, m_nodes[n.right].box);
        i = n.parent;
    }
}

// Changes a child for a child of the other one when that box gets smaller by it. Few boxes are asked for by a search then: with
// branches of the same length instead, a ray looked at 136 of the 900 boxes in the old town, so it is 35.
void hkBroadPhaseTree::turn(int i) {
    Node &n = m_nodes[i];
    float best = 0;
    int down = -1, up = -1;
    const auto look = [&](int child, int other) {
        const Node &o = m_nodes[other];
        if (o.left < 0)
            return;
        const float now = Surface(o.box);
        for (int k : {o.left, o.right}) {
            const int stays = k == o.left ? o.right : o.left;
            if (const float less = now - Surface(Union(m_nodes[child].box, m_nodes[stays].box)); less > best)
                best = less, down = child, up = k;
        }
    };
    look(n.left, n.right);
    look(n.right, n.left);
    if (down < 0)
        return;
    const int side = m_nodes[up].parent;
    Node &s = m_nodes[side];
    (s.left == up ? s.left : s.right) = down;
    (n.left == down ? n.left : n.right) = up;
    m_nodes[down].parent = side;
    m_nodes[up].parent = i;
    s.box = Union(m_nodes[s.left].box, m_nodes[s.right].box);
    s.height = 1 + std::max(m_nodes[s.left].height, m_nodes[s.right].height);
}

void hkBroadPhaseTree::query(const hkAabb &exact, std::vector<hkCollidable *> &out) const {
    const hkAabb box = snap(exact);
    walk([&](const hkAabb &b) { return b.overlaps(box); }, [&](const Node &n) {
        if (n.tight.overlaps(box))
            out.push_back(n.object);
    });
}

void hkBroadPhaseTree::changed(int proxy, Kind kind) {
    Node &n = m_nodes[proxy];
    n.kind = static_cast<uint8_t>(std::countr_zero(static_cast<unsigned>(kind)));
    m_inserted[n.kind][m_nInserted[n.kind]++ % std::size(m_inserted[0])] = proxy;
    if (static_cast<size_t>(proxy) < m_near.size())
        m_near[proxy].kinds = 0;
    placeForRays(proxy);
}

void hkBroadPhaseTree::query(const hkVector4 &from, const hkVector4 &dir, std::vector<std::pair<float, hkCollidable *>> &out) const {
    const hkBoxRay ray(from, dir);
    const auto leaf = [&](const Node &n) {
        if (float t; ray.enters(n.tight, 1.0f, t))
            out.push_back({t, n.object});
    };
    if (const hkPairRay pair(ray); m_bPairs && pair.fits() && m_root >= 0 && m_nodes[m_root].left >= 0) {
        float t[2];
        walkPairs([&](const hkAabb &a, const hkAabb &b) {
            return pair.enters(&a.m_min.x, &a.m_max.x, &b.m_min.x, &b.m_max.x, 1.0f, t);
        }, leaf);
    } else {
        float t;
        walk([&](const hkAabb &b) { return !ray.plain() || ray.enters(b, 1.0f, t); }, leaf);
    }
}

void hkBroadPhaseTree::setApartForRays(uint32_t layers) {
    m_apartForRays = layers;
    hkVector4 to;
    for (int i = 0; i < 3; i++)
        to[i] = m_from[i] + 65532.0f * m_cell[i];
    m_standing.setCells(hkAabb(m_from, to));
}

void hkBroadPhaseTree::leavePlace(Node &n) {
    const int32_t place = std::exchange(n.place, NOWHERE);
    if (place == NOWHERE)
        return;
    if (place & STANDS) {
        hkWideTree::Close(m_standing.m_nodes[static_cast<size_t>(place & ~STANDS) / 4], place & 3);
        return;
    }
    m_nRowFixed -= std::exchange(n.fixedInRow, false);
    // The last one of the row takes its place
    const int32_t last = --m_nRow;
    hkWideTree::Node &from = m_row[static_cast<size_t>(last) / 4], &to = m_row[static_cast<size_t>(place) / 4];
    if (last != place) {
        for (int i = 0; i < 6; i++)
            to.side[i][place & 3] = from.side[i][last & 3];
        to.way[place & 3] = from.way[last & 3];
        m_nodes[to.way[place & 3]].place = place;
    }
    hkWideTree::Close(from, last & 3);
}

void hkBroadPhaseTree::placeForRays(int proxy) {
    Node &n = m_nodes[proxy];
    leavePlace(n);
    if (!m_apartForRays || m_apartForRays >> (n.object->m_collisionFilterInfo & 31) & 1)
        return;
    n.place = m_nRow++;
    n.fixedInRow = 1 << n.kind == FIXED;
    m_nRowFixed += n.fixedInRow;
    const auto at = static_cast<size_t>(n.place) / 4;
    if (at == m_row.size())
        m_row.push_back(hkWideTree::Closed());
    m_standing.set(m_row[at], n.place & 3, n.tight);
    m_row[at].way[n.place & 3] = proxy;
}

void hkBroadPhaseTree::standForRays() {
    std::vector<int> fixed, others;
    std::vector<hkAabb> boxes;
    for (int i = 0; i < static_cast<int>(m_nodes.size()); i++) {
        Node &n = m_nodes[i];
        if (std::exchange(n.place, NOWHERE) == NOWHERE)
            continue;
        n.fixedInRow = false;
        if (1 << n.kind == FIXED) {
            fixed.push_back(i);
            boxes.push_back(n.tight);
        } else {
            others.push_back(i);
        }
    }
    m_row.clear();
    m_nRow = m_nRowFixed = 0;
    m_nDetours = 0;
    m_standing.build(boxes);
    if (m_standing.empty())
        others.insert(others.end(), fixed.begin(), fixed.end());
    for (size_t i = 0; i < m_standing.m_nodes.size(); i++)
        for (int k = 0; k < 4; k++)
            if (int32_t &way = m_standing.m_nodes[i].way[k]; way < 0) {
                const int proxy = fixed[static_cast<size_t>(~way)];
                way = ~proxy;
                m_nodes[proxy].place = STANDS | static_cast<int32_t>(i * 4 + static_cast<size_t>(k));
            }
    for (int i : others)
        placeForRays(i);
}

void hkBroadPhaseTree::query(const hkVector4 &from, const hkVector4 &dir, uint32_t layers, bool bFixed,
        std::vector<std::pair<float, hkCollidable *>> &out) {
    const hkBoxRay ray(from, dir);
    const hkCellRay cells(m_standing, ray, from, dir);
    if (!m_apartForRays || layers & m_apartForRays || !cells.fits())
        return query(from, dir, out);
    if (m_nDetours > 64 * (4 * m_standing.m_nodes.size() + static_cast<size_t>(m_nRowFixed)))
        standForRays();
    const auto leaf = [&](int proxy, float) {
        const Node &n = m_nodes[proxy];
        if (float t; layers >> (n.object->m_collisionFilterInfo & 31) & 1 && ray.enters(n.tight, 1.0f, t))
            out.push_back({t, n.object});
        return false;
    };
    if (bFixed) {
        m_standing.walk(cells, 1.0f, leaf);
        m_nDetours += static_cast<size_t>(m_nRowFixed);
    }
    for (size_t i = 0; i * 4 < static_cast<size_t>(m_nRow); i++) {
        alignas(16) float t[4];
        for (unsigned in = cells.enters(m_row[i], 1.0f, t); in; in &= in - 1)
            leaf(m_row[i].way[std::countr_zero(in)], 1.0f);
    }
}

// ---- hkWorld

hkWorld::hkWorld(const hkWorldCinfo &info)
    : m_gravity(info.m_gravity), m_worldAabb(info.m_broadPhaseWorldAabb), m_collisionTolerance(info.m_collisionTolerance),
      m_solverTau(info.m_solverTau), m_solverDamp(info.m_solverDamp), m_solverIterations(info.m_solverIterations),
      m_tree(info.m_broadPhaseWorldAabb) {
    m_tree.setApartForRays(info.m_apartForRays);
    setCollisionFilter(info.m_collisionFilter);
}

hkWorld::~hkWorld() {
    while (!m_actions.empty())
        removeAction(m_actions.back());
    while (!m_constraints.empty())
        removeConstraint(m_constraints.back());
    while (!m_phantoms.empty())
        removePhantom(m_phantoms.back());
    while (!m_entities.empty())
        removeEntity(m_entities.back());
    delete m_border;
    if (m_collisionFilter)
        m_collisionFilter->removeReference();
}

void hkWorld::setCollisionFilter(hkGroupFilter *pFilter) {
    if (pFilter)
        pFilter->addReference();
    if (m_collisionFilter)
        m_collisionFilter->removeReference();
    m_collisionFilter = pFilter;
    m_tree.forgetNear();
    changeForRays(true);
}

void hkWorld::knowFilter() {
    if (m_collisionFilter && std::exchange(m_filterChanges, m_collisionFilter->m_changes) != m_collisionFilter->m_changes)
        m_tree.forgetNear();
}

void hkWorld::changeForRays(bool bFixed) {
    static uint64_t s_nLast;
    m_stateForRays.all = ++s_nLast;
    if (bFixed)
        m_stateForRays.fixed = s_nLast;
}

hkWorld::RayState hkWorld::getStateForRays() {
    if (m_collisionFilter && std::exchange(m_filterForRays, m_collisionFilter->m_changes) != m_collisionFilter->m_changes)
        changeForRays(true);
    return m_stateForRays;
}

void hkWorld::later(hkReferencedObject *pObject, std::function<void()> op) {
    pObject->addReference();
    m_pending.push_back({pObject, std::move(op)});
}

void hkWorld::unlock() {
    if (--m_lockCount)
        return;
    if (!m_pending.empty())
        endApart();
    while (!m_pending.empty()) {
        const auto ops = std::move(m_pending);
        m_pending.clear();
        for (const auto &op : ops) {
            op.second();
            op.first->removeReference();
        }
    }
}

namespace {
hkBroadPhaseTree::Kind KindOf(const hkEntity *p) {
    return p->isFixed() ? hkBroadPhaseTree::FIXED : p->isFixedOrKeyframed() ? hkBroadPhaseTree::KEYFRAMED : hkBroadPhaseTree::DYNAMIC;
}
}  // namespace

void hkWorld::addEntity(hkEntity *pEntity, hkEntityActivation eActivation) {
    if (m_lockCount)
        return later(pEntity, [=, this] { addEntity(pEntity, eActivation); });
    if (pEntity->m_world)
        return;
    endApart();
    changeForRays(pEntity->isFixed());
    pEntity->addReference();
    pEntity->m_world = this;
    pEntity->m_uid = ++m_nextUid;
    m_entities.push_back(pEntity);
    if (pEntity->m_warped)
        m_warped.push_back(pEntity);
    if (pEntity->m_collidable.m_shape) {
        hkAabb box;
        pEntity->m_collidable.m_shape->getAabb(pEntity->m_motion.m_transform, m_collisionTolerance * 0.5f, box);
        pEntity->m_collidable.m_proxy = m_tree.add(box, &pEntity->m_collidable, KindOf(pEntity));
    }
    if (!pEntity->isFixed())
        join(pEntity, eActivation);
    connect(pEntity);
    lock();
    for (hkEntityListener *p : std::vector(pEntity->m_entityListeners))
        p->entityAddedCallback(pEntity);
    for (hkEntityListener *p : std::vector(m_entityListeners))
        p->entityAddedCallback(pEntity);
    unlock();
}

void hkWorld::removeEntity(hkEntity *pEntity) {
    if (m_lockCount)
        return later(pEntity, [=, this] { removeEntity(pEntity); });
    if (pEntity->m_world != this)
        return;
    endApart();
    changeForRays(pEntity->isFixed());
    while (!pEntity->m_constraints.empty())
        removeConstraint(pEntity->m_constraints.back());
    // What rests on it stays asleep
    std::erase_if(m_pairs, [&](auto &it) {
        if (it.second.a != pEntity && it.second.b != pEntity)
            return false;
        untrack(it.second);
        return true;
    });
    for (hkPhantom *p : m_phantoms) {
        const auto it = std::find(p->m_overlappingCollidables.begin(), p->m_overlappingCollidables.end(), &pEntity->m_collidable);
        if (it == p->m_overlappingCollidables.end())
            continue;
        p->m_overlappingCollidables.erase(it);
        for (hkPhantomOverlapListener *l : std::vector(p->m_overlapListeners))
            l->collidableRemovedCallback({p, &pEntity->m_collidable, true});
    }
    if (pEntity->m_collidable.m_proxy >= 0)
        m_tree.remove(pEntity->m_collidable.m_proxy);
    pEntity->m_collidable.m_proxy = -1;
    std::erase(m_entities, pEntity);
    if (pEntity->m_warped)
        std::erase(m_warped, pEntity);
    if (pEntity->m_island)
        leave(pEntity);
    lock();
    for (hkEntityListener *p : std::vector(pEntity->m_entityListeners))
        p->entityRemovedCallback(pEntity);
    for (hkEntityListener *p : std::vector(m_entityListeners))
        p->entityRemovedCallback(pEntity);
    unlock();
    pEntity->m_world = nullptr;
    pEntity->removeReference();
}

void hkWorld::addConstraint(hkConstraintInstance *pConstraint) {
    if (m_lockCount)
        return later(pConstraint, [=, this] { addConstraint(pConstraint); });
    if (pConstraint->m_world)
        return;
    endApart();
    pConstraint->addReference();
    pConstraint->m_world = this;
    pConstraint->m_uid = ++m_nextUid;
    m_constraints.push_back(pConstraint);
    for (hkEntity *p : pConstraint->m_entities)
        if (p)
            p->m_constraints.push_back(pConstraint);
    pConstraint->m_master = hold(pConstraint->m_entities[0], pConstraint->m_entities[1], pConstraint, nullptr);
    if (pConstraint->m_entities[0] && pConstraint->m_entities[1])
        merge(pConstraint->m_entities[0], pConstraint->m_entities[1]);
}

void hkWorld::removeConstraint(hkConstraintInstance *pConstraint) {
    if (m_lockCount)
        return later(pConstraint, [=, this] { removeConstraint(pConstraint); });
    if (pConstraint->m_world != this)
        return;
    endApart();
    std::erase(m_constraints, pConstraint);
    for (hkEntity *p : pConstraint->m_entities)
        if (p) {
            std::erase(p->m_constraints, pConstraint);
            if (p->m_island)
                p->m_island->m_splitCheckRequested = true;
        }
    if (hkEntity *p = std::exchange(pConstraint->m_master, nullptr))
        std::erase_if(p->m_held, [&](const auto &o) { return o.joint == pConstraint; });
    pConstraint->m_world = nullptr;
    pConstraint->removeReference();
}

// Which of the two bodies solves what is between them: never a fixed one, else the one with less to do
hkEntity *hkWorld::hold(hkEntity *a, hkEntity *b, hkConstraintInstance *pJoint, hkBodyPair *pPair) {
    const bool fixedA = !a || a->isFixedOrKeyframed(), fixedB = !b || b->isFixedOrKeyframed();
    hkEntity *master = fixedA ? b : a;
    if (fixedA == fixedB && a && b) {
        const size_t nA = a->m_held.size(), nB = b->m_held.size();
        master = (nA + nB < 8 ? nB <= nA : nA <= nB) ? b : a;
    }
    if (master)
        master->m_held.push_back({pJoint, pPair});
    return master;
}

void hkWorld::release(hkBodyPair &pair) {
    if (hkEntity *p = std::exchange(pair.master, nullptr))
        std::erase_if(p->m_held, [&](const auto &o) { return o.pair == &pair; });
}

// After it became fixed or free
void hkWorld::holdAgain(hkEntity *pEntity) {
    for (hkConstraintInstance *c : pEntity->m_constraints)
        if (hkEntity *p = std::exchange(c->m_master, nullptr))
            std::erase_if(p->m_held, [&](const auto &o) { return o.joint == c; });
    for (hkConstraintInstance *c : pEntity->m_constraints)
        c->m_master = hold(c->m_entities[0], c->m_entities[1], c, nullptr);
    for (auto &it : m_pairs) {
        hkBodyPair &pair = it.second;
        if (!pair.master || (pair.a != pEntity && pair.b != pEntity))
            continue;
        release(pair);
        pair.master = hold(pair.first(), pair.second(), nullptr, &pair);
    }
}

void hkWorld::addAction(hkAction *pAction) {
    if (m_lockCount)
        return later(pAction, [=, this] { addAction(pAction); });
    if (pAction->m_world)
        return;
    endApart();
    pAction->addReference();
    pAction->m_world = this;
    m_actions.push_back(pAction);
    place(*pAction);
}

void hkWorld::place(hkAction &action) {
    std::vector<hkEntity *> on;
    action.getEntities(on);
    hkEntity *first = nullptr;
    for (hkEntity *p : on) {
        if (!p || !p->m_island)
            continue;
        if (first) {
            merge(first, p);
        } else if (first = p; !action.m_island) {
            action.m_island = p->m_island;
            p->m_island->m_actions.push_back(&action);
        }
    }
}

void hkWorld::removeAction(hkAction *pAction) {
    if (m_lockCount)
        return later(pAction, [=, this] { removeAction(pAction); });
    if (pAction->m_world != this)
        return;
    endApart();
    std::erase(m_actions, pAction);
    if (hkSimulationIsland *island = std::exchange(pAction->m_island, nullptr))
        std::erase(island->m_actions, pAction);
    pAction->m_world = nullptr;
    pAction->removeReference();
}

void hkWorld::addPhantom(hkPhantom *pPhantom) {
    if (m_lockCount)
        return later(pPhantom, [=, this] { addPhantom(pPhantom); });
    if (pPhantom->m_world)
        return;
    pPhantom->addReference();
    pPhantom->m_world = this;
    pPhantom->m_uid = ++m_nextUid;
    m_phantoms.push_back(pPhantom);
    updateOverlaps(pPhantom);
}

void hkWorld::removePhantom(hkPhantom *pPhantom) {
    if (m_lockCount)
        return later(pPhantom, [=, this] { removePhantom(pPhantom); });
    if (pPhantom->m_world != this)
        return;
    pPhantom->m_overlappingCollidables.clear();
    pPhantom->m_overlapsDue = false;
    std::erase(m_phantoms, pPhantom);
    pPhantom->m_world = nullptr;
    pPhantom->removeReference();
}

void hkWorld::updateOverlaps(hkPhantom *pPhantom) {
    pPhantom->m_overlapsDue = false;
    if (!m_due.empty() && couldMeetApart(pPhantom->m_collidable))
        catchUp();
    hkAabb box;
    pPhantom->calcAabb(box);
    std::vector<hkCollidable *> now;
    knowFilter();
    m_tree.queryNear(pPhantom->m_near, m_tree.snap(box), hkBroadPhaseTree::ANY, [&](const hkCollidable &o) {
        return !m_collisionFilter ||
               m_collisionFilter->isCollisionEnabled(pPhantom->m_collidable.m_collisionFilterInfo, o.m_collisionFilterInfo);
    }, [&](hkCollidable *p) { now.push_back(p); });
    std::sort(now.begin(), now.end(), ByUid);
    const std::vector<hkCollidable *> before = pPhantom->m_overlappingCollidables;
    lock();
    for (const hkCollidable *p : before)
        if (!std::binary_search(now.begin(), now.end(), p, ByUid))
            for (hkPhantomOverlapListener *l : std::vector(pPhantom->m_overlapListeners))
                l->collidableRemovedCallback({pPhantom, p, true});
    std::erase_if(now, [&](hkCollidable *p) {
        if (std::binary_search(before.begin(), before.end(), p, ByUid))
            return false;
        const hkCollidableAddedEvent event{pPhantom, p};
        for (hkPhantomOverlapListener *l : std::vector(pPhantom->m_overlapListeners))
            l->collidableAddedCallback(event);
        return !event.m_accept;
    });
    pPhantom->m_overlappingCollidables = now;
    unlock();
}

void hkWorld::moved(hkWorldObject *pObject) {
    if (pObject->isPhantom()) {
        updateOverlaps(static_cast<hkPhantom *>(pObject));
        return;
    }
    hkEntity *p = static_cast<hkEntity *>(pObject);
    changeForRays(p->isFixed());
    if (m_lockCount)  // its place is another at once, what follows from that comes later
        return later(p, [=, this] { moved(p); });
    if (p->m_world != this)
        return;
    if (!std::exchange(p->m_warped, true))
        m_warped.push_back(p);
    if (p->m_collidable.m_proxy >= 0) {
        hkAabb box;
        p->m_collidable.m_shape->getAabb(p->m_motion.m_transform, m_collisionTolerance * 0.5f, box);
        m_tree.update(p->m_collidable.m_proxy, box);
    }
    p->activate();
}

void hkWorld::changed(hkEntity *pEntity) {
    changeForRays(true);  // (it may have been fixed)
    if (pEntity->m_collidable.m_proxy >= 0)
        m_tree.changed(pEntity->m_collidable.m_proxy, KindOf(pEntity));
}

void hkWorld::updateCollisionFilterOnEntity(hkEntity *pEntity) {
    changeForRays(true);
    if (pEntity->m_collidable.m_proxy >= 0)
        m_tree.placeForRays(pEntity->m_collidable.m_proxy);
    if (m_lockCount)
        return later(pEntity, [=, this] { updateCollisionFilterOnEntity(pEntity); });
    if (pEntity->m_world != this)
        return;
    endApart();
    changed(pEntity);
    std::erase_if(m_pairs, [&](auto &it) {
        hkBodyPair &p = it.second;
        if ((p.a != pEntity && p.b != pEntity) || !m_collisionFilter ||
                m_collisionFilter->isCollisionEnabled(p.a->m_collidable.m_collisionFilterInfo, p.b->m_collidable.m_collisionFilterInfo))
            return false;
        untrack(p);
        return true;
    });
    if (pEntity->m_island)
        connect(pEntity);
}

// ---- Islands

namespace {
uint64_t KeyOf(const hkEntity *a, const hkEntity *b) {
    const auto [low, high] = std::minmax(a->m_uid, b->m_uid);
    return static_cast<uint64_t>(low) << 32 | high;
}
}  // namespace

hkSimulationIsland &hkWorld::newIsland(bool bActive) {
    hkSimulationIsland &island = *m_islands.emplace_back(std::make_unique<hkSimulationIsland>());
    island.m_active = island.m_wanted = bActive;
    sort(island);
    return island;
}

const std::vector<hkSimulationIsland *> &hkWorld::busy() {
    if (!std::exchange(m_busyKnown, true)) {
        m_busy.clear();
        std::ranges::copy_if(m_sorted[true], std::back_inserter(m_busy), [](const hkSimulationIsland *p) { return !p->m_entities[0]->m_apart; });
        m_awakeKnown = false;
    }
    return m_busy;
}

const std::vector<hkEntity *> &hkWorld::awake() {
    busy();
    if (!std::exchange(m_awakeKnown, true)) {
        m_awake.clear();
        for (const hkSimulationIsland *island : m_busy)
            m_awake.insert(m_awake.end(), island->m_entities.begin(), island->m_entities.end());
        std::ranges::sort(m_awake, {}, &hkEntity::m_uid);
    }
    return m_awake;
}

void hkWorld::sort(hkSimulationIsland &island) {
    m_busyKnown = false;
    auto &all = m_sorted[island.m_active];
    island.m_place = all.size();
    all.push_back(&island);
}

void hkWorld::unsort(hkSimulationIsland &island) {
    m_busyKnown = false;
    auto &all = m_sorted[island.m_active];
    all[island.m_place] = all.back();
    all[island.m_place]->m_place = island.m_place;
    all.pop_back();
}

void hkWorld::mark(hkSimulationIsland &island) {
    if (!std::exchange(island.m_marked, true))
        m_marked.push_back(&island);
}

void hkWorld::removeIsland(hkSimulationIsland *island) {
    unsort(*island);
    std::erase(m_marked, island);
    std::erase_if(m_islands, [&](const auto &p) { return p.get() == island; });
}

void hkWorld::join(hkEntity *pEntity, hkEntityActivation eActivation) {
    hkSimulationIsland &island = newIsland(eActivation == HK_ENTITY_ACTIVATION_DO_ACTIVATE);
    island.m_entities.push_back(pEntity);
    pEntity->m_island = &island;
    for (hkAction *p : m_actions)
        if (!p->m_island)
            place(*p);  // those of a body that was fixed
}

void hkWorld::leave(hkEntity *pEntity) {
    hkSimulationIsland *island = pEntity->m_island;
    // What lies between it and fixed ones goes with it
    for (hkBodyPair *p : std::vector(island->m_track))
        if ((p->a == pEntity && !p->b->m_island) || (p->b == pEntity && !p->a->m_island)) {
            const uint64_t key = KeyOf(p->a, p->b);
            untrack(*p);
            m_pairs.erase(key);
        }
    std::erase(island->m_entities, pEntity);
    m_busyKnown = false;
    island->m_splitCheckRequested = true;
    pEntity->m_island = nullptr;
    std::erase_if(island->m_actions, [&](hkAction *p) {
        std::vector<hkEntity *> on;
        p->getEntities(on);
        if (std::any_of(on.begin(), on.end(), [&](const hkEntity *e) { return e && e->m_island == island; }))
            return false;
        p->m_island = nullptr;
        return true;
    });
    if (island->m_entities.empty())
        removeIsland(island);
}

void hkWorld::setFixed(hkEntity *pEntity, bool bFixed, hkEntityActivation eActivation) {
    holdAgain(pEntity);
    if (bFixed) {
        leave(pEntity);
        return;
    }
    join(pEntity, eActivation);
    for (const hkConstraintInstance *c : pEntity->m_constraints)
        if (c->m_entities[0] && c->m_entities[1])
            merge(c->m_entities[0], c->m_entities[1]);
    // What moves and was near it already belongs together now, then what is new
    for (auto &it : m_pairs)
        if (it.second.a == pEntity || it.second.b == pEntity)
            merge(it.second.a, it.second.b);
    connect(pEntity);
}

// With everything that its box overlaps
void hkWorld::connect(hkEntity *pEntity) {
    if (pEntity->m_collidable.m_proxy < 0)
        return;
    hkAabb box;
    pEntity->m_collidable.m_shape->getAabb(pEntity->m_motion.m_transform, m_collisionTolerance * 0.5f, box);
    std::vector<hkCollidable *> near;
    m_tree.query(box, near);
    std::sort(near.begin(), near.end(), ByUid);
    for (hkCollidable *c : near) {
        hkEntity *other = static_cast<hkEntity *>(c->m_owner);
        if (other == pEntity || !(pEntity->m_island || other->m_island) || !wants(pEntity, other))
            continue;
        if (!findPair(pEntity, other))
            addPair(pEntity, other);
        if (pEntity->m_island && other->m_island)
            merge(pEntity, other);
    }
}

// One awake wakes the other
void hkWorld::merge(hkEntity *a, hkEntity *b) {
    hkSimulationIsland *big = a->m_island, *small = b->m_island;
    if (!big || !small || big == small)
        return;
    if (big->m_entities.size() < small->m_entities.size())
        std::swap(big, small);
    const bool wanted = big->m_wanted || small->m_wanted;
    if (big->m_active && small->m_active) {
        for (int i = 0; i < 2; i++)
            big->m_quietChecks[i] = std::min(big->m_quietChecks[i], small->m_quietChecks[i]);
    } else if (small->m_active) {
        setIslandActive(*big, true);
        std::copy(small->m_quietChecks, small->m_quietChecks + 2, big->m_quietChecks);
    } else if (big->m_active) {
        setIslandActive(*small, true);
    }
    big->m_wanted = wanted;
    big->m_splitCheckRequested |= small->m_splitCheckRequested;
    for (hkEntity *p : small->m_entities) {
        p->m_island = big;
        big->m_entities.push_back(p);
    }
    for (hkAction *p : small->m_actions) {
        p->m_island = big;
        big->m_actions.push_back(p);
    }
    // The pairs lie in blocks of four: the last ones fill the block that is open, the others follow in their order
    std::vector<hkBodyPair *> &track = big->m_track, &more = small->m_track;
    while (track.size() % 4 && !more.empty()) {
        track.push_back(more.back());
        more.pop_back();
    }
    track.insert(track.end(), more.begin(), more.end());
    if (small->m_marked)
        mark(*big);
    removeIsland(small);
}

void hkWorld::setIslandActive(hkSimulationIsland &island, bool bActive) {
    unsort(island);
    island.m_active = island.m_wanted = bActive;
    sort(island);
    if (bActive)
        island.m_quietTime[0] = island.m_quietTime[1] = 0;
    else
        for (hkEntity *p : island.m_entities)
            p->m_motion.m_linearVelocity = p->m_motion.m_angularVelocity = p->m_motion.m_movedLinear = p->m_motion.m_movedAngular =
                    hkVector4();
    lock();
    for (hkEntity *pEntity : std::vector(island.m_entities)) {
        for (hkEntityActivationListener *p : std::vector(pEntity->m_activationListeners))
            bActive ? p->entityActivatedCallback(pEntity) : p->entityDeactivatedCallback(pEntity);
        for (hkEntityActivationListener *p : std::vector(m_activationListeners))
            bActive ? p->entityActivatedCallback(pEntity) : p->entityDeactivatedCallback(pEntity);
    }
    unlock();
}

void hkWorld::castRay(const hkWorldRayCastInput &input, hkWorldRayCastOutput &output) const {
    ClosestHit hit(output);
    castRay(input, hit);
}

void hkWorld::castRay(const hkWorldRayCastInput &input, hkRayHitCollector &collector) const {
    const_cast<hkWorld *>(this)->catchUp();  // (it looks as if they had gone along all the time)
    std::vector<std::pair<float, hkCollidable *>> near = std::move(m_inTheWay);  // (its memory; a collector may ask in between)
    near.clear();
    // (without a group the layers alone decide what it meets)
    if (!m_collisionFilter || input.m_filterInfo & 0xffff0000u || input.m_bLongWay)
        m_tree.query(input.m_from, input.m_to - input.m_from, near);
    else
        const_cast<hkWorld *>(this)->m_tree.query(input.m_from, input.m_to - input.m_from,
                m_collisionFilter->m_collisionLookupTable[input.m_filterInfo & 31], !input.m_bSkipFixed, near);
    std::sort(near.begin(), near.end(),
            [](const auto &a, const auto &b) { return a.first != b.first ? a.first < b.first : ByUid(a.second, b.second); });
    for (const auto &n : near) {
        if (n.first > collector.m_earlyOutHitFraction || (input.m_bAnyHit && collector.m_earlyOutHitFraction <= 0))
            break;
        if (input.m_bSkipFixed && static_cast<const hkEntity *>(n.second->m_owner)->isFixed())
            continue;
        if (!m_collisionFilter || m_collisionFilter->isCollisionEnabled(input.m_filterInfo, n.second->m_collisionFilterInfo))
            CastRay(n.second, input, m_collisionFilter, collector);
    }
    m_inTheWay = std::move(near);
    if (s_bCheckRays && !input.m_bLongWay)
        checkRay(input);
}

bool hkWorld::s_bCheckRays = false;
unsigned int hkWorld::s_nRays, hkWorld::s_nWrongRays;

void hkWorld::checkRay(hkWorldRayCastInput input) const {
    s_bCheckRays = false;
    hkWorldRayCastOutput now, before;
    castRay(input, now);
    input.m_bLongWay = true;
    castRay(input, before);
    s_bCheckRays = true;
    s_nRays++;
    s_nWrongRays += now.hasHit() != before.hasHit() ||
                    (now.hasHit() && !input.m_bAnyHit && (std::memcmp(&now.m_hitFraction, &before.m_hitFraction, sizeof(float)) != 0 ||
                            std::memcmp(&now.m_normal, &before.m_normal, 3 * sizeof(float)) != 0 || now.m_shapeKey != before.m_shapeKey ||
                            now.m_rootCollidable != before.m_rootCollidable));
}

bool hkWorld::meets(const hkWorldRayCastInput &input, const hkCollidable &body, unsigned int key) const {
    return (!m_collisionFilter || m_collisionFilter->isCollisionEnabled(input.m_filterInfo, body.m_collisionFilterInfo)) &&
           static_cast<const hkMoppBvTreeShape *>(body.m_shape)->meets(Local(body, input, m_collisionFilter), key);
}

// ---- The step

namespace {
constexpr uint8_t QUIET_CHECKS = 5;  // in a row, then it falls asleep
// Each time this much time is over it is looked at: how far it went and turned since
constexpr struct {
    float period, move, turn;
} QUIET_WINDOWS[2] = {{0.1f, 0.01f, 0.005f}, {1.0f, 0.1f, 0.2f}};
}

// The lines of the cache that a step reads of it. Its place in the tree
int hkEntity::prefetch() const {
    fsw::Prefetch(&m_collidable);
    fsw::PrefetchAll(&m_motion);
    fsw::Prefetch(&m_island);
    fsw::Prefetch(&m_radius);
    return m_collidable.m_proxy;
}

// The box that it stays in until all announced steps are over
hkAabb hkWorld::getReach(const hkEntity &entity) const {
    const hkMotion &m = entity.m_motion;
    const float r = entity.m_radius * 1.01f + m_collisionTolerance * 0.5f + 0.01f;
    const hkVector4 way = m.m_linearVelocity * (m_apartTime * 1.01f), room(r, r, r);
    hkAabb box(m.m_centerOfMass - room, m.m_centerOfMass + room);
    for (int i = 0; i < 3; i++)
        (way[i] > 0 ? box.m_max : box.m_min)[i] += way[i];
    return box;
}

bool hkWorld::isApart(const hkEntity &entity) const {
    const hkSimulationIsland &island = *entity.m_island;
    return entity.m_motion.m_type == hkMotion::MOTION_KEYFRAMED && entity.m_collidable.m_proxy >= 0 && entity.m_held.empty() &&
           entity.m_constraints.empty() && island.m_entities.size() == 1 && island.m_track.empty() && island.m_actions.empty() &&
           !island.m_marked && !island.m_splitCheckRequested && !canFallAsleep(island);
}

// Before all announced steps are over
bool hkWorld::canFallAsleep(const hkSimulationIsland &island) const {
    for (int i = 0; i < 2; i++)
        if (island.m_quietChecks[i] >= QUIET_CHECKS - 1 && island.m_quietTime[i] + m_apartTime * 1.01f >= QUIET_WINDOWS[i].period)
            return true;
    return false;
}

void hkWorld::findApart(float time) {
    if (!m_leavesOut || time > 0.09f)  // (a body can look for rest once in this time at most, so that none falls asleep meanwhile)
        return;
    knowFilter();
    m_apartTime = time;
    m_apartInfos.clear();
    m_busy.clear();
    const std::vector<hkSimulationIsland *> &all = m_sorted[true];
    for (size_t i = 0; i < all.size(); i++) {
        if (i + 12 < all.size())
            fsw::PrefetchAll(all[i + 12]);
        if (i + 8 < all.size())
            fsw::Prefetch(all[i + 8]->m_entities.data());
        if (i + 4 < all.size())
            m_tree.prefetchNear(all[i + 4]->m_entities[0]->prefetch());
        hkEntity &entity = *all[i]->m_entities[0];
        hkAabb reach;
        if (!isApart(entity) || !m_worldAabb.contains(reach = getReach(entity)) ||
                m_tree.couldEnter(entity.m_collidable.m_proxy, reach, hkBroadPhaseTree::FIXED | hkBroadPhaseTree::DYNAMIC,
                        [&](const hkCollidable &o) { return wants(&entity, static_cast<hkEntity *>(o.m_owner)); })) {
            m_busy.push_back(all[i]);
            continue;
        }
        entity.m_apart = true;
        m_apart.push_back(&entity);
        const uint32_t info = entity.m_collidable.m_collisionFilterInfo & 0xffff001fu;
        if (m_apartInfos.empty() || m_apartInfos.back() != info)
            m_apartInfos.push_back(info);
    }
    m_busyKnown = true;
    m_awakeKnown = false;
    m_apartSince = m_tree.getMoment();
}

// Goes by the layer and the group alone
bool hkWorld::couldMeetApart(const hkCollidable &other) const {
    return !m_collisionFilter || std::ranges::any_of(m_apartInfos, [&](uint32_t info) {
        const uint32_t o = other.m_collisionFilterInfo & 0xffff001fu;
        return ((o ^ info) & 0xffff0000u) || !(o & 0xffff0000u) ? m_collisionFilter->isCollisionEnabled(info, o) : true;
    });
}

// What has moved or was put into the tree since could be in the way of one of them
void hkWorld::checkApart() {
    if (m_apart.empty())
        return;
    knowFilter();
    constexpr unsigned KINDS = hkBroadPhaseTree::FIXED | hkBroadPhaseTree::DYNAMIC;
    const bool bNew = m_tree.hasNew(m_apartSince, KINDS, [&](const hkCollidable &o) { return couldMeetApart(o); });
    const bool bUnknown = m_tree.getMoment().forgotten != m_apartSince.forgotten;
    m_apartSince = m_tree.getMoment();
    if (bUnknown || (bNew && std::ranges::any_of(m_apart, [&](const hkEntity *p) {
            return m_tree.couldEnter(p->m_collidable.m_proxy, getReach(*p), KINDS,
                    [&](const hkCollidable &o) { return wants(p, static_cast<hkEntity *>(o.m_owner)); });
        })))
        endApart();
}

// bLast: nobody asks for the boxes in between any more
void hkWorld::catchUp(bool bLast) {
    if (m_due.empty())
        return;
    const auto due = std::exchange(m_due, {});
    for (size_t n = 0; n < m_apart.size(); n++) {
        if (n + 3 < m_apart.size())
            m_tree.prefetch(m_apart[n + 3]->prefetch());
        hkEntity *const p = m_apart[n];
        hkMotion &m = p->m_motion;
        for (size_t i = 0; i < due.size(); i++) {
            if (!due[i].second) {
                shouldDeactivate(*p->m_island, due[i].first);
                continue;
            }
            m.integrate(due[i].first, m.m_linearVelocity, m.m_angularVelocity);
            if (bLast && i + 1 < due.size())
                continue;
            hkAabb box;
            p->m_collidable.m_shape->getAabb(m.m_transform, m_collisionTolerance * 0.5f, box);
            m_tree.update(p->m_collidable.m_proxy, box);
        }
    }
}

void hkWorld::endApart(bool bLast) {
    if (m_apart.empty())
        return;
    catchUp(bLast);
    for (hkEntity *p : m_apart)
        p->m_apart = false;
    m_apart.clear();
    m_busyKnown = false;
}

void hkWorld::stepDeltaTime(float dt, int nMore) {
    if (!(dt > 0))
        return;
    lock();
    hkStepInfo step;
    // The step is what the clock makes of it, 8.25 ms become 8.25119. It goes from 33 to 63 seconds and then starts again,
    // so that this stays the same.
    dt = m_currentTime + dt - m_currentTime;
    if (m_currentTime >= 63.0f)
        m_currentTime = 33.0f;
    step.m_startTime = m_currentTime;
    step.m_endTime = m_currentTime + dt;
    step.m_deltaTime = dt;
    step.m_invDeltaTime = 1.0f / dt;

    if (m_apart.empty())
        findApart(dt * static_cast<float>(nMore + 1));
    if (!m_apart.empty())
        m_due.push_back({dt, false});
    maintainIslands(step);
    for (const hkSimulationIsland *island : busy())
        for (hkAction *p : island->m_actions)
            p->applyAction(step);
    unlock();  // What was put off until here is done now, and so again before the contacts are looked for
    lock();
    changeForRays(false);  // (a callback may cast some in between)
    solve(step);
    for (hkEntity *p : awake()) {
        if (p->m_collidable.m_proxy < 0)
            continue;
        hkAabb box;
        p->m_collidable.m_shape->getAabb(p->m_motion.m_transform, m_collisionTolerance * 0.5f, box);
        m_tree.update(p->m_collidable.m_proxy, box);
        if (m_border && !m_worldAabb.contains(box))
            m_border->maxPositionExceededCallback(p);
    }
    changeForRays(false);
    unlock();
    lock();
    checkApart();
    collide(step);  // the contacts of the next step
    if (!nMore)
        endApart(true);
    m_currentTime = step.m_endTime;
    for (hkPhantom *p : std::vector(m_phantoms))
        if (nMore && m_leavesOut && !p->isFollowed())
            p->m_overlapsDue = true;
        else
            updateOverlaps(p);
    unlock();
    for (hkWorldPostSimulationListener *p : std::vector(m_postSimulationListeners))
        p->postSimulationCallback(this, step);
}

namespace {
bool HasMesh(const hkShape *p) {
    if (p->getType() == HK_SHAPE_TRANSFORM)
        return HasMesh(static_cast<const hkTransformShape *>(p)->m_childShape);
    if (p->getType() == HK_SHAPE_LIST) {
        const auto &all = static_cast<const hkListShape *>(p)->m_childInfo;
        return std::any_of(all.begin(), all.end(), [](const auto &c) { return HasMesh(c.m_shape); });
    }
    return p->getType() == HK_SHAPE_MOPP;
}

// The shape one level further in, a mesh if there is one. null: the shape is a part by itself
const hkShape *Inner(const hkShape *p) {
    if (p->getType() == HK_SHAPE_TRANSFORM)
        return static_cast<const hkTransformShape *>(p)->m_childShape;
    if (p->getType() != HK_SHAPE_LIST || static_cast<const hkListShape *>(p)->m_childInfo.empty())
        return nullptr;
    const auto &all = static_cast<const hkListShape *>(p)->m_childInfo;
    const auto it = std::find_if(all.begin(), all.end(), [](const auto &c) { return HasMesh(c.m_shape); });
    return (it == all.end() ? all.front() : *it).m_shape;
}

// Lists stand before transformed shapes, those before all others, and a mesh stands last
int Rank(const hkShape *p) {
    switch (p->getType()) {
        case HK_SHAPE_LIST: return 0;
        case HK_SHAPE_TRANSFORM: return 1;
        case HK_SHAPE_MOPP: return 3;
        default: return 2;
    }
}
}  // namespace

hkBodyPair *hkWorld::findPair(const hkEntity *a, const hkEntity *b) {
    const auto it = m_pairs.find(KeyOf(a, b));
    return it == m_pairs.end() ? nullptr : &it->second;
}

// A keyframed body that moves is looked at against fixed ones too: the listeners hear of it
bool hkWorld::wants(const hkEntity *first, const hkEntity *second) const {
    if (first->isFixedOrKeyframed() && (first->isFixed() ? second->isFixedOrKeyframed() : !second->isFixed() && second->isFixedOrKeyframed()))
        return false;
    return !m_collisionFilter ||
           m_collisionFilter->isCollisionEnabled(first->m_collidable.m_collisionFilterInfo, second->m_collidable.m_collisionFilterInfo);
}

// first: the body that moved into the other
void hkWorld::addPair(hkEntity *first, hkEntity *second) {
    hkBodyPair &pair = m_pairs[KeyOf(first, second)];
    first->m_nPairs++;
    second->m_nPairs++;
    (first->m_island ? first : second)->m_island->m_track.push_back(&pair);
    const hkShape *a = first->m_collidable.m_shape, *b = second->m_collidable.m_shape;
    if (Rank(a) > Rank(b)) {
        std::swap(a, b);
        std::swap(first, second);
    }
    // Each level of their shapes is put in order again on the way to the parts
    for (const hkShape *p; (p = Inner(a));) {
        a = p;
        if (Rank(a) > Rank(b)) {
            std::swap(a, b);
            pair.flipped = !pair.flipped;
        }
    }
    pair.a = pair.flipped ? second : first;
    pair.b = pair.flipped ? first : second;
}

// Before a pair is erased
void hkWorld::untrack(hkBodyPair &pair) {
    release(pair);
    pair.a->m_nPairs--;
    pair.b->m_nPairs--;
    for (const hkEntity *p : {pair.a, pair.b}) {
        if (!p->m_island)
            continue;
        std::vector<hkBodyPair *> &track = p->m_island->m_track;
        const auto it = std::find(track.begin(), track.end(), &pair);
        if (it == track.end())
            continue;
        *it = track.back();
        track.pop_back();
        p->m_island->m_splitCheckRequested |= pair.a->m_island == pair.b->m_island;
        return;
    }
}

namespace {
// When a box that moves meets or leaves another one: axis by axis, on each the ends of the others in the order it passes them
struct Meeting {
    int turn, axis;
    bool isSecondEnd;
    float way;
    hkEntity *a, *b;
    bool operator<(const Meeting &o) const {
        return std::tie(turn, axis, isSecondEnd, way, a->m_uid, b->m_uid) < std::tie(o.turn, o.axis, o.isSecondEnd, o.way, o.a->m_uid, o.b->m_uid);
    }
};

Meeting Met(hkEntity *a, hkEntity *b, const hkAabb &from, const hkAabb &other) {
    for (int i = 2; i >= 0; i--) {
        if (from.m_min[i] > other.m_max[i])
            return {a->m_sweep, i, false, -other.m_max[i], a, b};
        if (from.m_max[i] < other.m_min[i])
            return {a->m_sweep, i, true, other.m_min[i], a, b};
    }
    return {a->m_sweep, -1, false, 0, a, b};
}

Meeting Left(hkEntity *a, hkEntity *b, const hkAabb &to, const hkAabb &other) {
    for (int i = 0; i < 3; i++) {
        if (to.m_max[i] < other.m_min[i])
            return {a->m_sweep, i, false, -other.m_min[i], a, b};
        if (to.m_min[i] > other.m_max[i])
            return {a->m_sweep, i, true, other.m_max[i], a, b};
    }
    return {a->m_sweep, 3, false, 0, a, b};
}
}  // namespace

// These boxes have moved, one after another: pairs that left each other go, those that met come to the end of the track.
// `known` can be the track itself: it is read to its end before anything changes.
void hkWorld::updatePairs(const std::vector<hkEntity *> &moved, const std::vector<hkBodyPair *> &known,
        std::vector<std::pair<hkEntity *, hkEntity *>> &met) {
    const auto boxAt = [&](const hkEntity *p, int turn) -> const hkAabb & {
        const int proxy = p->m_collidable.m_proxy;
        return p->m_sweep > turn ? m_tree.getBoxBefore(proxy) : m_tree.getBox(proxy);
    };
    knowFilter();
    std::vector<Meeting> left, come;
    for (const hkBodyPair *p : known) {
        hkEntity *a = p->a, *b = p->b;
        const hkAabb &boxA = m_tree.getBox(a->m_collidable.m_proxy), &boxB = m_tree.getBox(b->m_collidable.m_proxy);
        if (boxA.overlaps(boxB))
            continue;
        if (a->m_sweep < 0 || (b->m_sweep >= 0 && b->m_sweep < a->m_sweep))
            std::swap(a, b);
        if (const hkAabb &box = m_tree.getBox(a->m_collidable.m_proxy), &other = boxAt(b, a->m_sweep); !box.overlaps(other))
            left.push_back(Left(a, b, box, other));
        else
            left.push_back(Left(b, a, m_tree.getBox(b->m_collidable.m_proxy), box));
    }
    std::sort(left.begin(), left.end());
    for (const Meeting &m : left) {
        untrack(*findPair(m.a, m.b));
        m_pairs.erase(KeyOf(m.a, m.b));
    }
    for (hkEntity *a : moved) {
        if (a->m_collidable.m_proxy < 0)
            continue;
        const hkAabb &box = m_tree.getBox(a->m_collidable.m_proxy);
        come.clear();
        // What `wants` refuses by the kind of motion needs no question
        const unsigned kinds = a->isFixed() ? hkBroadPhaseTree::DYNAMIC : a->isFixedOrKeyframed()
                ? hkBroadPhaseTree::FIXED | hkBroadPhaseTree::DYNAMIC : hkBroadPhaseTree::ANY;
        m_tree.queryNear(a->m_collidable.m_proxy, kinds, [&](const hkCollidable &o) {
            return &o != &a->m_collidable && wants(a, static_cast<hkEntity *>(o.m_owner));
        }, [&](const hkCollidable *c) {
            hkEntity *b = static_cast<hkEntity *>(c->m_owner);
            if (!(a->m_island || b->m_island) || findPair(a, b))
                return;
            if (const hkAabb &other = boxAt(b, a->m_sweep); box.overlaps(other))
                come.push_back(Met(a, b, m_tree.getBoxBefore(a->m_collidable.m_proxy), other));
        });
        std::sort(come.begin(), come.end());
        for (const Meeting &m : come) {
            addPair(m.a, m.b);
            met.emplace_back(m.a, m.b);
        }
    }
}

void hkWorld::collide(const hkStepInfo &step) {
    m_stamp++;
    // First those that were put elsewhere, then what moved by itself, island by island
    std::vector<hkEntity *> warped = m_warped;
    std::erase_if(warped, [](const hkEntity *p) { return p->m_apart; });
    for (hkEntity *p : warped)
        p->m_filterThen = {p->m_collidable.m_collisionFilterInfo, getFilterTable()};
    std::ranges::sort(warped, {}, &hkEntity::m_uid);
    int turn = 0;
    m_swept.clear();
    const auto sweep = [&](hkEntity *p) {
        p->m_sweep = turn++;
        m_swept.push_back(p);
    };
    std::ranges::for_each(warped, sweep);
    for (const hkSimulationIsland *island : busy())
        for (hkEntity *p : island->m_entities)
            if (p->m_sweep < 0)
                sweep(p);
    std::vector<std::pair<hkEntity *, hkEntity *>> met;
    if (!warped.empty()) {
        std::vector<hkBodyPair *> known;
        if (std::ranges::any_of(warped, [](const hkEntity *p) { return p->m_nPairs != 0; }))
            for (auto &it : m_pairs)
                if (it.second.a->m_warped || it.second.b->m_warped)
                    known.push_back(&it.second);
        updatePairs(warped, known, met);
    }
    for (const hkSimulationIsland *island : busy())
        updatePairs(island->m_entities, island->m_track, met);
    for (const auto &m : met)
        if (m.first->m_island && m.second->m_island)
            merge(m.first, m.second);
    for (const hkSimulationIsland *island : busy())
        for (hkBodyPair *p : island->m_track)
            collidePair(*p, step);
    for (hkEntity *p : m_swept)
        p->m_sweep = -1;
    for (hkEntity *p : m_warped)  // those, too, that were put elsewhere meanwhile
        p->m_warped = false;
    m_warped.clear();
}

namespace {
template <typename F>
class Leaves final : public hkLeafVisitor {
public:
    Leaves(const hkGroupFilter *pFilter, uint32_t otherInfo, F f) : m_filter(pFilter), m_otherInfo(otherInfo), m_f(f) {}
    bool wants(const hkCdBody &, uint32_t childInfo) override {
        return !m_filter || !childInfo || m_filter->isCollisionEnabled(m_otherInfo, childInfo);
    }
    void leaf(const hkConvexShape &shape, const hkCdBody &body) override { m_f(shape, body); }

private:
    const hkGroupFilter *m_filter;
    const uint32_t m_otherInfo;
    F m_f;
};
}  // namespace

void hkSimpleShapePhantom::setPositionAndLinearCast(const hkVector4 &kFrom, const hkLinearCastInput &input,
        hkClosestCdPointCollector &collector) {
    m_world->catchUp();
    m_transform.m_translation = kFrom;
    const hkConvexShape &shape = *static_cast<const hkConvexShape *>(m_collidable.m_shape);
    const hkGroupFilter *pFilter = m_world->getCollisionFilter();
    hkAabb box, end;
    calcAabb(box);
    hkTransform to = m_transform;
    to.m_translation = input.m_to;
    shape.getAabb(to, 0, end);
    box.include(end);
    std::vector<hkCollidable *> near;
    m_world->m_tree.query(box, near);
    std::sort(near.begin(), near.end(), ByUid);
    const hkPolytope ball = shape.getPolytope();
    const hkVector4 center = m_transform.transform(ball.verts[0]) - kFrom;
    const auto cast = [&](const hkConvexShape &other, const hkCdBody &body) {
        hkCdPoint hit{{}, m_collidable, body};
        float fraction;
        if (!hkCastSphereConvex(kFrom + center, input.m_to + center, ball.radius, other.getPolytope(), *body.m_motion, fraction,
                    hit.m_contact.m_separatingNormal, hit.m_contact.m_position))
            return;
        hit.m_contact.m_separatingNormal.w = fraction;
        hit.m_contact.m_position.w = 0;
        collector.addCdPoint(hit);
    };
    for (const hkCollidable *p : near) {
        if (p == &m_collidable || !p->m_shape || p->m_owner->isPhantom() ||
                (pFilter && !pFilter->isCollisionEnabled(m_collidable.m_collisionFilterInfo, p->m_collisionFilterInfo)))
            continue;
        Leaves visitor(pFilter, m_collidable.m_collisionFilterInfo, cast);
        p->m_shape->forEachLeaf(*p, box, visitor);
    }
    m_world->moved(this);
}

int hkWorld::addContact(hkBodyPair &pair, const hkCdBody &a, const hkCdBody &b, const hkVector4 &position, const hkVector4 &normal) {
    const bool first = pair.contacts.empty();
    if (first)
        pair.master = hold(pair.first(), pair.second(), nullptr, &pair);
    hkContact c{position, normal};
    c.second = !first && !pair.contacts.back().second;
    c.material.m_friction = std::floor(std::sqrt(pair.a->m_friction * pair.b->m_friction) * 256.0f + 0.5f) / 256.0f;
    c.material.m_restitution = std::floor(std::sqrt(pair.a->m_restitution * pair.b->m_restitution) * 128.0f + 0.5f) / 128.0f;
    hkContactPoint point{position, normal};
    pair.asPair(point);
    hkEntity *const bodies[2] = {pair.first(), pair.second()};
    const float speed = (bodies[0]->m_motion.getPointVelocity(point.m_position) -
            bodies[1]->m_motion.getPointVelocity(point.m_position)).dot3(point.m_separatingNormal);
    hkContactPointAddedEvent event{pair.flipped ? b : a, pair.flipped ? a : b, bodies[0], &point, &c.material, speed};
    for (hkEntity *e : bodies) {
        event.m_callbackFiredFrom = e;
        for (hkCollisionListener *l : std::vector(e->m_collisionListeners))
            l->contactPointAddedCallback(event);
    }
    for (hkCollisionListener *l : std::vector(m_collisionListeners))
        l->contactPointAddedCallback(event);
    if (!event.m_accept) {
        if (first)
            release(pair);
        return -1;
    }
    c.id = ++pair.lastId;
    pair.contacts.push_back(c);
    pair.regrouped = true;
    return c.id;
}

void hkWorld::removeContact(hkBodyPair &pair, int id) {
    const auto it = std::find_if(pair.contacts.begin(), pair.contacts.end(), [&](const hkContact &c) { return c.id == id; });
    if (it == pair.contacts.end())
        return;
    const auto next = pair.contacts.erase(it);
    if (next != pair.contacts.end())
        next->second = false;
    pair.regrouped = true;
    if (pair.contacts.empty())
        release(pair);
}

namespace {
void Finish(hkSolverRow &r) {
    float k = 0;
    r.movesA = r.a && !r.a->isFixedOrKeyframed();
    r.movesB = r.b && !r.b->isFixedOrKeyframed();
    if (r.a) {
        r.invA = r.a->m_motion.mulInvInertia(r.angularA);
        k += r.angularA.dot3(r.invA) + r.a->m_motion.m_inertiaAndMassInv.w * r.linear.lengthSquared3();
    }
    if (r.b) {
        r.invB = r.b->m_motion.mulInvInertia(r.angularB);
        k += r.angularB.dot3(r.invB) + r.b->m_motion.m_inertiaAndMassInv.w * r.linear.lengthSquared3();
    }
    r.invMass = 1.0f / (k + FLT_EPSILON);
}

void Apply(const hkSolverRow &r, float impulse) {
    if (r.movesA) {
        r.a->m_motion.m_linearVelocity += r.linear * (impulse * r.a->m_motion.m_inertiaAndMassInv.w);
        r.a->m_motion.m_angularVelocity += r.invA * impulse;
    }
    if (r.movesB) {
        r.b->m_motion.m_linearVelocity -= r.linear * (impulse * r.b->m_motion.m_inertiaAndMassInv.w);
        r.b->m_motion.m_angularVelocity += r.invB * impulse;
    }
}

float Speed(const hkSolverRow &r) {
    float v = 0;
    if (r.a)
        v += r.linear.dot3(r.a->m_motion.m_linearVelocity) + r.angularA.dot3(r.a->m_motion.m_angularVelocity);
    if (r.b)
        v += r.angularB.dot3(r.b->m_motion.m_angularVelocity) - r.linear.dot3(r.b->m_motion.m_linearVelocity);
    return v;
}
// Solves two rows of the same bodies at once: their masses together, and what one does for the other. Two touches count a
// little less for each other, so that two in one place can still be solved.
void Couple(hkSolverRow *r, float &cross, float share = 1) {
    float off = r[0].angularB.dot3(r[1].invB) + r[0].angularA.dot3(r[1].invA) +
                r[0].linear.dot3(r[1].linear) * (r[0].a->m_motion.m_inertiaAndMassInv.w + r[0].b->m_motion.m_inertiaAndMassInv.w);
    off *= share;
    const float a = 1.0f / r[0].invMass, b = 1.0f / r[1].invMass, det = 1.0f / (a * b - off * off);
    r[0].invMass = b * det;
    r[1].invMass = a * det;
    cross = -off * det;
}
}  // namespace

// A contact that is new or was too deep has its depth let be: it goes into the slack, which wears off slowly
void hkWorld::buildContact(hkBodyPair &pair, const hkStepInfo &step) {
    const float dt = step.m_deltaTime, part = dt / static_cast<float>(m_solverIterations);
    const hkMotion &ma = pair.first()->m_motion, &mb = pair.second()->m_motion;
    hkContactRows rows;
    rows.first = static_cast<int>(m_contactRows.size());
    hkVector4 middle, normal;
    float pushed = 0, friction = 0;
    std::vector<hkVector4> positions;
    auto add = [&](const hkVector4 &linear, const hkVector4 &angularA, const hkVector4 &angularB, float way) -> hkSolverRow & {
        hkSolverRow &r = m_contactRows.emplace_back();
        r.a = pair.first();
        r.b = pair.second();
        r.linear = linear;
        r.angularA = angularA;
        r.angularB = angularB;
        r.target = -way / part;
        Finish(r);
        return r;
    };
    auto along = [&](const hkVector4 &at, const hkVector4 &n, float way) -> hkSolverRow & {
        return add(n, (at - ma.m_centerOfMass).cross(n), -(at - mb.m_centerOfMass).cross(n), way);
    };
    for (hkContact &p : pair.contacts) {
        hkContactPoint at{p.position, p.normal};
        pair.asPair(at);
        const float distance = at.m_separatingNormal.w;
        const hkVector4 n(at.m_separatingNormal.x, at.m_separatingNormal.y, at.m_separatingNormal.z);
        if (p.fresh) {
            p.fresh = false;
            const float v = (ma.getPointVelocity(at.m_position) - mb.getPointVelocity(at.m_position)).dot3(n);
            const float bounce = p.material.m_restitution;
            p.impulse = -0.2f * v * (1 + bounce) / (ma.m_inertiaAndMassInv.w + mb.m_inertiaAndMassInv.w + 1e-10f);
            p.left = 1.3f * bounce * v * part;
            p.slack = distance - p.left;
        }
        const float wear = std::min(dt, p.slack * -0.05f);
        float way = distance - p.slack;
        const float more = p.left - way;
        way -= wear;
        p.slack += wear;
        if (more > 2 * wear + 0.001f) {
            p.slack -= more;
            way += more;
        }
        p.slack = std::min(p.slack, 0.0f);
        if (std::fabs(way) < 1e-10f)
            way = 0;
        along(at.m_position, n, way).point = &p;
        middle += at.m_position;
        normal += n;
        positions.push_back(at.m_position);
        pushed += p.impulse;
        friction += p.material.m_friction;
    }
    rows.nPoints = static_cast<int>(positions.size());
    if (!rows.nPoints)
        return;
    const float share = 1.0f / static_cast<float>(rows.nPoints);
    middle *= share;
    rows.maxImpulse = pushed * friction * share / static_cast<float>(m_solverIterations);
    if (rows.maxImpulse > 0) {
        const float whole = normal.lengthSquared3();
        if (whole * share * share <= 0.9999f && whole > 0.1f)
            normal.normalize3();
        else
            normal = m_contactRows[rows.first].linear;
        static const hkVector4 s_Axes[4] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {}};
        hkVector4 t = s_Axes[pair.axis].cross(normal);
        if (t.lengthSquared3() <= 0.1f) {
            const float x = std::fabs(normal.x), y = std::fabs(normal.y), z = std::fabs(normal.z);
            pair.axis = x < y ? (x < z ? 0 : 2) : (y < z ? 1 : 2);
            pair.slid[0] = pair.slid[1] = 0;
            t = s_Axes[pair.axis].cross(normal);
        }
        t.normalize3();
        rows.friction = true;
        rows.errors = pair.slid;
        along(middle, normal.cross(t), pair.slid[0]);
        along(middle, t, pair.slid[1]);
        Couple(m_contactRows.data() + rows.first + rows.nPoints, rows.cross);
        if (rows.nPoints > 1) {
            if (pair.regrouped) {
                pair.radius = 0;
                for (const hkVector4 &p : positions)
                    pair.radius += (p - middle).length3();
                pair.radius *= share;
                pair.regrouped = pair.radius < 1e-6f;
            }
            if (!pair.regrouped) {
                rows.radius = pair.radius;
                add({}, normal, -normal, pair.slid[2]).invMass /= rows.radius;
            }
        }
    }
    m_contacts.push_back(rows);
}

// An island that nothing holds takes the step in one: speed, then place. One with rows takes it in parts (solveIsland).
void hkWorld::solve(const hkStepInfo &step) {
    const float dt = step.m_deltaTime;
    m_rows.clear();
    m_contactRows.clear();
    m_contacts.clear();
    m_order.clear();
    m_moves.clear();
    m_islandRows.clear();
    std::vector<hkConstraintInstance *> solved;
    const auto damp = [dt](hkMotion &m) {
        m.m_linearVelocity *= std::max(0.0f, 1.0f - dt * m.m_linearDamping);
        m.m_angularVelocity *= std::max(0.0f, 1.0f - dt * m.m_angularDamping);
    };
    for (size_t n = busy().size(); n--;) {  // from the last to the first
        hkSimulationIsland *const island = m_busy[n];
        island->m_held = false;
        for (const hkEntity *p : island->m_entities)
            for (const auto &held : p->m_held)
                island->m_held |= held.joint || !(held.pair->a->isFixedOrKeyframed() && held.pair->b->isFixedOrKeyframed());
        if (!island->m_held)
            continue;
        hkIslandRows part;
        const auto mark = [&](size_t hkIslandRows::Range::*side) {
            part.joints.*side = m_rows.size();
            part.contacts.*side = m_contacts.size();
            part.contactRows.*side = m_contactRows.size();
            part.order.*side = m_order.size();
            part.bodies.*side = m_moves.size();
        };
        mark(&hkIslandRows::Range::first);
        for (hkEntity *p : island->m_entities)
            if (!p->isFixedOrKeyframed()) {
                damp(p->m_motion);  // before the contacts look at the speeds
                m_moves.push_back({&p->m_motion, {}, {}});
            }
        for (hkEntity *p : island->m_entities)
            for (const auto &held : p->m_held) {
                if (held.joint) {
                    hkRowBuilder rows(*held.joint, step, m_rows);
                    held.joint->m_data->build(rows, *held.joint);
                    solved.push_back(held.joint);
                    m_order.push_back({false, static_cast<int>(m_rows.size())});
                } else if (!(held.pair->a->isFixedOrKeyframed() && held.pair->b->isFixedOrKeyframed())) {
                    const size_t before = m_contacts.size();
                    buildContact(*held.pair, step);
                    if (m_contacts.size() > before)
                        m_order.push_back({true, static_cast<int>(before)});
                }
            }
        mark(&hkIslandRows::Range::end);
        m_islandRows.push_back(part);
    }
    m_pushes.assign(m_contactRows.size(), 0.0f);
    for (hkEntity *p : awake()) {
        hkMotion &m = p->m_motion;
        if (!p->isFixedOrKeyframed()) {
            if (p->m_island->m_held)
                continue;
            m.m_linearVelocity += m_gravity * dt;
            damp(m);
        }
        m.integrate(dt, m.m_linearVelocity, m.m_angularVelocity);
    }
    if (!m_apart.empty())
        m_due.push_back({dt, true});

    // Worth another thread's time. The largest come first
    constexpr size_t WORTH_IT = 32;
    size_t rows = 0, most = 0;
    for (const hkIslandRows &island : m_islandRows) {
        rows += island.size();
        most = std::max(most, island.size());
    }
    m_nextIsland = 0;
    struct Task {
        hkWorld *world;
        float dt;
    } task{this, dt};
    bool beside = m_beside && rows - most >= WORTH_IT;
    if (beside) {
        std::ranges::sort(m_islandRows, std::ranges::greater(), &hkIslandRows::size);
        beside = m_beside->Offer([](void *p) { static_cast<Task *>(p)->world->solveIslands(static_cast<Task *>(p)->dt); }, &task);
    }
    solveIslands(dt);
    if (beside)
        m_beside->TakeBack();
    for (hkConstraintInstance *c : solved)
        c->m_data->solved(*c, dt);
}

void hkWorld::solveIslands(float dt) {
    for (size_t i; (i = m_nextIsland.fetch_add(1, std::memory_order_relaxed)) < m_islandRows.size();)
        solveIsland(m_islandRows[i], dt);
}

// Each part of the step adds its share of the gravity and goes over the rows once, and what it moved is off what is left of
// their ways; the bodies move by the mean of the speeds.
void hkWorld::solveIsland(const hkIslandRows &island, float dt) {
    const std::span<hkSolverRow> joints(m_rows.data() + island.joints.first, m_rows.data() + island.joints.end),
            contactRows(m_contactRows.data() + island.contactRows.first, m_contactRows.data() + island.contactRows.end);
    const std::span<const hkContactRows> contacts(m_contacts.data() + island.contacts.first, m_contacts.data() + island.contacts.end);
    const std::span<const std::pair<bool, int>> order(m_order.data() + island.order.first, m_order.data() + island.order.end);
    const std::span<hkHeldBody> bodies(m_moves.data() + island.bodies.first, m_moves.data() + island.bodies.end);
    for (hkSolverRow &r : joints) {
        Finish(r);
        const float parts = static_cast<float>(m_solverIterations);
        r.target *= parts;
        r.targetMax *= parts;
        r.maxImpulse /= parts;
        if (r.tau == 0)
            r.tau = r.kind == hkSolverRow::FRICTION ? m_solverTau * 0.5f : m_solverTau;
        if (r.damp == 0)
            r.damp = m_solverDamp;
        *r.impulse = 0;
    }

    const float part = 1.0f / static_cast<float>(m_solverIterations);
    const hkVector4 pull = m_gravity * (dt * part);
    auto missing = [&](const hkSolverRow &r, float tau) { return r.target * tau - Speed(r) * m_solverDamp; };
    const auto solveJoint = [&](size_t from, size_t to) {
        for (; from < to; from++) {
            hkSolverRow &r = m_rows[from];
            const float speed = Speed(r) * r.damp, push = r.invMass * r.share;
            r.target += r.recovery;
            float x = (r.target * r.tau - speed) * push;
            if (r.kind == hkSolverRow::LIMIT) {
                const float back = (r.targetMax * r.tau - speed) * push;
                x = x > 0 ? x : std::min(back, 0.0f);
            } else if (r.kind != hkSolverRow::PLAIN && std::fabs(x) > r.maxImpulse) {
                const float scale = r.maxImpulse / std::fabs(x);
                x *= scale;
                r.target *= scale;
            }
            *r.impulse += x;
            Apply(r, x);
        }
    };
    const auto solveContact = [&](const hkContactRows &c) {
        hkSolverRow *r = m_contactRows.data() + c.first;
        float *push = m_pushes.data() + c.first;
        auto apply = [&](int k, float impulse) {
            Apply(r[k], impulse);
            push[k] += impulse;
        };
        for (int k = 0; k < c.nPoints; k++) {
            const float a = missing(r[k], m_solverTau);
            if (k + 1 == c.nPoints || !r[k + 1].point->second) {
                if (a > 0)
                    apply(k, a * r[k].invMass);
                continue;
            }
            const float b = missing(r[k + 1], m_solverTau);
            hkSolverRow both[2] = {r[k], r[k + 1]};
            float cross;
            Couple(both, cross, 0.99f);
            const float x = a * both[0].invMass + b * cross, y = b * both[1].invMass + a * cross;
            if (x > 0 && y > 0) {
                apply(k, x);
                apply(k + 1, y);
            } else if (x <= 0 && b * r[k + 1].invMass > 0) {
                apply(k + 1, b * r[k + 1].invMass);
            } else if (a * r[k].invMass > 0) {
                apply(k, a * r[k].invMass);
            }
            k++;
        }
        if (!c.friction)
            return;
        r += c.nPoints;
        push += c.nPoints;
        const float tau = m_solverTau * 0.5f, a = missing(r[0], tau), b = missing(r[1], tau);
        float x = a * r[0].invMass + b * c.cross, y = b * r[1].invMass + a * c.cross;
        float z = c.radius > 0 ? missing(r[2], tau) * r[2].invMass : 0;
        const float sum = x * x + y * y + z * z;
        if (sum > c.maxImpulse * c.maxImpulse) {
            const float scale = c.maxImpulse / std::sqrt(sum);
            x *= scale;
            y *= scale;
            z *= scale;
            for (int k = 0; k < (c.radius > 0 ? 3 : 2); k++)
                r[k].target *= scale;
        }
        apply(0, x);
        apply(1, y);
        if (c.radius > 0)
            apply(2, z * c.radius);
    };
    for (int i = 0; i < m_solverIterations; i++) {
        for (hkHeldBody &h : bodies)
            h.motion->m_linearVelocity += pull;
        size_t next = island.joints.first;
        for (const auto &[contact, n] : order) {
            if (contact) {
                solveContact(m_contacts[n]);
            } else {
                solveJoint(next, n);
                next = n;
            }
        }
        // What hardly moves comes to rest: slow bodies lose some speed in each part, very slow ones all of it
        for (hkHeldBody &h : bodies) {
            hkVector4 &v = h.motion->m_linearVelocity, &w = h.motion->m_angularVelocity;
            const hkVector4 turn = h.motion->m_transform.m_rotation.transposed(w);
            float most = 0;
            for (int k = 0; k < 3; k++)
                most = std::max(most, std::fabs(v[k]) * 11.1111116f + std::fabs(turn[k]) * 12.3456793f);
            if (most <= 0.05f) {
                v = w = hkVector4();
                continue;
            }
            if (most <= 1) {
                v *= 0.968f;
                w *= 0.968f;
            }
            h.linear += v;
            h.angular += w;
        }
        for (const std::span<hkSolverRow> &rows : {joints, contactRows})
            for (hkSolverRow &r : rows) {
                const float speed = Speed(r);
                r.target -= speed;
                r.targetMax -= speed;
            }
    }
    for (const hkSolverRow &r : joints)
        if (r.left)
            *r.left = r.target * dt * part;
    size_t row = 0;
    for (const hkContactRows &c : contacts) {
        row = c.first;
        for (int k = 0; k < c.nPoints; k++, row++)
            m_contactRows[row].point->impulse = m_pushes[row], m_contactRows[row].point->left = -m_contactRows[row].target * dt * part;
        for (int k = 0; c.friction && k < (c.radius > 0 ? 3 : 2); k++, row++)
            c.errors[k] = -m_contactRows[row].target * dt * part;
    }
    for (hkHeldBody &h : bodies)
        h.motion->integrate(dt, h.linear * part, h.angular * part);
}

// Quiet: no body is farther than the window from where it was at one of the last checks. A turn counts by the body's size.
bool hkWorld::shouldDeactivate(hkSimulationIsland &island, float dt) {
    int window = -1;
    for (int i = 1; i >= 0; i--) {
        island.m_quietTime[i] += dt;
        if (island.m_quietTime[i] > QUIET_WINDOWS[i].period)
            window = i;
    }
    if (window < 0)
        return false;
    const auto &w = QUIET_WINDOWS[window];
    island.m_quietTime[window] -= w.period;
    bool quiet = true;
    for (hkEntity *p : island.m_entities) {
        if (p->m_neverDeactivate) {
            quiet = false;
            continue;
        }
        const hkVector4 d = p->m_motion.m_centerOfMass - p->m_quietPosition[window];
        const hkVector4 q = p->m_motion.m_rotation.m_vec, o = p->m_quietRotation[window].m_vec;
        const float turn = ((q - o).lengthSquared3() + (q.w - o.w) * (q.w - o.w)) * p->m_radius * p->m_radius;
        if (d.lengthSquared3() < w.move * w.move && turn < w.turn * w.turn)
            continue;
        quiet = false;
        p->m_quietPosition[window] = p->m_motion.m_centerOfMass;
        p->m_quietRotation[window] = p->m_motion.m_rotation;
    }
    if (!quiet) {
        island.m_quietChecks[window] = 0;
        return false;
    }
    if (++island.m_quietChecks[window] < QUIET_CHECKS)
        return false;
    island.m_quietChecks[window] = 0;
    return true;
}

// Those of the awake islands that lost a connection
void hkWorld::splitIslands() {
    if (std::ranges::none_of(busy(), &hkSimulationIsland::m_splitCheckRequested))
        return;
    std::map<const hkEntity *, int> index;
    std::vector<int> parent;
    for (const auto &island : m_islands)
        if (island->m_active && island->m_splitCheckRequested)
            for (const hkEntity *p : island->m_entities) {
                index[p] = static_cast<int>(parent.size());
                parent.push_back(static_cast<int>(parent.size()));
            }
    const auto Find = [&](int i) {
        while (parent[i] != i)
            i = parent[i] = parent[parent[i]];
        return i;
    };
    const auto Join = [&](const hkEntity *a, const hkEntity *b) {
        if (!a || !b || !a->m_island || a->m_island != b->m_island)
            return;
        const auto it = index.find(a);
        if (it == index.end())
            return;
        const int x = Find(it->second), y = Find(index[b]);
        parent[std::max(x, y)] = std::min(x, y);
    };
    for (const auto &it : m_pairs)
        Join(it.second.a, it.second.b);
    for (const hkConstraintInstance *c : m_constraints)
        Join(c->m_entities[0], c->m_entities[1]);
    for (hkAction *p : m_actions) {
        std::vector<hkEntity *> on;
        p->getEntities(on);
        for (size_t i = 1; i < on.size(); i++)
            Join(on[0], on[i]);
    }
    for (size_t n = m_sorted[true].size(); n-- > 0;) {
        hkSimulationIsland *island = m_sorted[true][n];
        if (!island->m_splitCheckRequested)
            continue;
        island->m_splitCheckRequested = false;
        const std::vector<hkEntity *> all = std::move(island->m_entities);
        island->m_entities.clear();
        std::map<int, hkSimulationIsland *> parts;
        for (hkEntity *p : all) {
            hkSimulationIsland *&part = parts[Find(index[p])];
            if (!part && parts.size() == 1) {
                part = island;
            } else if (!part) {
                part = &newIsland(true);
            }
            part->m_entities.push_back(p);
            p->m_island = part;
        }
        for (hkBodyPair *p : std::exchange(island->m_track, {}))
            (p->a->m_island ? p->a : p->b)->m_island->m_track.push_back(p);
        for (hkAction *p : std::exchange(island->m_actions, {})) {
            p->m_island = nullptr;
            place(*p);
        }
    }
}

bool hkWorld::isWhole() const {
    std::map<const hkBodyPair *, int> pairs;
    std::map<const hkEntity *, int> in;
    for (const auto &it : m_pairs) {
        pairs[&it.second] = 0;
        in[it.second.a]++;
        in[it.second.b]++;
    }
    if (!std::ranges::all_of(m_entities, [&](const hkEntity *p) { return p->m_nPairs == in[p]; }))
        return false;
    for (const auto &islands : m_sorted)
        for (const hkSimulationIsland *island : islands)
            for (const hkBodyPair *p : island->m_track)
                if (const auto it = pairs.find(p); it == pairs.end() || it->second++ ||
                        (p->a->m_island && p->a->m_island != island) || (p->b->m_island && p->b->m_island != island))
                    return false;
    return std::ranges::all_of(pairs, [](const auto &it) { return it.second == 1; });
}

void hkWorld::maintainIslands(const hkStepInfo &step) {
    splitIslands();
    for (size_t i = busy().size(); i-- > 0;)
        if (hkSimulationIsland &island = *m_busy[i]; shouldDeactivate(island, step.m_deltaTime)) {
            island.m_wanted = false;
            mark(island);
        }
    while (!m_marked.empty()) {
        hkSimulationIsland &island = *m_marked.back();
        m_marked.pop_back();
        island.m_marked = false;
        if (island.m_wanted != island.m_active)
            setIslandActive(island, island.m_wanted);
    }
}

}  // namespace fswth
