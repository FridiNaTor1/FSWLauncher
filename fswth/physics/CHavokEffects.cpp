#include "fswth/physics/CHavokEffects.h"

#include <bit>

#include "fswth/effects/CDecalManager.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"

namespace fswth {

static hkWorld *_pWaterWorld;
static CHavokBody *_pWaterBody;
static hkAabbPhantom *_pWaterPhantom;
static CWaterListener *_pWaterListener;

// Newton's method: the same on every platform, which pow is not
static float CubeRoot(float f) {
    if (f <= 0.0f)
        return 0.0f;
    float x = std::bit_cast<float>(std::bit_cast<uint32_t>(f) / 3 + 0x2a508935u);
    for (int i = 0; i < 4; i++)
        x = (x + x + f / (x * x)) / 3.0f;
    return x;
}

// Each floating body is eight balls in the corners of the box that its inertia stands for
void CWaterListener::postSimulationCallback(hkWorld *pWorld, const hkStepInfo &kStepInfo) {
    if (!_pWaterPhantom)
        return;
    const float fWaterLevel = _pWaterPhantom->m_aabb.m_max.y;
    const std::vector<hkCollidable *> kInWater = _pWaterPhantom->getOverlappingCollidables();
    for (const hkCollidable *pCollidable : kInWater) {
        const hkShape *pShape = pCollidable->m_shape;
        if (!pShape || pShape->getType() == HK_SHAPE_PLANE || pCollidable->m_owner->isPhantom())
            continue;
        hkRigidBody *pBody = static_cast<hkRigidBody *>(pCollidable->m_owner);
        if (pBody->isFixedOrKeyframed())
            continue;
        hkAabb kAabb;
        pShape->getAabb(hkTransform(), 0.01f, kAabb);
        if ((kAabb.m_max - kAabb.m_min).length3() * 0.5f == 0.0f)
            continue;
        pBody->m_motion.m_angularDamping = 1.0f;
        hkMatrix3 kInertia;
        pBody->m_motion.getInertiaLocal(kInertia);
        const float fInvMass = 1.0f / pBody->getMass();
        const auto Root = [](float f) { return f <= 0.0f ? 0.0f : Zero_sqrt(f); };
        const float fY2 = (kInertia.m_col0.x - kInertia.m_col1.y + kInertia.m_col2.z) * fInvMass * 6.0f;
        const float fHalfY = Root(fY2) * 0.505f;
        const float fHalfZ = Root(fInvMass * kInertia.m_col0.x * 12.0f - fY2) * 0.505f;
        const float fHalfX = Root(fInvMass * kInertia.m_col2.z * 12.0f - fY2) * 0.505f;
        const float fRadius = CubeRoot(fHalfZ * fHalfY * fHalfX * 8.0f * 3.0f * 0.009947184f);
        const hkVector4 kCorner(fHalfX - fRadius, fHalfY - fRadius, fHalfZ - fRadius);
        static const signed char SIGNS[8][3] = {
            {1, 1, 1}, {-1, 1, 1}, {-1, 1, -1}, {1, 1, -1}, {1, -1, 1}, {-1, -1, 1}, {-1, -1, -1}, {1, -1, -1}};
        const hkTransform kBox(pBody->getTransform().m_rotation, pBody->getCenterOfMassInWorld());
        for (const signed char *pSign : SIGNS)
            ApplyWaterForce(kStepInfo.m_deltaTime, fWaterLevel, pBody,
                    kBox.transform(hkVector4(kCorner.x * pSign[0], kCorner.y * pSign[1], kCorner.z * pSign[2])),
                    fRadius, 1.0f);
    }
}

// The weight of the water a ball displaces
void CWaterListener::ApplyWaterForce(const float fDelta, const float fWaterLevel, hkRigidBody *pBody,
        const hkVector4 &kPosition, const float fRadius, const float fForceScale) {
    const float fDepth = fWaterLevel - (kPosition.y - fRadius);
    if (fDepth <= 0.0f)
        return;
    const float fVolume = fDepth > fRadius * 2.0f ? fRadius * fRadius * fRadius * 4.1887903f :
            (fRadius * 3.0f - fDepth) * (fDepth * fDepth) * 1.0471976f;
    const float fForce = CHavokManager::Get().GetGravity() * fVolume * fForceScale * -1000.0f;
    pBody->activate();
    pBody->applyForce(fDelta, hkVector4(0.0f, fForce, 0.0f), kPosition);
}

void CHavokEffects::EnableWater(float fLevel) {
    CHavokManager &kManager = CHavokManager::Get();
    const hkAabb kWater(hkVector4(-1000.0f, fLevel - 50.0f, -1000.0f), hkVector4(1000.0f, fLevel, 1000.0f));
    if (_pWaterPhantom) {
        _pWaterPhantom->setAabb(kWater);
    } else {
        _pWaterPhantom = new hkAabbPhantom(kWater, HK_LAYER_WATER_PHANTOM);
        kManager.AttachPhantom(_pWaterPhantom);
        _pWaterWorld = _pWaterPhantom->m_world;
        _pWaterWorld->addReference();
        _pWaterListener = new CWaterListener();
        _pWaterWorld->addWorldPostSimulationListener(_pWaterListener);
    }
    const hkVector4 kPosition(0.0f, fLevel - 0.1f, 0.0f);
    if (_pWaterBody) {
        _pWaterBody->setPosition(kPosition);
        return;
    }
    hkShape *pShape = new hkPlaneShape(hkVector4(0.0f, 1.0f, 0.0f, 0.0f),
            hkAabb(hkVector4(-1000.0f, -50.0f, -1000.0f), hkVector4(1000.0f, 0.0f, 1000.0f)));
    CHavokUtils::SetShapeMaterial(pShape, HK_MATERIAL_EX_WATER);
    hkRigidBodyCinfo kInfo;
    kInfo.m_shape = pShape;
    kInfo.m_friction = 1.0f;
    kInfo.m_restitution = 0.0f;
    kInfo.m_mass = 0.0f;
    kInfo.m_position = kPosition;
    kInfo.m_motionType = hkMotion::MOTION_FIXED;
    kInfo.m_collisionFilterInfo = HK_LAYER_WATER_BODY;
    _pWaterBody = new CHavokBody(kInfo, false);
    pShape->removeReference();
    kManager.AttachBody(_pWaterBody, false);
}

void CHavokEffects::DisableWater() {
    if (_pWaterListener) {
        _pWaterWorld->removeWorldPostSimulationListener(_pWaterListener);
        delete _pWaterListener;
        _pWaterListener = nullptr;
        _pWaterWorld->removeReference();
        _pWaterWorld = nullptr;
    }
    if (_pWaterPhantom) {
        CHavokManager::Get().DetachPhantom(_pWaterPhantom);
        _pWaterPhantom->removeReference();
        _pWaterPhantom = nullptr;
    }
    if (_pWaterBody) {
        CHavokManager::Get().DetachBody(_pWaterBody);
        _pWaterBody->removeReference();
        _pWaterBody = nullptr;
    }
}

void CHavokEffects::Cleanup() {
    DisableWater();
}

}  // namespace fswth
