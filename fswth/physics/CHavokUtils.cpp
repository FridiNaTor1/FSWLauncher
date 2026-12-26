#include "fswth/physics/CHavokUtils.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstring>

#include "fswth/effects/CDecalManager.h"
#include "fswth/gameobject/GameObject.h"
#include "fswth/libraries/physics/Constraints.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/objects/havok/CRagdoll.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokManager.h"

namespace fswth {

CHavokAnyRayHitCollector::~CHavokAnyRayHitCollector() {}

CHavokClosestRayHitCollector::~CHavokClosestRayHitCollector() {}

void CHavokClosestRayHitCollector::addRayHit(const hkCdBody &cdBody, const hkShapeRayCastOutput &output) {
    if (output.m_hitFraction >= m_rayHit.m_hitFraction)
        return;
    static_cast<hkShapeRayCastOutput &>(m_rayHit) = output;
    m_rayHit.m_rootCollidable = cdBody.getRootCollidable();
    m_rayHit.m_shape = cdBody.m_shape;
    // A triangle lives only for the call: the mesh stands for it
    m_rayHit.m_parentShape =
            cdBody.m_shape && cdBody.m_parent && cdBody.m_shape->getType() == HK_SHAPE_TRIANGLE ? cdBody.m_parent->m_shape : nullptr;
    m_earlyOutHitFraction = output.m_hitFraction;
}

ZeroMatrix convert(const hkTransform &b) {
    ZeroMatrix m;
    b.get4x4ColumnMajor(reinterpret_cast<float *>(&m));
    return m;
}

hkTransform convert(const ZeroMatrix &b) {
    return hkTransform(b);
}

void CHavokAnyRayHitCollector::addRayHit(const hkCdBody &cdBody, const hkShapeRayCastOutput &output) {
    static_cast<hkShapeRayCastOutput &>(m_rayHit) = output;
    m_rayHit.m_rootCollidable = cdBody.getRootCollidable();
    m_earlyOutHitFraction = 0;
}

namespace {
bool RayInput(const ZeroVector3 &p0, const ZeroVector3 &p1, HK_LAYER eLayer, int lFilterGroup, hkWorldRayCastInput &out) {
    if (p0.x == p1.x && p0.y == p1.y && p0.z == p1.z)
        return false;
    out.m_from = hkVector4(p0);
    out.m_to = hkVector4(p1);
    out.m_filterInfo = CHavokUtils::CalcFilterInfo(eLayer, lFilterGroup);
    out.m_enableShapeCollectionFilter = true;
    return true;
}

CHavokBody *CreateBox(const ZeroMatrix &kMatrix, const ZeroVector3 &kDimensions, HK_MATERIAL eMaterial,
        hkMotion::MotionType eMotion) {
    const ZeroQuaternion q(kMatrix);
    hkBoxShape *pShape = new hkBoxShape(hkVector4(kDimensions));
    pShape->m_userData = static_cast<unsigned char>(eMaterial);
    hkRigidBodyCinfo info;
    info.m_position = hkTransform(kMatrix).m_translation;
    info.m_rotation = hkQuaternion(q.x, q.y, q.z, q.s);
    info.m_motionType = eMotion;
    info.m_shape = pShape;
    CHavokBody *pBody = new CHavokBody(info, true);
    pShape->removeReference();
    return pBody;
}
}  // namespace

bool CHavokUtils::CastRay(const ZeroVector3 &p0, const ZeroVector3 &p1, HK_LAYER eLayer, int lFilterGroup) {
    hkWorldRayCastInput input;
    if (!RayInput(p0, p1, eLayer, lFilterGroup, input))
        return false;
    input.m_bAnyHit = true;
    CHavokAnyRayHitCollector hit;
    CHavokManager::Get()._pHKWorld->castRay(input, hit);
    return hit.hasHit();
}

bool CHavokUtils::CastRay(const ZeroVector3 &p0, const ZeroVector3 &p1, CHavokUtils::CCastResult &kResult,
        HK_LAYER eLayer, int lFilterGroup) {
    hkWorldRayCastInput input;
    if (!RayInput(p0, p1, eLayer, lFilterGroup, input))
        return false;
    CHavokManager &kManager = CHavokManager::Get();
    CHavokClosestRayHitCollector collector;
    kManager._pHKWorld->castRay(input, collector);
    if (!collector.hasHit())
        return false;
    const CHavokWorldRayCastOutput &hit = collector.getHit();
    const hkShape *pShape = hit.m_parentShape ? hit.m_parentShape : hit.m_shape;
    if (!pShape)
        return false;
    CHavokBody *pBody = static_cast<CHavokBody *>(static_cast<hkEntity *>(hit.m_rootCollidable->m_owner));
    if (kResult._lMask & 0x20)
        kResult._pBody = pBody;
    if (kResult._lMask & 0x40)
        kResult._pShape = const_cast<hkShape *>(pShape);
    if (kResult._lMask & 1)
        kResult._kPoint = ZeroVector3(p0.x + hit.m_hitFraction * (p1.x - p0.x), p0.y + hit.m_hitFraction * (p1.y - p0.y),
                p0.z + hit.m_hitFraction * (p1.z - p0.z));
    if (kResult._lMask & 2)
        kResult._kNormal = hit.m_normal.zero3();
    if (kResult._lMask & 4)
        kResult._fTime = hit.m_hitFraction;
    if (kResult._lMask & 8)
        kResult._eMaterial = GetShapeMaterial(pShape, hit.m_shapeKey);
    if (kResult._lMask & 0x80)
        kResult._eType = pShape->getType() == HK_SHAPE_MOPP ? CCastResult::TYPE_STATIC : CCastResult::TYPE_DYNAMIC;
    if (kResult._lMask & 0x10) {
        if (kManager.IsStandardMOPP(pShape)) {
            kResult._pObject = kManager._pStandardMOPP->GetPolygonObject(hit.m_shapeKey);
            return true;
        }
        kResult._pObject = pBody->_pReference;
        if (kResult._pObject && kResult._pObject->IsTypeID(CHuman::GetRttiTypeID()))
            if (const CHuman *pHuman = static_cast<CHuman *>(kResult._pObject); pHuman->_bUseRagdoll && pHuman->_pRagdoll)
                kResult._pObject = pHuman->_pRagdoll->GetVisualBone(pBody);
    }
    return true;
}

namespace {
// Counts what CHavokClosestRayHitCollector counts
class CBlockedCollector final : public hkRayHitCollector {
public:
    void addRayHit(const hkCdBody &cdBody, const hkShapeRayCastOutput &output) override {
        if (output.m_hitFraction >= 1.0f)
            return;
        m_pBody = static_cast<const hkEntity *>(cdBody.getRootCollidable()->m_owner);
        m_pMesh = m_pBody->isFixed() && cdBody.m_parent == cdBody.getRootCollidable() &&
                                  cdBody.m_parent->m_shape->getType() == HK_SHAPE_MOPP ? cdBody.getRootCollidable() : nullptr;
        m_key = cdBody.m_shapeKey;
        m_earlyOutHitFraction = 0.0f;
    }
    const hkEntity *m_pBody = nullptr;
    const hkCollidable *m_pMesh = nullptr;  // a fixed one's triangle with the number `m_key` is in the way
    unsigned int m_key = 0;
};

struct KeptAnswer {
    float line[6];
    HK_LAYER eLayer;
    bool bBlocked;
    enum : uint8_t { UNKNOWN, FREE, BLOCKED } eFixed;  // of what is fixed alone; UNKNOWN: something else was in the way first
    hkWorld::RayState state;                           // 0: of a world with nothing in it, as at the start
};
KeptAnswer s_KeptAnswers[128];

// The last triangle that was in the way between two such places. Who asks has moved since the last time, or the one he looks
// at, and mostly it is in the way again: then the one triangle answers instead of the level
struct Blocker {
    uint64_t fixed;             // RayState's: as long as it is the same the body is there
    const hkCollidable *pMesh;  // none yet: null
    unsigned int key;
};
Blocker s_Blockers[128];

Blocker &GetBlocker(const float (&line)[6], HK_LAYER eLayer) {
    constexpr float CELL = 2.0f;
    uint32_t mix = eLayer;
    for (const float f : line)
        mix = (std::rotl(mix, 5) ^ static_cast<uint32_t>(static_cast<int>(f * (1 / CELL)))) * 0x9e3779b1u;
    return s_Blockers[mix >> 25];
}

unsigned int s_nAsked, s_nKept, s_nPart, s_nAgain, s_nCast, s_nWrong;
}  // namespace

bool CHavokUtils::s_bCheckBlocked = false;

bool CHavokUtils::IsBlocked(const ZeroVector3 &p0, const ZeroVector3 &p1, HK_LAYER eLayer) {
    const float line[6] = {p0.x, p0.y, p0.z, p1.x, p1.y, p1.z};
    uint32_t mix = 0;
    for (const float f : line)
        mix = (std::rotl(mix, 5) ^ std::bit_cast<uint32_t>(f)) * 0x9e3779b1u;
    KeptAnswer &kept = s_KeptAnswers[mix >> 25];
    hkWorld &world = *CHavokManager::Get()._pHKWorld;
    const hkWorld::RayState state = world.getStateForRays();
    const bool bSame = kept.state.fixed == state.fixed && kept.eLayer == eLayer && !memcmp(kept.line, line, sizeof(line));
    const bool bKept = bSame && (kept.state.all == state.all || kept.eFixed == KeptAnswer::BLOCKED);
    if (!bKept) {
        CBlockedCollector hit;
        hkWorldRayCastInput input;
        if (RayInput(p0, p1, eLayer, 0, input)) {
            input.m_bAnyHit = true;
            input.m_bSkipFixed = bSame && kept.eFixed == KeptAnswer::FREE;
            Blocker &blocker = GetBlocker(line, eLayer);
            if (!input.m_bSkipFixed && blocker.pMesh && blocker.fixed == state.fixed &&
                    world.meets(input, *blocker.pMesh, blocker.key)) {
                hit.m_pBody = static_cast<const hkEntity *>(blocker.pMesh->m_owner);
                s_nAgain++;
            } else {
                world.castRay(input, hit);
                if (hit.m_pMesh)
                    blocker = {state.fixed, hit.m_pMesh, hit.m_key};
                s_nCast++;
            }
        }
        memcpy(kept.line, line, sizeof(line));
        kept.eLayer = eLayer;
        kept.bBlocked = hit.m_pBody;
        if (!input.m_bSkipFixed)
            kept.eFixed = !hit.m_pBody ? KeptAnswer::FREE : hit.m_pBody->isFixed() ? KeptAnswer::BLOCKED : KeptAnswer::UNKNOWN;
        s_nPart += input.m_bSkipFixed;
        kept.state = state;
    }
    if (s_bCheckBlocked) {
        CCastResult result;
        s_nAsked++;
        s_nKept += bKept;
        s_nWrong += kept.bBlocked != CastRay(p0, p1, result, eLayer, 0);
    }
    return kept.bBlocked;
}

bool CHavokUtils::ReportBlocked() {
    if (s_nAsked)
        fprintf(stderr,
                "lines of sight: %u asked, %u answers were known, %u for all that is fixed; %u times the same was in the way as before, "
                "%u rays; %u wrong\n",
                s_nAsked, s_nKept, s_nPart, s_nAgain, s_nCast, s_nWrong);
    if (hkWorld::s_nRays)
        fprintf(stderr, "rays: %u gone the long way as well, %u with another end\n", hkWorld::s_nRays, hkWorld::s_nWrongRays);
    return !s_nWrong && !hkWorld::s_nWrongRays;
}

CHavokBody *CHavokUtils::CreateStaticBox(ZeroObject *pObject, const ZeroVector3 &kDimensions, HK_MATERIAL eMaterial) {
    CHavokBody *pBody = CreateStaticBox(pObject->_WorldMtx, kDimensions, eMaterial);
    pBody->_pReference = pObject;
    return pBody;
}

CHavokBody *CHavokUtils::CreateStaticBox(const ZeroMatrix &kMatrix, const ZeroVector3 &kDimensions,
        HK_MATERIAL eMaterial) {
    return CreateBox(kMatrix, kDimensions, eMaterial, hkMotion::MOTION_FIXED);
}

CHavokBody *CHavokUtils::CreateDynamicBox(ZeroObject *pObject, const ZeroVector3 &kDimensions,
        HK_MATERIAL eMaterial) {
    CHavokBody *pBody = CreateDynamicBox(pObject->_WorldMtx, kDimensions, eMaterial);
    pBody->_pReference = pObject;
    return pBody;
}

CHavokBody *CHavokUtils::CreateDynamicBox(const ZeroMatrix &kMatrix, const ZeroVector3 &kDimensions,
        HK_MATERIAL eMaterial) {
    return CreateBox(kMatrix, kDimensions, eMaterial, hkMotion::MOTION_STABILIZED_BOX_INERTIA);
}

void CHavokUtils::InitGroupFilter(hkGroupFilter *filter) {
    // The numbers are HK_LAYERs, the long ones sets of them
    filter->enableCollisionsUsingBitfield(0xfffff, 0xfffff);
    filter->disableCollisionsBetween(1, 0x10);
    filter->disableCollisionsBetween(1, 0x11);
    filter->disableCollisionsBetween(2, 0x11);
    filter->disableCollisionsBetween(3, 0x10);
    filter->disableCollisionsBetween(3, 0x11);
    filter->disableCollisionsUsingBitfield(0x10, 0xfffffffe);
    filter->enableCollisionsBetween(4, 0xe);
    filter->enableCollisionsBetween(4, 9);
    filter->disableCollisionsUsingBitfield(0x20, 0xfffffffe);
    filter->enableCollisionsBetween(5, 3);
    filter->enableCollisionsBetween(5, 10);
    filter->disableCollisionsBetween(6, 6);
    filter->disableCollisionsBetween(6, 1);
    filter->disableCollisionsBetween(6, 2);
    filter->disableCollisionsBetween(6, 7);
    filter->disableCollisionsBetween(6, 10);
    filter->disableCollisionsBetween(6, 0x10);
    filter->disableCollisionsBetween(6, 0x11);
    filter->disableCollisionsBetween(8, 10);
    filter->disableCollisionsBetween(8, 0x11);
    filter->disableCollisionsBetween(8, 6);
    filter->disableCollisionsBetween(7, 10);
    filter->disableCollisionsBetween(7, 0x10);
    filter->disableCollisionsBetween(7, 0x11);
    filter->disableCollisionsBetween(9, 0x10);
    filter->disableCollisionsBetween(9, 0x11);
    filter->disableCollisionsBetween(10, 2);
    filter->disableCollisionsBetween(10, 3);
    filter->disableCollisionsBetween(10, 0x11);
    filter->disableCollisionsBetween(0xb, 3);
    filter->disableCollisionsBetween(0xb, 8);
    filter->disableCollisionsBetween(0xb, 6);
    filter->disableCollisionsBetween(0xb, 9);
    filter->disableCollisionsBetween(0xb, 10);
    filter->disableCollisionsBetween(0xb, 0x10);
    filter->disableCollisionsBetween(0xb, 0x11);
    filter->disableCollisionsUsingBitfield(0x1000, 0xfffffffe);
    filter->enableCollisionsBetween(0xc, 1);
    filter->disableCollisionsUsingBitfield(0x2000, 0xfffffffe);
    filter->enableCollisionsBetween(0xd, 6);
    filter->enableCollisionsBetween(0xd, 8);
    filter->disableCollisionsBetween(0xe, 0x10);
    filter->disableCollisionsBetween(0xe, 0x11);
    filter->disableCollisionsBetween(0xf, 8);
    filter->disableCollisionsBetween(0xf, 6);
    filter->disableCollisionsBetween(0xf, 9);
    filter->disableCollisionsBetween(0xf, 10);
    filter->disableCollisionsBetween(0xf, 0x10);
    filter->disableCollisionsUsingBitfield(0x40000, 0xfffffffe);
    filter->enableCollisionsBetween(0x12, 2);
    filter->enableCollisionsBetween(0x12, 3);
    filter->enableCollisionsBetween(0x12, 7);
    filter->enableCollisionsBetween(0x12, 8);
    filter->enableCollisionsBetween(0x12, 10);
    filter->disableCollisionsUsingBitfield(0x80000, 0xfffffffe);
    filter->enableCollisionsBetween(0x13, 1);
    filter->enableCollisionsBetween(0x13, 0x11);
    filter->enableCollisionsBetween(0x13, 4);
    filter->enableCollisionsBetween(0x13, 5);
}

CHavokBody *CHavokUtils::GetRigidBody(const ZeroObject *pObject) {
    return pObject->IsTypeID(CGameObject::GetRttiTypeID()) ? static_cast<const CGameObject *>(pObject)->_pRigidBody : nullptr;
}

HK_MATERIAL CHavokUtils::GetPropMaterial(const CProp *pProp) {
    const hkShape *pShape = pProp->_pRigidBody ? pProp->_pRigidBody->m_collidable.m_shape : nullptr;
    return pShape ? GetShapeMaterial(pShape, 0) : HK_MATERIAL_NONE;
}

ZeroObject *CHavokUtils::GetEntityReference(const hkEntity *pEntity) {
    return pEntity ? static_cast<const CHavokBody *>(pEntity)->_pReference : nullptr;
}

HK_MATERIAL CHavokUtils::GetShapeMaterial(const hkShape *pShape, unsigned int kShapeKey) {
    if (pShape->getType() == HK_SHAPE_MOPP && kShapeKey != HK_INVALID_SHAPE_KEY)
        return static_cast<HK_MATERIAL>(static_cast<const hkMoppBvTreeShape *>(pShape)->getMesh()->getTriangleInfo(kShapeKey) >> 12);
    return static_cast<HK_MATERIAL>(pShape->m_userData & 0xff);
}

float CHavokUtils::GetEntityEffectTimer(const hkEntity *pEntity) {
    return static_cast<const CHavokBody *>(pEntity)->_fEffectTimer;
}

float CHavokUtils::GetEntityGoawayTimer(const hkEntity *pEntity) {
    return pEntity->getProperty(0x2002).m_float;
}

uint32_t CHavokUtils::GetEntityStateFlag(const hkEntity *pEntity, const uint32_t lMask) {
    return pEntity ? static_cast<const CHavokBody *>(pEntity)->GetFlags(lMask) : 0;
}

HK_LAYER CHavokUtils::GetEntityFilterLayer(const hkEntity *pEntity) {
    return static_cast<HK_LAYER>(pEntity->m_collidable.m_collisionFilterInfo & 0x1f);
}

uint32_t CHavokUtils::GetEntityFilterGroup(const hkEntity *pEntity) {
    return pEntity->m_collidable.m_collisionFilterInfo >> 16;
}

namespace {
bool FindShape(const hkShape *pShape, const hkShape *pWanted, const hkTransform &t, hkTransform &out) {
    if (!pShape)
        return false;
    if (pShape == pWanted) {
        out = t;
        return true;
    }
    hkTransform child;
    if (pShape->getType() == HK_SHAPE_TRANSFORM) {
        const hkTransformShape *p = static_cast<const hkTransformShape *>(pShape);
        child.setMul(t, p->m_transform);
        return FindShape(p->m_childShape, pWanted, child, out);
    }
    if (pShape->getType() == HK_SHAPE_CONVEX_TRANSFORM || pShape->getType() == HK_SHAPE_CONVEX_TRANSLATE) {
        const hkConvexTransformShape *p = static_cast<const hkConvexTransformShape *>(pShape);
        child.setMul(t, p->m_transform);
        return FindShape(p->m_childShape, pWanted, child, out);
    }
    if (pShape->getType() == HK_SHAPE_LIST)
        for (const hkListShape::ChildInfo &c : static_cast<const hkListShape *>(pShape)->m_childInfo)
            if (FindShape(c.m_shape, pWanted, t, out))
                return true;
    return false;
}
}  // namespace

ZeroMatrix CHavokUtils::GetShapeMatrix(const CHavokBody *pBody, const hkShape *pShape) {
    hkTransform t;
    return FindShape(pBody->m_collidable.m_shape, pShape, pBody->getTransform(), t) ? convert(t) : GetIdentityMatrix();
}

void CHavokUtils::SetShapeMaterial(hkShape *pShape, HK_MATERIAL eMaterial) {
    pShape->m_userData = (pShape->m_userData & ~0xffu) | (eMaterial & 0xff);
}

void CHavokUtils::SetEntityEffectTimer(hkEntity *pEntity, const float fNewTimer) {
    static_cast<CHavokBody *>(pEntity)->_fEffectTimer = fNewTimer;
}

void CHavokUtils::SetEntityGoawayTimer(hkEntity *pEntity, const float fNewTimer) {
    if (pEntity->hasProperty(0x2002))
        pEntity->editProperty(0x2002, hkPropertyValue(fNewTimer));
    else if (fNewTimer != 0.0f)
        pEntity->addProperty(0x2002, hkPropertyValue(fNewTimer));
}

void CHavokUtils::SetEntityReference(hkEntity *pEntity, ZeroObject *pNewReference) {
    static_cast<CHavokBody *>(pEntity)->_pReference = pNewReference;
}

void CHavokUtils::SetEntityStateFlag(hkEntity *pEntity, const uint32_t lNewFlags, const uint32_t lMask) {
    static_cast<CHavokBody *>(pEntity)->SetFlags(lNewFlags, lMask);
}

namespace {
void SetFilterInfo(hkEntity *pEntity, uint32_t lInfo) {
    if (pEntity->m_collidable.m_collisionFilterInfo == lInfo)
        return;
    pEntity->m_collidable.m_collisionFilterInfo = lInfo;
    if (pEntity->m_world)
        pEntity->m_world->updateCollisionFilterOnEntity(pEntity);
    CHavokManager::Get().RegisterModifiedBody(static_cast<CHavokBody *>(pEntity));
}
}  // namespace

void CHavokUtils::SetEntityFilterLayer(hkEntity *pEntity, HK_LAYER eLayer) {
    SetFilterInfo(pEntity, (pEntity->m_collidable.m_collisionFilterInfo & 0xffff0000) | eLayer);
}

void CHavokUtils::SetEntityFilterGroup(hkEntity *pEntity, int lGroup) {
    SetFilterInfo(pEntity, (pEntity->m_collidable.m_collisionFilterInfo & 0x1f) | static_cast<uint32_t>(lGroup) << 16);
}

void CHavokUtils::SetEntityFilterLayerAndGroup(hkEntity *pEntity, HK_LAYER eLayer, int lGroup) {
    SetFilterInfo(pEntity, CalcFilterInfo(eLayer, lGroup));
}

uint32_t CHavokUtils::CalcFilterInfo(HK_LAYER eLayer, int lGroup) {
    return static_cast<uint32_t>(lGroup) << 16 | eLayer;
}

static void ActivateBody(CHavokBody *pHavokBody, int lFlags) {
    lFlags &= pHavokBody->_lFlags;
    if (lFlags & 1) {
        if (!pHavokBody->m_world)
            CHavokUtils::AttachBodyAndConstraints(pHavokBody, true);
    } else if ((lFlags & 0x38) && pHavokBody->isFixed() && pHavokBody->getStoredDynamicMotion()) {
        CHavokUtils::AttachConstraints(pHavokBody);
        pHavokBody->setMotionType(hkMotion::MOTION_DYNAMIC);
        CHavokUtils::TriggerActivationCallback(pHavokBody);
    }
}

static void ActivateObject(ZeroObject *pObject, int lFlags) {
    if (CHavokBody *pBody = CHavokUtils::GetRigidBody(pObject))
        ActivateBody(pBody, lFlags);
    for (ZeroObject *p = pObject->GetChild(); p; p = p->GetSibling())
        if (!(p->_Flags & 0x400) && !p->IsTypeID(CProp::GetRttiTypeID()))
            ActivateObject(p, lFlags);
}

void CHavokUtils::ActivateBullet(ZeroObject *pObject) {
    ActivateObject(pObject, 8);
}

void CHavokUtils::ActivateBullet(CHavokBody *pRigidBody) {
    ActivateBody(pRigidBody, 8);
}

void CHavokUtils::ActivateExplosion(ZeroObject *pObject) {
    ActivateObject(pObject, 0x10);
}

void CHavokUtils::ActivateExplosion(CHavokBody *pRigidBody) {
    ActivateBody(pRigidBody, 0x10);
}

void CHavokUtils::ActivateScript(ZeroObject *pObject) {
    ActivateObject(pObject, 0x21);
}

void CHavokUtils::ActivateScript(CHavokBody *pRigidBody) {
    ActivateBody(pRigidBody, 0x21);
}

void CHavokUtils::AttachConstraints(CHavokBody *pHavokBody) {
    for (int i = 0; i < pHavokBody->_kIdleConstraints.GetCount(); i++) {
        hkConstraintInstance *pInstance = pHavokBody->_kIdleConstraints[i];
        if (!pInstance)
            continue;
        CHavokBody *pOther = static_cast<CHavokBody *>(pInstance->m_entities[pInstance->m_entities[0] == pHavokBody]);
        if (!pOther || pOther == pHavokBody || !pOther->m_world)
            continue;
        CHavokManager::Get()._pHKWorld->addConstraint(pInstance);
        pHavokBody->DetachIdleConstraint(pInstance);
        pOther->DetachIdleConstraint(pInstance);
        pOther->RemoveEmptyIdleConstraints();
    }
    pHavokBody->RemoveEmptyIdleConstraints();
}

void CHavokUtils::AttachBodyAndConstraints(CHavokBody *pHavokBody, bool bForce) {
    if ((pHavokBody->_lFlags & 0x400) && !bForce)
        return;
    if (pHavokBody->_pReference)
        pHavokBody->setTransform(convert(pHavokBody->_pReference->_WorldMtx));
    CHavokManager &kManager = CHavokManager::Get();
    kManager._pHKWorld->addEntity(pHavokBody);
    TriggerActivationCallback(pHavokBody);
    kManager.RegisterModifiedBody(pHavokBody);
    AttachConstraints(pHavokBody);
    kManager.RegisterModifiedBody(pHavokBody);
}

void CHavokUtils::DetachBodyAndConstraints(CHavokBody *pRigidBody) {
    if (!pRigidBody || !pRigidBody->_pReference)
        return;
    hkWorld *pWorld = CHavokManager::Get()._pHKWorld;
    const std::vector<hkConstraintInstance *> kInstances = pRigidBody->m_constraints;
    for (auto it = kInstances.rbegin(); it != kInstances.rend(); ++it) {
        hkConstraintInstance *pInstance = *it;
        if (pInstance->m_data->isGeneric() || !pInstance->m_entities[0] || !pInstance->m_entities[1])
            continue;
        for (hkEntity *p : pInstance->m_entities)
            static_cast<CHavokBody *>(p)->AttachIdleConstraint(pInstance);
        pWorld->removeConstraint(pInstance);
    }
    pWorld->removeEntity(pRigidBody);
    CHavokManager::Get().RegisterModifiedBody(pRigidBody);
}

void CHavokUtils::TriggerActivationCallback(hkEntity *pEntity) {
    for (hkEntityActivationListener *p : std::vector(pEntity->m_activationListeners))
        p->entityActivatedCallback(pEntity);
}

void CHavokUtils::TriggerDeactivationCallback(hkEntity *pEntity) {
    for (hkEntityActivationListener *p : std::vector(pEntity->m_activationListeners))
        p->entityDeactivatedCallback(pEntity);
}

bool CHavokUtils::HasBodyMoved(const CHavokBody *pRigidBody) {
    return pRigidBody && !pRigidBody->isFixed() && (pRigidBody->_lFlags >> 8 & 1);
}

bool CHavokUtils::IsPinned(const CHavokBody *pRigidBody) {
    return pRigidBody->hasProperty(0x2003);
}

void CHavokUtils::Pin(CHavokBody *pBody) {
    if (pBody->isFixedOrKeyframed() || !pBody->m_world || IsPinned(pBody))
        return;
    // Upright where it is: 20 cm up and down, a turn of 2.7 degrees, a lean of 14.4
    const hkTransform &t = pBody->getTransform();
    hkGenericConstraintData *pData = new hkGenericConstraintData;
    pData->setInBodySpace(hkVector4(), t.m_translation, {1, 0, 0}, t.m_rotation.m_col0, {0, 1, 0}, t.m_rotation.m_col1);
    pData->setLinearLimit(0, -0.2f, 0.2f);
    pData->setTwistMinAngularLimit(-0.04712389f);
    pData->setTwistMaxAngularLimit(0.04712389f);
    pData->setConeAngularLimit(0.25132743f);
    hkConstraintInstance *pInstance = new hkConstraintInstance(pBody, nullptr, pData);
    pData->removeReference();
    CHavokManager::Get()._pHKWorld->addConstraint(pInstance);
    pBody->addProperty(0x2003, hkPropertyValue(static_cast<void *>(pInstance)));
}

void CHavokUtils::UnPin(CHavokBody *pBody) {
    if (!IsPinned(pBody))
        return;
    hkConstraintInstance *pInstance = static_cast<hkConstraintInstance *>(pBody->removeProperty(0x2003).m_ptr);
    CHavokManager::Get()._pHKWorld->removeConstraint(pInstance);
    pInstance->removeReference();
}

ZeroObject *CHavokUtils::FindRootObject(ZeroObject *pObject) {
    for (ZeroObject *p = pObject; p; p = p->GetParent())
        if ((p->_Flags & 0x600) || p->IsTypeID(CAnimProp::GetRttiTypeID()) || p->IsTypeID(CProp::GetRttiTypeID()))
            return p;
    return pObject;
}

CHavokBody *CHavokUtils::FindRootBody(CHavokBody *pRootBody) {
    for (ZeroObject *p = pRootBody->_pReference; p; p = p->GetParent()) {
        if (!p->IsTypeID(CGameObject::GetRttiTypeID()))
            continue;
        if (CHavokBody *pBody = static_cast<CGameObject *>(p)->_pRigidBody)
            pRootBody = pBody;
        if ((p->_Flags & 0x600) || p->IsTypeID(CAnimProp::GetRttiTypeID()) || p->IsTypeID(CProp::GetRttiTypeID()))
            break;
    }
    return pRootBody;
}

void CHavokUtils::RemoveConstraints(CHavokBody *pBody) {
    if (CHavokBody::IsHavokBody(pBody))
        pBody->DetachAllIdleConstraints();
    // The original waits here for ever when the body still has constraints in the world
}

const hkShape *CHavokUtils::GetShape(const hkCdBody *pCdBody) {
    const hkCdBody *pRoot = pCdBody->getRootCollidable();
    return pRoot != pCdBody && pRoot->m_shape->getType() == HK_SHAPE_MOPP ? pRoot->m_shape : pCdBody->m_shape;
}

// What to do with a triangle by the corners that are outside (bits): its corners in the order the case wants them
static const int aRemap[8][4] = {{0, 1, 2, 0}, {0, 1, 2, 1}, {1, 0, 2, 1}, {0, 1, 2, 2}, {2, 0, 1, 1}, {0, 2, 1, 2}, {1, 2, 0, 2}, {0, 1, 2, 3}};

int CHavokUtils::GetClippedPolysInProjector(const hkShape *pShape, const ZeroMatrix &kBoxOrientation,
        const ZeroVector3 &kBoxHalfExtents, ZeroVector3 *pOutVertices, int nMaxVertices, HK_MATERIAL *pMaterial,
        bool bMaterialFilter, ZeroVector3 *pNewExtents, ZeroVector3 *pNewCenter) {
    if (pShape->getType() != HK_SHAPE_MOPP)
        return 0;
    const hkMoppBvTreeShape *pMopp = static_cast<const hkMoppBvTreeShape *>(pShape);
    const hkMeshShape *pMesh = pMopp->getMesh();
    std::vector<unsigned int> kKeys;
    pMopp->queryObb(convert(kBoxOrientation), hkVector4(kBoxHalfExtents), 0, kKeys);
    auto material = [&](unsigned int key) { return static_cast<HK_MATERIAL>(pMesh->getTriangleInfo(key) >> 12); };
    if (bMaterialFilter)
        for (size_t i = 0; i < kKeys.size();) {  // the last one takes the place of one that falls out
            if (material(kKeys[i]) == *pMaterial) {
                i++;
                continue;
            }
            kKeys[i] = kKeys.back();
            kKeys.pop_back();
        }
    const hkTransform kBox(kBoxOrientation);
    const float fLimits[2][3] = {{kBoxHalfExtents.x, kBoxHalfExtents.y, kBoxHalfExtents.z},
            {0.0f - kBoxHalfExtents.x, 0.0f - kBoxHalfExtents.y, 0.0f - kBoxHalfExtents.z}};
    auto on = [](ZeroVector3 &v, int axis) -> float & { return axis == 0 ? v.x : axis == 1 ? v.y : v.z; };
    int nOut = 0;
    for (const unsigned int key : kKeys) {
        const HK_MATERIAL eMaterial = material(key);
        if (!bMaterialFilter) {
            if (eMaterial == HK_MATERIAL_GHOST || eMaterial == HK_MATERIAL_CAMERA_ONLY)
                continue;
            if (pMaterial)
                *pMaterial = eMaterial;
        }
        const int nFirst = nOut;
        int nEnd = nOut + 3;
        if (nMaxVertices < nEnd)
            break;
        const unsigned short *pIndex = pMesh->m_part.m_indexBase + key * 4;
        for (int i = 0; i < 3; i++)
            pOutVertices[nFirst + i] = kBox.inverseTransform(hkVector4(pMesh->m_part.m_vertexBase[pIndex[i]])).zero3();
        for (int side = 0; side < 2; side++)
            for (int axis = 0; axis < 3; axis++) {
                const float fLimit = fLimits[side][axis];
                for (int t = nEnd - 3; t >= nFirst; t -= 3) {
                    ZeroVector3 *p = pOutVertices + t;
                    int mask = 0;
                    for (int i = 0; i < 3; i++)
                        if ((fLimit < on(p[i], axis)) != (side == 1))
                            mask |= 1 << i;
                    const int *r = aRemap[mask];
                    auto cut = [&](ZeroVector3 a, ZeroVector3 b) {
                        const float f = (fLimit - on(a, axis)) / (on(b, axis) - on(a, axis));
                        return ZeroVector3(a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f, a.z + (b.z - a.z) * f);
                    };
                    if (r[3] == 0) {  // all inside
                        if (!bMaterialFilter && pMaterial) {
                            *pMaterial = eMaterial;
                            pMaterial = nullptr;
                        }
                    } else if (r[3] == 1) {  // one corner is cut off: two triangles. The original does not check the room.
                        if (nEnd + 3 > nMaxVertices)
                            continue;
                        const ZeroVector3 kOutside = p[r[0]];
                        p[r[0]] = cut(p[r[2]], kOutside);
                        ZeroVector3 *q = pOutVertices + nEnd;
                        q[r[0]] = cut(p[r[1]], kOutside);
                        q[r[2]] = p[r[0]];
                        q[r[1]] = p[r[1]];
                        nEnd += 3;
                    } else if (r[3] == 2) {
                        p[r[0]] = cut(p[r[2]], p[r[0]]);
                        p[r[1]] = cut(p[r[2]], p[r[1]]);
                    } else {  // all outside: the last one takes its place
                        for (int i = 0; i < 3; i++)
                            p[i] = pOutVertices[nEnd - 3 + i];
                        nEnd -= 3;
                    }
                }
            }
        nOut = nEnd;
    }
    if (pNewExtents && nOut > 0) {
        ZeroVector3 kMin = pOutVertices[0], kMax = pOutVertices[0], kHalf, kMiddle;
        for (int axis = 0; axis < 3; axis++) {
            for (int i = 1; i < nOut; i++) {
                on(kMin, axis) = std::min(on(kMin, axis), on(pOutVertices[i], axis));
                on(kMax, axis) = std::max(on(kMax, axis), on(pOutVertices[i], axis));
            }
            on(kMin, axis) = std::max(on(kMin, axis), fLimits[1][axis]);
            on(kMax, axis) = std::min(on(kMax, axis), fLimits[0][axis]);
            on(kHalf, axis) = (on(kMax, axis) - on(kMin, axis)) * 0.5f;
            on(kMiddle, axis) = (on(kMin, axis) + on(kMax, axis)) * 0.5f;
        }
        const float fSize = std::max({kHalf.x, kHalf.y, kHalf.z, 0.001f});
        *pNewExtents = ZeroVector3(fSize, fSize, fSize);
        if (pNewCenter)
            *pNewCenter = kBox.transform(hkVector4(kMiddle)).zero3();
    }
    for (int i = 0; i < nOut; i++)
        pOutVertices[i] = kBox.transform(hkVector4(pOutVertices[i])).zero3();
    return nOut;
}

CHavokAnyRayHitCollector::CHavokAnyRayHitCollector() {}

void CHavokAnyRayHitCollector::reset() {
    m_earlyOutHitFraction = 1.0f;  // inlined
    m_rayHit = {};
}

hkBool CHavokAnyRayHitCollector::hasHit() const {
    return m_rayHit.hasHit();  // inlined
}

const hkWorldRayCastOutput &CHavokAnyRayHitCollector::getHit() const {
    return m_rayHit;  // inlined
}

CHavokClosestRayHitCollector::CHavokClosestRayHitCollector() {}

void CHavokClosestRayHitCollector::reset() {
    m_earlyOutHitFraction = 1.0f;  // inlined
    m_rayHit = {};
}

hkBool CHavokClosestRayHitCollector::hasHit() const {
    return m_rayHit.hasHit();  // inlined
}

const CHavokWorldRayCastOutput &CHavokClosestRayHitCollector::getHit() const {
    return m_rayHit;  // inlined
}

CHavokWorldRayCastOutput::CHavokWorldRayCastOutput() : m_shape(nullptr), m_parentShape(nullptr) {}

void CHavokWorldRayCastOutput::reset() {
    *this = CHavokWorldRayCastOutput();  // inlined
}

CShapeNode::CShapeNode(const hkShape *pShape, const hkTransform *pTransform)
    : _pShape(pShape), _kShapeKey(HK_INVALID_SHAPE_KEY), _pTransform(pTransform) {}

CHavokUtils::CCastResult::CCastResult(uint32_t lMask)
    : _lMask(lMask), _pObject(nullptr), _pBody(nullptr), _pShape(nullptr), _eMaterial(HK_MATERIAL_NONE), _fTime(0),
      _eType(TYPE_NONE) {}

}  // namespace fswth
