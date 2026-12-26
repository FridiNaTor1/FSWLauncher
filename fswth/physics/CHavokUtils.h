#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/physics/World.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

namespace CHavokUtils {

struct CCastResult {
    enum TYPE : int {
        TYPE_NONE, TYPE_STATIC, TYPE_DYNAMIC,
    };

    CCastResult(uint32_t = {});

    uint32_t _lMask;
    ZeroObject *_pObject;
    CHavokBody *_pBody;
    hkShape *_pShape;
    HK_MATERIAL _eMaterial;
    ZeroVector3 _kPoint;
    ZeroVector3 _kNormal;
    float _fTime;
    CHavokUtils::CCastResult::TYPE _eType;
};

bool CastRay(const ZeroVector3 &p0, const ZeroVector3 &p1, HK_LAYER eLayer, int lFilterGroup);
bool CastRay(const ZeroVector3 &p0, const ZeroVector3 &p1, CHavokUtils::CCastResult &kResult, HK_LAYER eLayer,
        int lFilterGroup);
// Whether the line meets anything: the answer of CastRay with a result, for who doesn't need the place. The first thing found is
// enough for it, and answers are kept. As long as nothing in the world has changed they stand: a man who works out his threats anew
// several times in a step asks the same again. And what is fixed needn't be looked at again after that either: a man who stands
// somewhere looks for a wall in front of him at every step
bool IsBlocked(const ZeroVector3 &p0, const ZeroVector3 &p1, HK_LAYER eLayer);
extern bool s_bCheckBlocked;  // each answer is compared with CastRay's
bool ReportBlocked();         // false: some were wrong
CHavokBody *CreateStaticBox(ZeroObject *pObject, const ZeroVector3 &kDimensions, HK_MATERIAL eMaterial);
CHavokBody *CreateStaticBox(const ZeroMatrix &kMatrix, const ZeroVector3 &kDimensions, HK_MATERIAL eMaterial);
CHavokBody *CreateDynamicBox(ZeroObject *pObject, const ZeroVector3 &kDimensions, HK_MATERIAL eMaterial);
CHavokBody *CreateDynamicBox(const ZeroMatrix &kMatrix, const ZeroVector3 &kDimensions, HK_MATERIAL eMaterial);
void InitGroupFilter(hkGroupFilter *filter);
CHavokBody *GetRigidBody(const ZeroObject *pObject);
HK_MATERIAL GetPropMaterial(const CProp *pProp);
ZeroObject *GetEntityReference(const hkEntity *pEntity);
HK_MATERIAL GetShapeMaterial(const hkShape *pShape, unsigned int kShapeKey);
float GetEntityEffectTimer(const hkEntity *pEntity);
float GetEntityGoawayTimer(const hkEntity *pEntity);
uint32_t GetEntityStateFlag(const hkEntity *pEntity, const uint32_t);
HK_LAYER GetEntityFilterLayer(const hkEntity *pEntity);
uint32_t GetEntityFilterGroup(const hkEntity *pEntity);
ZeroMatrix GetShapeMatrix(const CHavokBody *pBody, const hkShape *pShape);
void SetShapeMaterial(hkShape *pShape, HK_MATERIAL eMaterial);
void SetEntityEffectTimer(hkEntity *pEntity, const float fNewTimer);
void SetEntityGoawayTimer(hkEntity *pEntity, const float fNewTimer);
void SetEntityReference(hkEntity *pEntity, ZeroObject *pNewReference);
void SetEntityStateFlag(hkEntity *pEntity, const uint32_t, const uint32_t);
void SetEntityFilterLayer(hkEntity *pEntity, HK_LAYER eLayer);
void SetEntityFilterGroup(hkEntity *pEntity, int lGroup);
void SetEntityFilterLayerAndGroup(hkEntity *pEntity, HK_LAYER eLayer, int lGroup);
uint32_t CalcFilterInfo(HK_LAYER eLayer, int lGroup);
void ActivateBullet(ZeroObject *pObject);
void ActivateBullet(CHavokBody *pRigidBody);
void ActivateExplosion(ZeroObject *pObject);
void ActivateExplosion(CHavokBody *pRigidBody);
void ActivateScript(ZeroObject *pObject);
void ActivateScript(CHavokBody *pRigidBody);
void AttachConstraints(CHavokBody *pHavokBody);
void AttachBodyAndConstraints(CHavokBody *pHavokBody, bool bForce);
void DetachBodyAndConstraints(CHavokBody *pRigidBody);
void TriggerActivationCallback(hkEntity *pEntity);
void TriggerDeactivationCallback(hkEntity *pEntity);
bool HasBodyMoved(const CHavokBody *pRigidBody);
bool IsPinned(const CHavokBody *pRigidBody);
void Pin(CHavokBody *pBody);
void UnPin(CHavokBody *pBody);
ZeroObject *FindRootObject(ZeroObject *pObject);
CHavokBody *FindRootBody(CHavokBody *pRootBody);
void RemoveConstraints(CHavokBody *pBody);
const hkShape *GetShape(const hkCdBody *pCdBody);
int GetClippedPolysInProjector(const hkShape *pShape, const ZeroMatrix &kBoxOrientation,
        const ZeroVector3 &kBoxHalfExtents, ZeroVector3 *pOutVertices, int nMaxVertices, HK_MATERIAL *pMaterial,
        bool bMaterialFilter, ZeroVector3 *pNewExtents, ZeroVector3 *pNewCenter);

}  // namespace CHavokUtils

struct CHavokWorldRayCastOutput : hkWorldRayCastOutput {
    CHavokWorldRayCastOutput(const CHavokWorldRayCastOutput &) = default;
    CHavokWorldRayCastOutput();
    void reset();
    CHavokWorldRayCastOutput &operator=(const CHavokWorldRayCastOutput &) = default;

    const hkShape *m_shape;
    const hkShape *m_parentShape;
};

struct CShapeNode {
    CShapeNode(const hkShape *, const hkTransform *);

    const hkShape *_pShape;
    unsigned int _kShapeKey;
    const hkTransform *_pTransform;
};

class CHavokClosestRayHitCollector : public hkRayHitCollector {
public:
    CHavokClosestRayHitCollector(const CHavokClosestRayHitCollector &) = default;
    CHavokClosestRayHitCollector();
    void reset();
    virtual ~CHavokClosestRayHitCollector();
    hkBool hasHit() const;
    const CHavokWorldRayCastOutput &getHit() const;
    virtual void addRayHit(const hkCdBody &cdBody, const hkShapeRayCastOutput &output);
    CHavokClosestRayHitCollector &operator=(const CHavokClosestRayHitCollector &) = default;

    CHavokWorldRayCastOutput m_rayHit;
};

class CHavokAnyRayHitCollector : public hkRayHitCollector {
public:
    CHavokAnyRayHitCollector(const CHavokAnyRayHitCollector &) = default;
    CHavokAnyRayHitCollector();
    void reset();
    virtual ~CHavokAnyRayHitCollector();
    hkBool hasHit() const;
    const hkWorldRayCastOutput &getHit() const;
    virtual void addRayHit(const hkCdBody &cdBody, const hkShapeRayCastOutput &output);
    CHavokAnyRayHitCollector &operator=(const CHavokAnyRayHitCollector &) = default;

    hkWorldRayCastOutput m_rayHit;
};

ZeroMatrix convert(const hkTransform &b);
hkTransform convert(const ZeroMatrix &b);

}  // namespace fswth
