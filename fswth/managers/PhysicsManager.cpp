#include "fswth/managers/PhysicsManager.h"

#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/physics/CPhysWorld.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static bool RayPolygonIntersect(const ZeroVector3 &p0, const ZeroVector3 &p1, const ZeroVector3 *pos, float &t) {
    ZeroVector3 normal = (pos[1] - pos[0]).Cross(pos[2] - pos[0]);
    if (normal.GetLength() < 1e-05f)
        return false;
    normal.Normalize();
    const float d0 = normal.Dot(p0 - pos[0]), d1 = normal.Dot(p1 - pos[0]);
    if ((d0 < 0.0f && d1 < 0.0f) || (d0 > 0.0f && d1 > 0.0f))
        return false;
    const ZeroVector3 way = p1 - p0;
    const float speed = normal.Dot(way), sc = -(speed != 0.0f ? d0 / speed : d0);
    const ZeroVector3 ip = p0 + way * sc;
    bool in = true, out = true;
    for (int i = 0; i < 3; i++) {
        const float side = normal.Dot((ip - pos[i]).Cross(pos[(i + 1) % 3] - pos[i]));
        in &= side <= 0.0f;
        out &= side >= 0.0f;
    }
    if (!in && !out)
        return false;
    t = sc;
    return true;
}

ZeroRenderDescriptor *CPhysicsManager::FindSegment(ZeroVector3 &p1, ZeroVector3 &p2, ZeroObject *&pObj,
        ZeroMaterial *&pMtl) {
    ZeroRenderDescriptor *pOutSegment = nullptr;
    float bestT = 3.4028235e+38f;
    ZeroObject *pRoot = CSceneManager::Get()._pGraphRoot, *obj = pRoot;
    while (obj->GetChild())
        obj = obj->GetChild();
    for (;;) {
        ZeroMesh *pMesh = obj->GetMesh();
        for (short m = 0; pMesh && !obj->IsHidden() && m < pMesh->GetNumPrimitives(); m++) {
            ZeroRenderDescriptor *desc = pMesh->GetPrimitive(m);
            ZeroVertexRecord rec;
            desc->Lock(0, rec);
            for (int n = 0; n + 2 < desc->indexCount; n += 3) {
                ZeroVector3 pos[3];
                for (int k = 0; k < 3; k++)
                    pos[k] = obj->GetWorldMatrixFast().TransformVector(rec.GetPosition(rec.indexArray[n + k]));
                float t;
                if (RayPolygonIntersect(p1, p2, pos, t) && t < bestT) {
                    bestT = t;
                    pObj = obj;
                    pMtl = pMesh->GetMaterial(m);
                    pOutSegment = desc;
                }
            }
            desc->Unlock();
        }
        // The children before their parent
        if (ZeroObject *next = obj->GetSibling()) {
            obj = next;
            while (obj->GetChild())
                obj = obj->GetChild();
        } else {
            obj = obj->GetParent();
        }
        if (!obj)
            return pOutSegment;
    }
}

CPhysicsManager::CPhysicsManager() {
    _HitPoint.x = 0.0f;
    _HitPoint.y = 0.0f;
    _HitPoint.z = 0.0f;
    _pPhysWorld = nullptr;
    _ShowRayhit = false;
    _bGlowbox = false;
}

void CPhysicsManager::Update(float t) {
    _pPhysWorld->Evolve(t);
}

CPhysicsManager &CPhysicsManager::Get() {
    static CPhysicsManager Manager;
    return Manager;
}

void CPhysicsManager::Setup() {
    _dv = ZeroVector3();
    _pPhysWorld = new CPhysicalWorld();
}

void CPhysicsManager::Cleanup() {
    delete _pPhysWorld;
    _pPhysWorld = nullptr;
}

// With bTestSmoke also smoke stops the ray, up to where it met something solid
static bool TraceLayer(const ZeroVector3 &p0, ZeroVector3 p1, ZeroVector3 *pPoint, ZeroVector3 *pNormal, bool bTestSmoke,
        HK_LAYER eLayer) {
    CHavokUtils::CCastResult kResult(pNormal ? 3 : 1);
    const bool bHit = CHavokUtils::CastRay(p0, p1, kResult, eLayer, 0);
    if (bHit) {
        if (pPoint)
            *pPoint = kResult._kPoint;
        if (pNormal)
            *pNormal = kResult._kNormal;
        p1 = kResult._kPoint;
    }
    return (bTestSmoke && CParticleManager::Get().TraceLine(p0, p1, pPoint, pNormal)) || bHit;
}

bool CPhysicsManager::TraceLineNoDyn(ZeroVector3 p0, ZeroVector3 p1, ZeroVector3 *pPoint, ZeroVector3 *pNormal,
        bool bTestSmoke) {
    return TraceLayer(p0, p1, pPoint, pNormal, bTestSmoke, HK_LAYER_RAYCAST_STATICONLY);
}

bool CPhysicsManager::TraceLine(ZeroVector3 p0, ZeroVector3 p1, ZeroVector3 *pPoint, ZeroVector3 *pNormal, bool bTestSmoke,
        bool bCamera) {
    return TraceLayer(p0, p1, pPoint, pNormal, bTestSmoke, bCamera ? HK_LAYER_RAYCAST_CAMERA : HK_LAYER_RAYCAST_DEFAULT);
}

bool CPhysicsManager::IsBlocked(const ZeroVector3 &p0, const ZeroVector3 &p1, bool bTestSmoke) {
    return CHavokUtils::IsBlocked(p0, p1, HK_LAYER_RAYCAST_DEFAULT) ||
           (bTestSmoke && CParticleManager::Get().TraceLine(p0, p1, nullptr, nullptr));
}

bool CPhysicsManager::TraceLine(ZeroVector3 p0, ZeroVector3 p1, ZeroVector3 *pPoint, ZeroVector3 *pNormal, float *pTime) {
    CHavokUtils::CCastResult kResult((pPoint ? 1u : 0u) | (pNormal ? 2u : 0u) | (pTime ? 4u : 0u));
    if (!CHavokUtils::CastRay(p0, p1, kResult, HK_LAYER_RAYCAST_DEFAULT, 0))
        return false;
    if (pPoint)
        *pPoint = kResult._kPoint;
    if (pNormal)
        *pNormal = kResult._kNormal;
    if (pTime)
        *pTime = kResult._fTime;
    return true;
}

CPhysicsManager::~CPhysicsManager() {}

void CPhysicsManager::DebugRender(ZeroCamera *) {
    UNPORTED("CPhysicsManager::DebugRender");  // inlined
}

ZeroVector3 &CPhysicsManager::GetHitPoint() {
    return _HitPoint;  // inlined
}

}  // namespace fswth
