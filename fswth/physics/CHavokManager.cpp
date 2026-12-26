#include "fswth/physics/CHavokManager.h"

#include <algorithm>
#include <bit>
#include <cstring>

#include "engine/once.h"
#include "engine/platform/log.h"
#include "fswth/effects/CDecalManager.h"
#include "fswth/gameobject/GameObject.h"
#include "fswth/import/triangle_tree.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CEffectsManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/havok/CRagdollSkeleton.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokDelayedJob.h"
#include "fswth/physics/CHavokEffects.h"
#include "fswth/physics/CHavokMOPP.h"
#include "fswth/physics/CHavokSystem.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/beside.h"
#include "fswth/runtime/picture.h"
#include "fswth/runtime/unported.h"
#include "fswth/utility/CBitStream.h"
#include "platform/prefetch.h"

namespace fswth {

static const uint32_t collisionSoundMatrix[16][16] = {{1582232575, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0}, {1582232575, 3297190875u, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, {2673060893u, 2673060893u,
        2673060893u, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, {3297190875u, 2673060893u, 2673060893u, 2673060893u, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, {3446420372u, 3297190875u, 2673060893u, 3297190875u, 3446420372u, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0}, {3446420372u, 3297190875u, 2673060893u, 3297190875u, 3446420372u, 3446420372u, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0}, {3446420372u, 3297190875u, 2673060893u, 3297190875u, 3446420372u, 3446420372u,
        3446420372u, 0, 0, 0, 0, 0, 0, 0, 0, 0}, {3446420372u, 3297190875u, 2673060893u, 3297190875u, 3446420372u,
        3446420372u, 3446420372u, 3446420372u, 0, 0, 0, 0, 0, 0, 0, 0}, {1169744779, 1169744779, 2673060893u,
        1169744779, 1169744779, 1169744779, 3446420372u, 1169744779, 1169744779, 0, 0, 0, 0, 0, 0, 0}, {1169744779,
        2673060893u, 2673060893u, 1169744779, 1169744779, 1169744779, 1169744779, 1169744779, 1169744779,
        1169744779, 0, 0, 0, 0, 0, 0}, {3446420372u, 3297190875u, 2673060893u, 3297190875u, 3446420372u,
        3446420372u, 1169744779, 3446420372u, 1169744779, 1169744779, 3446420372u, 0, 0, 0, 0, 0}, {3446420372u,
        3297190875u, 2673060893u, 3297190875u, 3446420372u, 3446420372u, 3446420372u, 3446420372u, 1169744779,
        1169744779, 3446420372u, 3446420372u, 0, 0, 0, 0}, {3446420372u, 3297190875u, 2673060893u, 3297190875u,
        3446420372u, 3446420372u, 3446420372u, 3446420372u, 1169744779, 1169744779, 3446420372u, 3446420372u,
        3446420372u, 0, 0, 0}, {3446420372u, 3297190875u, 2673060893u, 3297190875u, 3446420372u, 3446420372u,
        3446420372u, 3446420372u, 1169744779, 1169744779, 3446420372u, 3446420372u, 3446420372u, 3446420372u, 0, 0},
        {3446420372u, 3297190875u, 2673060893u, 3297190875u, 3446420372u, 3446420372u, 3446420372u, 3446420372u,
        1169744779, 1169744779, 3446420372u, 3446420372u, 3446420372u, 3446420372u, 3446420372u, 0}, {1582232575,
        1582232575, 1582232575, 1582232575, 1582232575, 1582232575, 1582232575, 1582232575, 1582232575, 1582232575,
        1582232575, 1582232575, 1582232575, 1582232575, 1582232575, 1582232575}};
bool CHavokCollisionListener::_bEnabled;
ZeroList<hkEntity *> CHavokCollisionListener::_kEffectEntities;

int ZeroCompare(CHavokBody *const &a, CHavokBody *const &b) {
    return ZeroCompare(a->m_serial, b->m_serial);
}

int ZeroCompare(hkConstraintInstance *const &a, hkConstraintInstance *const &b) {
    return ZeroCompare(a->m_serial, b->m_serial);
}

int ZeroCompare(hkShape *const &a, hkShape *const &b) {
    return ZeroCompare(a->m_serial, b->m_serial);
}

static bool IsMatrixRotated(const ZeroMatrix &kMatrix) {
    return kMatrix[0].x != 1.0f || kMatrix[1].y != 1.0f || kMatrix[2].z != 1.0f;
}

static bool IsMatrixTranslated(const ZeroMatrix &kMatrix) {
    return kMatrix[3].x != 0.0f || kMatrix[3].y != 0.0f || kMatrix[3].z != 0.0f;
}

static bool IsObjectInactive(ZeroObject *pObject) {
    static const CRC s_crcInactive("p_havok_inactive");
    for (; pObject; pObject = pObject->GetParent())
        if (pObject->id == s_crcInactive)
            return true;
    return false;
}

static bool IsObjectMaster(ZeroObject *pObject) {
    static const CRC s_crcMaster("mst_body");
    return pObject && pObject->id == s_crcMaster;
}

static bool IsObjectBreakpoint(ZeroObject *pObject) {
    return pObject->IsTypeID(CProp::GetRttiTypeID()) || pObject->IsTypeID(CAnimProp::GetRttiTypeID()) ||
            pObject->IsTypeID(CHuman::GetRttiTypeID()) || (pObject->_Flags & 0x600) || !pObject->GetParent();
}

static CGameObject *FindRootObject(ZeroObject *pObject) {
    for (; pObject; pObject = pObject->GetParent())
        if (pObject->IsTypeID(CGameObject::GetRttiTypeID()) && IsObjectBreakpoint(pObject))
            return static_cast<CGameObject *>(pObject);
    return nullptr;
}

static ZeroObject *FindObjectByOriginalCRC(ZeroObject *pObject, const CRC crcName) {
    if (!pObject)
        return nullptr;
    if (static_cast<uint32_t>(pObject->_Padding1) == crcName.crc)
        return pObject;
    for (ZeroObject *pChild = pObject->GetChild(); pChild; pChild = pChild->GetSibling())
        if (!IsObjectBreakpoint(pChild))
            if (ZeroObject *pFound = FindObjectByOriginalCRC(pChild, crcName))
                return pFound;
    return nullptr;
}

static CGameObject *GetReferenceObject(ZeroObject *pObject) {
    if (IsObjectMaster(pObject))
        if (CGameObject *pRoot = FindRootObject(pObject))
            return pRoot;
    return pObject->IsTypeID(CGameObject::GetRttiTypeID()) ? static_cast<CGameObject *>(pObject) : nullptr;
}

CHavokManager::CHavokManager()
    : _bTrackModifiedBodies(false), _kWorldMin(-750.0f, -30.0f, -750.0f), _kWorldMax(750.0f, 250.0f, 750.0f),
      _kHKTimerStepper(0.01f) {
    Reset();
}

CHavokManager::~CHavokManager() {
    Cleanup();
}

CHavokManager &CHavokManager::Get() {
    return fsw::Once([]() -> auto & {
        static CHavokManager kManager;
        return kManager;
    });
}

void CHavokManager::Reset() {
    _bTrackModifiedBodies = false;
    _pHKWorld = nullptr;
    _pHKGroupFilter = nullptr;
    _pStandardMOPP = nullptr;
    _pGhostMOPP = nullptr;
    _pCameraMOPP = nullptr;
    _pBreakableListener = nullptr;
    _pCollisionListener = nullptr;
    _lNextRigidBodyID = 1;
    _lNextSystemGroup = 1;
    _lGhostWallGroup = 0;
    _lCharacterGroup = 0;
    _pRagdollSkeleton = nullptr;
}

unsigned short CHavokManager::GetUID() {
    return _lNextRigidBodyID++;
}

bool CHavokManager::Setup() {
    CHavokSystem::Setup();
    _pBreakableListener = new CHavokBreakableListener();
    _pCollisionListener = new CHavokCollisionListener();
    SetupWorld();
    _pHKGroupFilter = new hkGroupFilter();
    CHavokUtils::InitGroupFilter(_pHKGroupFilter);
    _pHKWorld->setCollisionFilter(_pHKGroupFilter);
    SetupMopps();
    _lGhostWallGroup = static_cast<unsigned short>(_pHKGroupFilter->getNewSystemGroup());
    _lNextSystemGroup = _lGhostWallGroup + 1;
    _lCharacterGroup = _lNextSystemGroup++;
    _pRagdollSkeleton = new CRagdollSkeleton();
    _pRagdollSkeleton->Load(CRC("ragdoll"));
    return true;
}

void CHavokManager::SetupWorld() {
    if (_pHKWorld)
        return;
    hkWorldCinfo kInfo;
    kInfo.m_solverTau = 0.9f;  // SOLVER_TYPE_4ITERS_HARD
    kInfo.m_solverDamp = 1.1f;
    kInfo.m_solverIterations = 4;
    kInfo.m_broadPhaseWorldAabb = hkAabb(hkVector4(_kWorldMin), hkVector4(_kWorldMax));
    kInfo.m_collisionTolerance = 0.03f;
    kInfo.m_gravity = hkVector4(0.0f, -9.0f, 0.0f);
    kInfo.m_apartForRays = 1u << HK_LAYER_CHARACTER | 1u << HK_LAYER_RAGDOLL | 1u << HK_LAYER_PROJECTILE | 1u << HK_LAYER_DEBRIS;
    _pHKWorld = new hkWorld(kInfo);
    _pHKWorld->addCollisionListener(_pCollisionListener);
    _pHKWorld->addEntityListener(this);
    _pHKWorld->setBroadPhaseBorder(new CHavokBroadPhaseBorder(_pHKWorld));
}

// HavokData: "\0IRT", then for each mesh {u16 references, u16 vertices, u32 triangles, CRC[], ZeroVector3[],
// triangles of 8 bytes}. "level.mopp": "0POM" and a byte for each mesh that says whether it is used, then the trees
// (hkMoppCode). (Older formats, which the original can read too, are in no level.)
void CHavokManager::SetupMopps() {
    if (_pStandardMOPP || _pGhostMOPP || _pCameraMOPP)
        return;
    const char *pData = GetTRI();
    if (!pData || std::memcmp(pData, "\0IRT", 4))
        return;
    // The file's trees only for comparisons with the original (hkMoppBvTreeShape)
    ZeroFile kFile("level.mopp", "rb");
    const char *pTree = nullptr, *pEnd = nullptr;
    if (AsOriginal()) {
        if (!kFile || kFile.Size() < 7 || std::memcmp(kFile.GetBuffer(), "0POM", 4))
            return;
        pTree = kFile.GetBuffer() + 7;
        pEnd = kFile.GetBuffer() + kFile.Size();
    }
    // A prepared level has the port's there
    import::LevelTrees kTrees;
    if (kFile)
        import::ReadTrees({reinterpret_cast<const uint8_t *>(kFile.GetBuffer()), static_cast<size_t>(kFile.Size())}, kTrees);
    pData += 4;
    hkRigidBodyCinfo kInfo;
    kInfo.m_motionType = hkMotion::MOTION_FIXED;
    kInfo.m_friction = 0.8f;
    const struct { CHavokMopp *&pMopp; HK_LAYER eLayer; HK_MATERIAL eMaterial; } kMeshes[] = {
        {_pStandardMOPP, HK_LAYER_STATIC, HK_MATERIAL_NONE}, {_pGhostMOPP, HK_LAYER_GHOSTS, HK_MATERIAL_GHOST},
        {_pCameraMOPP, HK_LAYER_CAMERA, HK_MATERIAL_CAMERA_ONLY}};
    for (const auto &kMesh : kMeshes) {
        unsigned short nReferences, nVertices;
        uint32_t nTriangles;
        std::memcpy(&nReferences, pData, 2);
        std::memcpy(&nVertices, pData + 2, 2);
        std::memcpy(&nTriangles, pData + 4, 4);
        const char *pReferences = pData + 8;
        const char *pVertices = pReferences + 4 * nReferences;
        const char *pTriangles = pVertices + 12 * nVertices;
        pData = pTriangles + 8 * static_cast<size_t>(nTriangles);
        if (!nTriangles)
            continue;
        kMesh.pMopp = new CHavokMopp();
        size_t nUsed = 0;
        hkMoppCode *pCode = pTree ? hkMoppCode::read(pTree, pEnd - pTree, &nUsed) : nullptr;
        pTree += nUsed;
        kMesh.pMopp->Init(pCode, nTriangles,
                reinterpret_cast<const unsigned short *>(pTriangles), nVertices,
                reinterpret_cast<const ZeroVector3 *>(pVertices), nReferences,
                reinterpret_cast<CRC *>(const_cast<char *>(pReferences)), &kTrees[&kMesh - kMeshes]);
        if (pCode)
            pCode->removeReference();
        hkMoppBvTreeShape *pShape = kMesh.pMopp->GetShape();
        if (kMesh.eMaterial != HK_MATERIAL_NONE)
            CHavokUtils::SetShapeMaterial(pShape, kMesh.eMaterial);
        kInfo.m_shape = pShape;
        kInfo.m_collisionFilterInfo = kMesh.eLayer;
        CHavokBody *pBody = new CHavokBody(kInfo, _bTrackModifiedBodies);
        AttachBody(pBody, false);
        pBody->removeReference();
    }
    DeleteTMP(CRC("level.mopp"));
    FlushTMP();
}

template <typename T>
static void ReleaseList(ZeroList<T *> &kList) {
    for (auto *pNode = kList.GetFirst(); pNode; pNode = pNode->GetNext())
        pNode->info->removeReference();
    kList.RemoveAll();
}

template <typename T>
static void ReleaseTree(ZeroTree<T *, T *> &kTree) {
    // The keys are compared by a number of the objects, so the tree goes first
    std::vector<T *> kItems;
    for (auto *pNode = kTree.Minimum(); pNode; pNode = pNode->Next())
        kItems.push_back(pNode->info);
    kTree.RemoveAll();
    for (T *pItem : kItems)
        pItem->removeReference();
}

void CHavokManager::Cleanup() {
    CHavokCollisionListener::Cleanup();
    CHavokEffects::DisableWater();
    ReleaseList(_kModifiedBodies);
    ReleaseTree(_kActivatedBodies);
    ReleaseList(_kGoawayBodies);
    ReleaseList(_kGhostWalls);
    delete _pRagdollSkeleton;
    delete _pStandardMOPP;
    delete _pGhostMOPP;
    delete _pCameraMOPP;
    if (_pHKGroupFilter)
        _pHKGroupFilter->removeReference();
    if (_pHKWorld)
        _pHKWorld->removeReference();
    for (auto *pMesh = _kMeshDescriptors.Minimum(); pMesh; pMesh = pMesh->Next())
        for (auto *pNode = pMesh->info->_kShapes.Minimum(); pNode; pNode = pNode->Next())
            if (hkShape *&pShape = pNode->info->_pShape) {
                pShape->removeReference();
                pShape = nullptr;
            }
    for (auto *pNode = _kAllBodies.Minimum(); pNode; pNode = pNode->Next())
        if (CHavokBody::IsHavokBody(pNode->info))
            pNode->info->DetachAllIdleConstraints();
    ReleaseTree(_kAllConstraints);
    for (auto *pNode = _kAllBodies.Minimum(); pNode; pNode = pNode->Next())
        pNode->info->_pReference = nullptr;
    ReleaseTree(_kAllBodies);
    ReleaseTree(_kAllShapes);
    for (auto *pMesh = _kMeshDescriptors.Minimum(); pMesh; pMesh = pMesh->Next()) {
        for (auto *pNode = pMesh->info->_kConstraints.Minimum(); pNode; pNode = pNode->Next())
            if (hkConstraintData *&pConstraintData = pNode->info->_pConstraintData) {
                pConstraintData->removeReference();
                pConstraintData = nullptr;
            }
        delete pMesh->info;
    }
    _kMeshDescriptors.RemoveAll();
    delete _pBreakableListener;
    delete _pCollisionListener;
    CHavokSystem::Cleanup();
    Reset();
}

void CHavokManager::InitLoaded() {
    if (_pStandardMOPP)
        _pStandardMOPP->ResolveReference();
    if (_pGhostMOPP)
        _pGhostMOPP->ResolveReference();
    if (_pCameraMOPP)
        _pCameraMOPP->ResolveReference();
    constexpr float fStep = 0.016666668f;
    CHavokCollisionListener::_bEnabled = false;
    float fTime = 1.0f;
    do {
        _pHKWorld->stepDeltaTime(fStep);
        fTime -= fStep;
    } while (fTime > 0.0f);
    CHavokCollisionListener::Update(fStep);
    UpdateGoawayEntities(fStep);
    UpdateActiveEntities();
    CHavokCollisionListener::_bEnabled = true;
    for (auto *pNode = _kActivatedBodies.Minimum(); pNode; pNode = pNode->Next()) {
        CHavokBody *pBody = pNode->info;
        if (!(pBody->_lFlags & 0x200)) {
            pBody->_lFlags |= 0x100;
            _kModifiedBodies.Append(pBody);
            pBody->addReference();
        }
    }
    _bTrackModifiedBodies = true;
}

void CHavokManager::Update(float fDelta) {
    UpdateDelayedJobs(fDelta);
    CHavokCollisionListener::Update(fDelta);
    UpdateWorld(fDelta);
    UpdateGoawayEntities(fDelta);
    UpdateActiveEntities();
}

int CHavokManager::CreateFilterGroup() {
    return _lNextSystemGroup++;
}

bool CHavokManager::IsStandardMOPP(const hkShape *pShape) const {
    return _pStandardMOPP && _pStandardMOPP->_pShape == pShape;
}

bool CHavokManager::IsGhostMOPP(const hkShape *pShape) const {
    return _pGhostMOPP && _pGhostMOPP->_pShape == pShape;
}

bool CHavokManager::IsCameraMOPP(const hkShape *pShape) const {
    return _pCameraMOPP && _pCameraMOPP->_pShape == pShape;
}

void CHavokManager::AttachBody(CHavokBody *pBody, bool bActive) {
    _pHKWorld->addEntity(pBody, bActive ? HK_ENTITY_ACTIVATION_DO_ACTIVATE : HK_ENTITY_ACTIVATION_DO_NOT_ACTIVATE);
    if (bActive)
        CHavokUtils::TriggerActivationCallback(pBody);
    RegisterModifiedBody(pBody);
}

void CHavokManager::DetachBody(CHavokBody *pBody) {
    _pHKWorld->removeEntity(pBody);
}

void CHavokManager::AttachConstraint(hkConstraintInstance *pConstraint) {
    _pHKWorld->addConstraint(pConstraint);
}

void CHavokManager::DetachConstraint(hkConstraintInstance *pConstraint) {
    _pHKWorld->removeConstraint(pConstraint);
}

void CHavokManager::AttachAction(hkAction *pAction) {
    _pHKWorld->addAction(pAction);
}

void CHavokManager::DetachAction(hkAction *pAction) {
    _pHKWorld->removeAction(pAction);
}

void CHavokManager::AttachPhantom(hkPhantom *pPhantom) {
    _pHKWorld->addPhantom(pPhantom);
}

void CHavokManager::DetachPhantom(hkPhantom *pPhantom) {
    _pHKWorld->removePhantom(pPhantom);
}

float CHavokManager::GetGravity() const {
    return _pHKWorld->m_gravity.y;
}

void CHavokManager::SetGravity(float fGravity) {
    _pHKWorld->setGravity(hkVector4(0.0f, fGravity, 0.0f));
}

void CHavokManager::AddDelayedImpulse(CHavokBody *pBody, const ZeroVector3 &kWorldPos,
        const ZeroVector3 &kWorldForce, int nFrames) {
    _kDelayedJobs.Append(new CHavokDelayedImpulse(pBody, kWorldPos, kWorldForce, nFrames));
}

void CHavokManager::AddDelayedActivation(CHavokBody *pBody) {
    _kDelayedJobs.Append(new CHavokDelayedActivation(pBody, 2));
}

bool CHavokManager::IsPointInsideWorld(const ZeroVector3 &kPosition) const {
    return _kWorldMin.x <= kPosition.x && kPosition.x <= _kWorldMax.x && _kWorldMin.z <= kPosition.z &&
            kPosition.z <= _kWorldMax.z;
}

void CHavokManager::CreateGhostWall(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, const CRC crcName) {
    const ZeroVector3 kLine = kEnd - kStart;
    const ZeroVector3 kExtents(0.1f, 4.0f,
            Zero_sqrt(kLine.x * kLine.x + kLine.y * kLine.y + kLine.z * kLine.z) * 0.5f + 0.1f);
    ZeroMatrix kMatrix = GetIdentityMatrix();
    ZeroVector3 kFront(kEnd.z - kStart.z, 0.0f, kEnd.x - kStart.x);
    kFront.Normalize();
    const ZeroVector3 kUp(kMatrix[1].x, kMatrix[1].y, kMatrix[1].z);
    kMatrix[0].Set(kFront.x, kFront.y, kFront.z, 0.0f);
    kMatrix[2].Set(kUp.z * kFront.y - kUp.y * kFront.z, kFront.z * kUp.x - kUp.z * kFront.x,
            kUp.y * kFront.x - kFront.y * kUp.x, 1.0f);
    kMatrix[3].Set((kStart.x + kEnd.x) * 0.5f, (kEnd.y + kStart.y) * 0.5f + 3.5f, (kStart.z + kEnd.z) * 0.5f, 1.0f);
    CHavokBody *pBody = CHavokUtils::CreateStaticBox(kMatrix, kExtents, HK_MATERIAL_GHOST);
    CHavokUtils::SetEntityFilterLayerAndGroup(pBody, HK_LAYER_GHOSTS, _lGhostWallGroup);
    pBody->addProperty(0x2001, hkPropertyValue(static_cast<int>(crcName.crc)));
    AttachBody(pBody, false);
    _kGhostWalls.Append(pBody);
}

CHavokBody *CHavokManager::FindGhostWall(const CRC crcName) {
    for (auto *pNode = _kGhostWalls.GetFirst(); pNode; pNode = pNode->GetNext())
        if (pNode->info->hasProperty(0x2001) &&
                static_cast<uint32_t>(pNode->info->getProperty(0x2001).m_int) == crcName.crc)
            return pNode->info;
    return nullptr;
}

void CHavokManager::RemoveGhostWall(const CRC crcName) {
    if (CHavokBody *pBody = FindGhostWall(crcName)) {
        _pHKWorld->removeEntity(pBody);
        _kGhostWalls.Remove(pBody);
        pBody->removeReference();
    }
}

static bool IsInWorldAndMovable(const CHavokBody *pBody) {
    return pBody->m_world && !pBody->isFixed();
}

void CHavokManager::InitInstance(ZeroObject *pObject, const CRC crcMesh, const int lFilterGroup) {
    CHavokMeshDescriptor *pDesc = FindMeshDescriptor(crcMesh);
    if (!pDesc)
        return;
    int lActualFilterGroup = lFilterGroup;
    InitInstance(pDesc, pObject, lActualFilterGroup);
    for (auto *pNode = pDesc->_kConstraints.Minimum(); pNode; pNode = pNode->Next()) {
        ZeroHavokCSDescriptor *pCSDesc = pNode->info;
        ZeroObject *pObjectA = FindObjectByOriginalCRC(pObject, pCSDesc->_RB1TransformCRC);
        ZeroObject *pObjectB = FindObjectByOriginalCRC(pObject, pCSDesc->_RB2TransformCRC);
        if (!pObjectA || !pObjectB)
            continue;
        CGameObject *pReferenceA = GetReferenceObject(pObjectA);
        CGameObject *pReferenceB = GetReferenceObject(pObjectB);
        if (!pReferenceA || !pReferenceB)
            continue;
        CHavokBody *pBodyA = pReferenceA->_pRigidBody;
        CHavokBody *pBodyB = pReferenceB->_pRigidBody;
        if (!pBodyA || !pBodyB)
            continue;
        const bool bActiveA = IsInWorldAndMovable(pBodyA);
        const bool bActiveB = IsInWorldAndMovable(pBodyB);
        hkConstraintInstance *pCSInstance = CreateConstraint(pCSDesc, pBodyA, pBodyB, true);
        if (!pCSInstance)
            continue;
        if (bActiveA && bActiveB) {
            _pHKWorld->addConstraint(pCSInstance);
        } else {
            pBodyA->AttachIdleConstraint(pCSInstance);
            pBodyB->AttachIdleConstraint(pCSInstance);
        }
        pCSInstance->removeReference();
    }
}

int CHavokManager::GetDescriptorUsageCount(CHavokMeshDescriptor *pDesc, ZeroObject *pObject) const {
    if (!pDesc || !pObject)
        return 0;
    int nCount = pDesc->_kBodies.Find(CRC(pObject->_Padding1)) != nullptr;
    for (ZeroObject *pChild = pObject->GetChild(); pChild; pChild = pChild->GetSibling())
        if (!IsObjectBreakpoint(pChild))
            nCount += GetDescriptorUsageCount(pDesc, pChild);
    return nCount;
}

void CHavokManager::InitInstance(CHavokMeshDescriptor *pDesc, ZeroObject *pObject, int &lFilterGroup) {
    if (auto *pNode = pDesc->_kBodies.Find(CRC(pObject->_Padding1))) {
        if (lFilterGroup == -1)
            lFilterGroup = CreateFilterGroup();
        if (CHavokBody *pBody = CreateRigidBody(pNode->info, lFilterGroup)) {
            pBody->setTransform(convert(pObject->_WorldMtx));
            if (IsObjectInactive(pObject))
                pBody->_lFlags |= 1;
            CGameObject *pReference = GetReferenceObject(pObject);
            if (!pReference)
                return;
            if (pReference != pObject) {
                pBody->_lFlags |= 0x2000;
                pBody->_kReferenceMatrix = (pObject->_WorldMtx * pReference->_WorldMtx.GetInverse()).GetInverse();
            }
            pReference->SetRigidBody(pBody);
            pBody->_pReference = pReference;
            if (!IsObjectInactive(pObject))
                AttachBody(pBody, false);
            pBody->removeReference();
        }
    }
    for (ZeroObject *pChild = pObject->GetChild(); pChild; pChild = pChild->GetSibling())
        if (!IsObjectBreakpoint(pChild) && GetDescriptorUsageCount(pDesc, pChild))
            InitInstance(pDesc, pChild, lFilterGroup);
}

// The meshes of a prop that moves only collide for the decals
void CHavokManager::InitPropInstance(CProp *pProp, const CRC crcMesh) {
    CHavokMeshDescriptor *pDesc = FindMeshDescriptor(crcMesh);
    if (!pDesc)
        return;
    for (auto *pNode = pDesc->_kBodies.Minimum(); pNode; pNode = pNode->Next()) {
        ZeroHavokRBDescriptor *pRBDesc = pNode->info;
        if (pRBDesc->_mass == 0.0f || (pRBDesc->_flags & 4))
            continue;
        ZeroObject *pMoppObject = FindObjectByOriginalCRC(pProp, pRBDesc->_transFormCRC);
        if (!pMoppObject)
            pMoppObject = pProp;
        for (unsigned int iShape = 0; iShape < pRBDesc->_nPrims; iShape++) {
            ZeroHavokPRDescriptor *pPRDesc = FindShapeDescriptor(pRBDesc->_pPrmitiveCRC[iShape], crcMesh);
            if (!pPRDesc || pPRDesc->_etype != 4)
                continue;
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++)
                    pPRDesc->_dirMat[i][j] = i == j ? 1.0f : 0.0f;
            pPRDesc->_position = ZeroVector3(0.0f, 0.0f, 0.0f);
            hkShape *pShape = CreateShape(pPRDesc);
            if (!pShape)
                continue;
            if (pShape->getType() == HK_SHAPE_MOPP) {
                CPropMopp *pMopp = new CPropMopp(pMoppObject);
                pMopp->Init(static_cast<hkMoppBvTreeShape *>(pShape), pPRDesc->_nPolygons,
                        reinterpret_cast<const unsigned short *>(pPRDesc->_pIndices),
                        static_cast<unsigned short>(pPRDesc->_nVertices), pPRDesc->_pVertices, 0, nullptr);
                pProp->_kMoppList.Append(pMopp);
            }
            pShape->removeReference();
        }
    }
}

void CHavokManager::AddBodyDescriptor(ZeroHavokRBDescriptor *pRBDesc) {
    GetMeshDescriptor(pRBDesc->_MSHNameCRC)->_kBodies.Insert(pRBDesc, pRBDesc->_transFormCRC);
}

void CHavokManager::AddShapeDescriptor(ZeroHavokPRDescriptor *pPRDesc) {
    GetMeshDescriptor(CRC(static_cast<int>(pPRDesc->_MSHNameCRC)))->_kShapes.Insert(pPRDesc, pPRDesc->_nameCRC);
    pPRDesc->_pShape = nullptr;
}

void CHavokManager::AddConstraintDescriptor(ZeroHavokCSDescriptor *pCSDesc) {
    GetMeshDescriptor(CRC(static_cast<int>(pCSDesc->_MSHNameCRC)))
            ->_kConstraints.Insert(pCSDesc, CRCPair(pCSDesc->_RB1TransformCRC, pCSDesc->_RB2TransformCRC));
    pCSDesc->_pConstraintData = nullptr;
}

CHavokMeshDescriptor *CHavokManager::FindMeshDescriptor(const CRC crcMesh) const {
    const auto *pNode = _kMeshDescriptors.Find(crcMesh);
    return pNode ? pNode->info : nullptr;
}

CHavokMeshDescriptor *CHavokManager::GetMeshDescriptor(const CRC crcMesh) {
    CHavokMeshDescriptor *pDesc = FindMeshDescriptor(crcMesh);
    return pDesc ? pDesc : _kMeshDescriptors.Insert(new CHavokMeshDescriptor(), crcMesh)->info;
}

ZeroHavokPRDescriptor *CHavokManager::FindShapeDescriptor(const CRC crcShape, const CRC crcMesh) const {
    const CHavokMeshDescriptor *pDesc = FindMeshDescriptor(crcMesh);
    const auto *pNode = pDesc ? pDesc->_kShapes.Find(crcShape) : nullptr;
    return pNode ? pNode->info : nullptr;
}

CHavokBody *CHavokManager::CreateRigidBody(ZeroHavokRBDescriptor *pRBDesc, int lFilterGroup) {
    // A mass of x.123 marks bodies that hardly move
    const float fMark = pRBDesc->_mass - static_cast<float>(static_cast<int>(pRBDesc->_mass));
    const bool bSpecial = fMark > 0.122f && fMark < 0.124f;
    const bool bStatic = pRBDesc->_mass == 0.0f || (pRBDesc->_flags & 4);
    std::vector<const hkShape *> kShapes;
    std::vector<int> kMaterials;
    int eMaterial = HK_MATERIAL_NONE;
    bool bMixed = false;
    int eMotionType = hkMotion::MOTION_DYNAMIC;
    for (unsigned int i = 0; i < pRBDesc->_nPrims; i++) {
        ZeroHavokPRDescriptor *pPRDesc = FindShapeDescriptor(pRBDesc->_pPrmitiveCRC[i], pRBDesc->_MSHNameCRC);
        if (!pPRDesc || (pPRDesc->_etype == 4 && !bStatic))
            continue;
        const hkShape *pShape = CreateShape(pPRDesc);
        if (!pShape)
            continue;
        kShapes.push_back(pShape);
        kMaterials.push_back(eMaterial);  // the one before, as in the original
        const int eShapeMaterial = pPRDesc->_flags & 0xf;
        if (!eMaterial)
            eMaterial = eShapeMaterial;
        else if (eMaterial != eShapeMaterial &&
                (eShapeMaterial == HK_MATERIAL_GHOST || eShapeMaterial == HK_MATERIAL_CAMERA_ONLY))
            bMixed = true;
        if (pPRDesc->_etype == 1 && eMotionType < hkMotion::MOTION_SPHERE_INERTIA)
            eMotionType = hkMotion::MOTION_SPHERE_INERTIA;
        else if (pPRDesc->_etype != 4 && eMotionType < hkMotion::MOTION_BOX_INERTIA)
            eMotionType = hkMotion::MOTION_BOX_INERTIA;
    }
    if (kShapes.empty())
        return nullptr;
    HK_LAYER eLayer = bStatic ? HK_LAYER_STATIC : HK_LAYER_DYNAMIC;
    const auto GetLayer = [&](int eOf) {
        return eOf == HK_MATERIAL_GHOST ? HK_LAYER_GHOSTS : eOf == HK_MATERIAL_CAMERA_ONLY ? HK_LAYER_CAMERA :
                bSpecial ? HK_LAYER_DYNAMIC_SPECIAL : eLayer;
    };
    if (kShapes.size() > 1) {
        hkListShape *pList = new hkListShape(kShapes.data(), static_cast<int>(kShapes.size()));
        if (bMixed)
            for (size_t i = 0; i < kShapes.size(); i++)
                pList->setCollisionFilterInfo(static_cast<unsigned int>(i),
                        CHavokUtils::CalcFilterInfo(GetLayer(kMaterials[i]), lFilterGroup));
        kShapes.insert(kShapes.begin(), pList);
        if (eMotionType == hkMotion::MOTION_SPHERE_INERTIA)
            eMotionType = hkMotion::MOTION_BOX_INERTIA;
    }
    if (!bMixed)
        eLayer = GetLayer(eMaterial);
    if (bStatic)
        eMotionType = hkMotion::MOTION_FIXED;
    hkRigidBodyCinfo kInfo;
    kInfo.m_shape = kShapes[0];
    kInfo.m_friction = pRBDesc->_friction;
    kInfo.m_motionType = static_cast<hkMotion::MotionType>(eMotionType);
    kInfo.m_restitution = bSpecial ? 0.0f : std::min(pRBDesc->_elasticity, 1.0f);
    kInfo.m_angularDamping = bSpecial ? 0.9f : 0.25f;
    kInfo.m_linearDamping = bSpecial ? 0.9f : 0.1f;
    kInfo.m_collisionFilterInfo = CHavokUtils::CalcFilterInfo(eLayer, lFilterGroup);
    hkMassProperties kMass;
    hkInertiaTensorComputer::computeShapeVolumeMassProperties(kInfo.m_shape, pRBDesc->_mass, kMass);
    kInfo.m_mass = kMass.m_mass;
    kInfo.m_inertiaTensor = kMass.m_inertiaTensor;
    kInfo.m_centerOfMass = kMass.m_centerOfMass;
    CHavokBody *pBody = new CHavokBody(kInfo, _bTrackModifiedBodies);
    for (const hkShape *pShape : kShapes)
        pShape->removeReference();
    if (pRBDesc->_flags & 0x38) {
        pBody->_lFlags = static_cast<unsigned short>((pBody->_lFlags & ~0x38) | (pRBDesc->_flags & 0x38));
        pBody->setMotionType(hkMotion::MOTION_FIXED, HK_ENTITY_ACTIVATION_DO_NOT_ACTIVATE);
    }
    pBody->addEntityActivationListener(this);
    _kAllBodies.Insert(pBody, pBody);
    pBody->addReference();
    return pBody;
}

hkShape *CHavokManager::CreateShape(ZeroHavokPRDescriptor *pPRDesc) {
    if (!pPRDesc)
        return nullptr;
    if (hkShape *pShape = pPRDesc->_pShape) {
        pShape->addReference();
        return pShape;
    }
    ZeroMatrix kMatrix = GetIdentityMatrix();
    for (int i = 0; i < 3; i++)
        kMatrix[i].Set(pPRDesc->_dirMat[i][0], pPRDesc->_dirMat[i][1], pPRDesc->_dirMat[i][2], 0.0f);
    kMatrix[3].Set(pPRDesc->_position.x, pPRDesc->_position.y, pPRDesc->_position.z, 1.0f);
    const hkTransform kTransform = convert(kMatrix);
    bool bTransform = true;
    hkShape *pShape = nullptr;
    switch (pPRDesc->_etype) {
    case 0:
        pShape = new hkBoxShape(hkVector4(pPRDesc->_halfExtents), 0.01f);
        break;
    case 1:
        pShape = new hkSphereShape(pPRDesc->_radius);
        break;
    case 3: {
        std::vector<hkVector4> kPlanes;
        for (int i = 0; i < pPRDesc->_nPlanes; i++) {
            const ZeroVector4 &kPlane = pPRDesc->_pPlaneEquations[i];
            kPlanes.emplace_back(kPlane.x, kPlane.y, kPlane.z, kPlane.w);
        }
        hkConvexShape *pHull = new hkConvexVerticesShape(pPRDesc->_pVertices, pPRDesc->_nVertices, kPlanes, 0.01f);
        pShape = pHull;
        if (IsMatrixRotated(kMatrix) || IsMatrixTranslated(kMatrix)) {
            pShape = IsMatrixRotated(kMatrix) ? new hkConvexTransformShape(pHull, kTransform) :
                    new hkConvexTranslateShape(pHull, kTransform.m_translation);
            pHull->removeReference();
        }
        bTransform = false;
        break;
    }
    case 4: {
        ZeroFile kFile("havok_temp", "rb");
        static constexpr char acTag[] = "mopparchive";
        hkMoppCode *pCode = nullptr;
        if (AsOriginal()) {
            const char *pBuffer = kFile ? kFile.GetBuffer() + pPRDesc->_lMOPP : nullptr;
            if (!pBuffer || pPRDesc->_moppSize < static_cast<int>(sizeof acTag) || std::memcmp(pBuffer, acTag, sizeof acTag))
                return nullptr;
            pCode = hkMoppCode::read(pBuffer + sizeof acTag, pPRDesc->_moppSize - sizeof acTag);
        }
        hkMeshShape *pMesh = new hkMeshShape(0.01f);
        pMesh->addSubpart({pPRDesc->_pVertices, pPRDesc->_nVertices,
                reinterpret_cast<const unsigned short *>(pPRDesc->_pIndices), pPRDesc->_nPolygons});
        pShape = new hkMoppBvTreeShape(pMesh, hkMoppBvTreeShape::PROP_REACH, pCode);
        pMesh->removeReference();
        if (pCode)
            pCode->removeReference();
        break;
    }
    default:
        return nullptr;
    }
    if (pPRDesc->_flags & 0xf)
        CHavokUtils::SetShapeMaterial(pShape, static_cast<HK_MATERIAL>(pPRDesc->_flags & 0xf));
    if (bTransform && (IsMatrixRotated(kMatrix) || IsMatrixTranslated(kMatrix))) {
        hkShape *pPlaced = new hkTransformShape(pShape, kTransform);
        pShape->removeReference();
        pShape = pPlaced;
    }
    pPRDesc->_pShape = pShape;
    pShape->addReference();
    _kAllShapes.Insert(pShape, pShape);
    pShape->addReference();
    return pShape;
}

hkConstraintInstance *CHavokManager::CreateConstraint(ZeroHavokCSDescriptor *pCSDesc, CHavokBody *pBodyA,
        CHavokBody *pBodyB, bool bInstance) {
    if (!pCSDesc)
        return nullptr;
    hkConstraintInstance *pInstance;
    if (bInstance && pCSDesc->_pConstraintData) {
        pInstance = new hkConstraintInstance(pBodyA, pBodyB, pCSDesc->_pConstraintData);
    } else {
        const hkVector4 kPivotA(pCSDesc->_PositionA), kPivotB(pCSDesc->_PositionB);
        const hkVector4 kAxisA(pCSDesc->_DirectionA), kAxisB(pCSDesc->_DirectionB);
        const hkVector4 kPlaneA(pCSDesc->_planeAxisA), kPlaneB(pCSDesc->_planeAxisB);
        const auto InitHinge = [&](hkLimitedHingeConstraintData *pHinge) {
            pHinge->setInBodySpace(kPivotA, kPivotB, kAxisA, kAxisB, kPlaneA, kPlaneB);
            pHinge->setMinAngularLimit(pCSDesc->_maxLimitAngleA - pCSDesc->_range);
            pHinge->setMaxAngularLimit(pCSDesc->_maxLimitAngleA);
            pHinge->setMaxFrictionTorque(pCSDesc->_limitFriction);
        };
        const auto InitRagdoll = [&](hkRagdollConstraintData *pRagdoll) {
            pRagdoll->setPlaneMinAngularLimit(pCSDesc->_planeMin);
            pRagdoll->setPlaneMaxAngularLimit(pCSDesc->_planeMax);
            pRagdoll->setTwistMinAngularLimit(pCSDesc->_twistMin);
            pRagdoll->setTwistMaxAngularLimit(pCSDesc->_twistMax);
            pRagdoll->setInBodySpace(kPivotA, kPivotB, kAxisA, kAxisB, kPlaneA, kPlaneB);
            if (pCSDesc->_etype != 2)
                pRagdoll->setMaxFrictionTorque(pCSDesc->_limitFriction);
        };
        hkConstraintData *pData;
        switch (pCSDesc->_etype) {
        case 0:
            if (pCSDesc->_bIsLimited) {
                hkLimitedHingeConstraintData *pHinge = new hkLimitedHingeConstraintData();
                InitHinge(pHinge);
                pData = pHinge;
            } else {
                hkHingeConstraintData *pHinge = new hkHingeConstraintData();
                pHinge->setInBodySpace(kPivotA, kPivotB, kAxisA, kAxisB);
                pData = pHinge;
            }
            break;
        case 2:
        case 5: {
            hkRagdollConstraintData *pRagdoll = new hkRagdollConstraintData();
            InitRagdoll(pRagdoll);
            pData = pRagdoll;
            break;
        }
        case 3: {
            hkPoweredHingeConstraintData *pHinge = new hkPoweredHingeConstraintData();
            InitHinge(pHinge);
            pData = pHinge;
            break;
        }
        case 4: {
            hkPoweredRagdollConstraintData *pRagdoll = new hkPoweredRagdollConstraintData();
            InitRagdoll(pRagdoll);
            pData = pRagdoll;
            break;
        }
        default:
            return nullptr;
        }
        if (pCSDesc->_bIsBreakable) {
            hkBreakableConstraintData *pBreakable = new hkBreakableConstraintData(pData);
            pBreakable->m_solverResultLimit = pCSDesc->_linBreakingStrength;
            pBreakable->m_removeWhenBroken = true;
            if (_pBreakableListener)
                pBreakable->m_listener = _pBreakableListener;
            pData->removeReference();
            pData = pBreakable;
        }
        if (bInstance) {
            pCSDesc->_pConstraintData = pData;
            pData->addReference();
        }
        pInstance = new hkConstraintInstance(pBodyA, pBodyB, pData);
        pData->removeReference();
    }
    _kAllConstraints.Insert(pInstance, pInstance);
    pInstance->addReference();
    return pInstance;
}

// The last reference but one is the manager's
template <typename T>
static void ReleaseManaged(ZeroTree<T *, T *> &kTree, T *pItem) {
    const int nReferences = pItem->m_referenceCount;
    pItem->removeReference();
    if (nReferences == 2) {
        kTree.Remove(pItem);
        pItem->removeReference();
    }
}

void CHavokManager::ReleaseRigidBody(CHavokBody *pBody) {
    ReleaseManaged(_kAllBodies, pBody);
}

void CHavokManager::ReleaseShape(hkShape *pShape) {
    ReleaseManaged(_kAllShapes, pShape);
}

void CHavokManager::ReleaseConstraint(hkConstraintInstance *pConstraint) {
    ReleaseManaged(_kAllConstraints, pConstraint);
}

void CHavokManager::UpdateWorld(float fDelta) {
    if (fDelta <= 0.0f)
        return;
    static Beside s_Beside;
    _pHKWorld->m_beside = picture::g_Options.beside ? &s_Beside : nullptr;
    // Four steps, only one in slow motion
    const int nSteps = ZeroTime::GetSimTime().GetScale() <= 0.1f ? 1 : 4;
    for (int i = 0; i < nSteps; i++)
        _pHKWorld->stepDeltaTime(nSteps == 1 ? fDelta : fDelta * 0.25f, nSteps - 1 - i);
}

void CHavokManager::UpdateDelayedJobs(float fDelta) {
    for (auto *pNode = _kDelayedJobs.GetFirst(); pNode;) {
        auto *pNext = pNode->GetNext();
        CHavokDelayedJob *pJob = pNode->info;
        if (!pJob->Update(fDelta)) {
            _kDelayedJobs.Remove(pNode);
            delete pJob;
        }
        pNode = pNext;
    }
}

void CHavokManager::UpdateGoawayEntities(float fDelta) {
    int nForceAway = _kGoawayBodies.GetCount() - 32;
    for (auto *pNode = _kGoawayBodies.GetFirst(); pNode;) {
        auto *pNext = pNode->GetNext();
        CHavokBody *pBody = pNode->info;
        const float fTimer = CHavokUtils::GetEntityGoawayTimer(pBody) - fDelta;
        if (fTimer > 0.0f && nForceAway-- < 0) {
            CHavokUtils::SetEntityGoawayTimer(pBody, fTimer);
        } else {
            if (ZeroObject *pObject = pBody->_pReference; pObject && (pObject->_Flags & 0x10000))
                pObject->SetHidden(true);
            pBody->_lFlags |= 0x400;
            _pHKWorld->removeEntity(pBody);
            _kGoawayBodies.Remove(pNode);
            if (!_kActivatedBodies.Find(pBody)) {
                _kActivatedBodies.Insert(pBody, pBody);
                pBody->addReference();
            }
            pBody->removeReference();
        }
        pNode = pNext;
    }
}

void CHavokManager::UpdateActiveEntities() {
    ZeroList<ZeroObject *> kDependantObjects;
    ZeroList<CHavokBody *> kDependantBodies;
    for (auto *pNode = _kActivatedBodies.Minimum(); pNode;) {
        auto *pNext = pNode->Next();
        CHavokBody *pBody = pNode->info;
        if (!pBody->_pReference) {
            _kActivatedBodies.Remove(pNode);
            pBody->removeReference();
        } else {
            pBody->_lFlags |= 0x1000;
        }
        pNode = pNext;
    }
    for (auto *pNode = _kActivatedBodies.Minimum(); pNode; pNode = pNode->Next()) {
        ZeroObject *pObject = pNode->info->_pReference;
        UpdateActiveReferenceMatrix(pObject, pNode->info);
        if (!(pObject->_Flags & ZeroObject::FLAG_BOUND_DIRTY)) {
            if (!pObject->GetParent()) {
                kDependantObjects.Append(pObject);
                pObject->AddRef();
            }
            pObject->_Flags |= ZeroObject::FLAG_BOUND_DIRTY;
        }
        FindDependantParentObjects(pObject->GetParent(), kDependantObjects);
        FindDependantChildEntities(pObject, kDependantBodies);
    }
    for (auto *pNode = _kActivatedBodies.Minimum(); pNode; pNode = pNode->Next())
        pNode->info->_lFlags &= 0xefff;
    for (auto *pNode = kDependantBodies.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CHavokBody *pBody = pNode->info;
        if (pBody->_pReference)
            UpdateActiveReferenceMatrix(pBody->_pReference, pBody);
        pBody->_lFlags &= 0xefff;
        pBody->removeReference();
    }
    for (auto *pNode = kDependantObjects.GetFirst(); pNode; pNode = pNode->GetNext()) {
        pNode->info->CalcSphere(true, false);
        pNode->info->Release();
    }
}

void CHavokManager::UpdateActiveReferenceMatrix(ZeroObject *pObject, const CHavokBody *pBody) {
    ZeroMatrix kMatrix = pBody->GetWorldMatrix();
    if (pBody->_lFlags & 0x2000)
        kMatrix = kMatrix * pBody->_kReferenceMatrix;
    if (pObject->GetParent())
        kMatrix = kMatrix * pObject->GetParent()->_WorldMtx.GetInverse();
    pObject->SetLocalMatrix(kMatrix);
    pObject->UpdateWorldMatrix(true);
}

CHavokBody *CHavokManager::FindBodyByID(const unsigned short lID) const {
    for (auto *pNode = _kAllBodies.Minimum(); pNode; pNode = pNode->Next())
        if (pNode->info->_lID == lID)
            return pNode->info;
    return nullptr;
}

void CHavokManager::FindDependantParentObjects(ZeroObject *pObject, ZeroList<ZeroObject *> &kObjects) {
    while (pObject && !(pObject->_Flags & ZeroObject::FLAG_BOUND_DIRTY)) {
        pObject->_Flags |= ZeroObject::FLAG_BOUND_DIRTY;
        ZeroObject *pParent = pObject->GetParent();
        if (IsObjectBreakpoint(pObject)) {
            if (pParent && (pParent->_Flags & ZeroObject::FLAG_BOUND_DIRTY))
                return;
            kObjects.Append(pObject);
            pObject->AddRef();
            return;
        }
        pObject = pParent;
    }
}

static bool HasBodies(const ZeroObject *pObject) {
    if (pObject->IsTypeID(CGameObject::GetRttiTypeID()) && static_cast<const CGameObject *>(pObject)->_pRigidBody)
        return true;
    for (const ZeroObject *pChild = pObject->GetChild(); pChild; pChild = pChild->GetSibling())
        if (HasBodies(pChild))
            return true;
    return false;
}

bool CHavokManager::FindDependantChildEntities(ZeroObject *pObject, ZeroList<CHavokBody *> &kBodies) {
    if (!pObject)
        return true;
    if (pObject->_Flags & ZeroObject::FLAG_BODILESS) {
        if (ZeroObject::s_bCheckSettled) {
            ZeroObject::s_nPassedOver++;
            if (HasBodies(pObject) && ZeroObject::s_nWrong++ < 20)
                fsw::log::print("settled: %08x has a body and is passed over", static_cast<unsigned>(pObject->id.crc));
        }
        return true;
    }
    bool bNone = true;
    if (pObject->IsTypeID(CGameObject::GetRttiTypeID()))
        if (CHavokBody *pBody = static_cast<CGameObject *>(pObject)->_pRigidBody) {
            bNone = false;
            if (pBody->m_world) {
                if (!(pBody->_lFlags & 0x1000)) {
                    kBodies.Append(pBody);
                    pBody->addReference();
                }
                pBody->_lFlags |= 0x1000;
            }
        }
    for (ZeroObject *pChild = pObject->GetChild(); pChild; pChild = pChild->GetSibling()) {
        fsw::Prefetch(pChild->GetSibling());
        bNone &= FindDependantChildEntities(pChild, kBodies);
    }
    if (bNone)
        pObject->_Flags |= ZeroObject::FLAG_BODILESS;
    return bNone;
}

void CHavokManager::RegisterModifiedBody(CHavokBody *pBody) {
    if (_bTrackModifiedBodies && !(pBody->_lFlags & 0x300)) {
        pBody->_lFlags |= 0x100;
        _kModifiedBodies.Append(pBody);
        pBody->addReference();
    }
}

void CHavokManager::entityActivatedCallback(hkEntity *pEntity) {
    CHavokBody *pBody = static_cast<CHavokBody *>(pEntity);
    if (_kActivatedBodies.Find(pBody))
        return;
    ZeroObject *pObject = pBody->_pReference;
    if (pObject && pObject->IsTypeID(CHuman::GetRttiTypeID()))
        return;
    _kActivatedBodies.Insert(pBody, pBody);
    pBody->addReference();
    if (pObject) {
        if ((pObject->_Flags & 0x18000) && !(pBody->_lFlags & 0x800)) {
            pBody->_lFlags |= 0x800;
            CHavokUtils::SetEntityGoawayTimer(pBody,
                    static_cast<float>(static_cast<uint32_t>((pObject->_Padding2 & 0x7f) - 1)));
            _kGoawayBodies.Append(pBody);
            pBody->addReference();
        }
        RegisterModifiedBody(pBody);
    }
}

void CHavokManager::entityDeactivatedCallback(hkEntity *pEntity) {}

void CHavokCollisionListener::Update(float fDelta) {
    for (auto *pNode = _kEffectEntities.GetFirst(); pNode;) {
        auto *pNext = pNode->GetNext();
        CHavokBody *pBody = static_cast<CHavokBody *>(pNode->info);
        pBody->_fEffectTimer = pBody->_fEffectTimer <= fDelta ? 0.0f : pBody->_fEffectTimer - fDelta;
        if (pBody->_fEffectTimer <= 0.0f || pBody->m_referenceCount < 2) {
            _kEffectEntities.Remove(pNode);
            pBody->removeReference();
        }
        pNode = pNext;
    }
}

void CHavokCollisionListener::Cleanup() {
    ReleaseList(_kEffectEntities);
}

void CHavokCollisionListener::contactPointAddedCallback(hkContactPointAddedEvent &kEvent) {
    if (!_bEnabled || std::fabs(kEvent.m_projectedVelocity) < 1.0f)
        return;
    const hkCdBody &kCdBodyA = kEvent.m_bodyA, &kCdBodyB = kEvent.m_bodyB;
    CHavokBody *pBodyA = static_cast<CHavokBody *>(static_cast<hkEntity *>(kCdBodyA.getRootCollidable()->m_owner));
    CHavokBody *pBodyB = static_cast<CHavokBody *>(static_cast<hkEntity *>(kCdBodyB.getRootCollidable()->m_owner));
    if (pBodyA->_fEffectTimer > 0.0f || pBodyB->_fEffectTimer > 0.0f)
        return;
    const hkShape *pShapeA = CHavokUtils::GetShape(&kCdBodyA);
    const hkShape *pShapeB = CHavokUtils::GetShape(&kCdBodyB);
    const HK_MATERIAL eMaterialA = CHavokUtils::GetShapeMaterial(pShapeA, kCdBodyA.m_shapeKey);
    const HK_MATERIAL eMaterialB = CHavokUtils::GetShapeMaterial(pShapeB, kCdBodyB.m_shapeKey);
    float fMass = 0.0f;
    const auto Add = [&](CHavokBody *pBody, const hkShape *pShape) {
        if (pShape->getType() == HK_SHAPE_MOPP)
            return;
        fMass += pBody->m_motion.getMass();
        _kEffectEntities.Append(pBody);
        pBody->addReference();
        pBody->_fEffectTimer = 0.5f;
    };
    Add(pBodyA, pShapeA);
    Add(pBodyB, pShapeB);
    CRC crcSound;
    if (eMaterialA < eMaterialB && eMaterialB < 16)
        crcSound.crc = collisionSoundMatrix[eMaterialB][eMaterialA];
    else if (eMaterialA < 16)
        crcSound.crc = collisionSoundMatrix[eMaterialA][eMaterialB];
    CEffectsManager::Get().HavokCollisionHit(crcSound, kEvent.m_contactPoint->m_position.zero3(),
            kEvent.m_projectedVelocity, fMass);
}

void CHavokCollisionListener::contactPointRemovedCallback(hkContactPointRemovedEvent &kEvent) {}

void CHavokBreakableListener::constraintBrokenCallback(hkBreakableConstraintEvent &kEvent) {}

static void FixEntity(hkEntity *pEntity) {
    CHavokBody *pBody = static_cast<CHavokBody *>(pEntity);
    pBody->setMotionType(hkMotion::MOTION_FIXED, HK_ENTITY_ACTIVATION_DO_ACTIVATE);
    CHavokUtils::TriggerDeactivationCallback(pBody);
    if (pBody->_pReference)
        pBody->_pReference->SetHidden(true);
}

void CHavokBroadPhaseBorder::maxPositionExceededCallback(hkEntity *pEntity) {
    if (pEntity->isFixed())
        return;
    const hkWorld *pWorld = pEntity->m_world;
    CHavokBody *pBody = static_cast<CHavokBody *>(pEntity);
    hkAabb kAabb;
    pBody->m_collidable.m_shape->getAabb(pBody->getTransform(), pWorld->m_collisionTolerance * 0.5f, kAabb);
    if (kAabb.m_max.y >= pWorld->m_worldAabb.m_max.y) {
        hkVector4 kPosition = pBody->getPosition();
        kPosition.y = pWorld->m_worldAabb.m_min.y - (kAabb.m_max.y - kAabb.m_min.y) - 1.0f;
        pBody->setPosition(kPosition);
    }
    pBody->_lFlags |= 0x400;
    FixEntity(pBody);
    const std::vector<hkConstraintInstance *> kConstraints = pBody->m_constraints;
    for (const hkConstraintInstance *pConstraint : kConstraints)
        if (hkEntity *pOther = pConstraint->m_entities[pConstraint->m_entities[0] == pEntity])
            FixEntity(pOther);
}

uint32_t CHavokManager::HashState(bool fast) const {
    return 0;
}

CHavokBody *CHavokManager::CreateKeyFramedCharacterBox(ZeroVector3 top, ZeroVector3 bottom, float radius,
        bool bCharacterLayer) {
    const ZeroVector3 kAxis = top - bottom;
    const hkVector4 kExtents(radius,
            Zero_sqrt(kAxis.x * kAxis.x + kAxis.y * kAxis.y + kAxis.z * kAxis.z) * 0.45454544f, radius);
    hkMassProperties kMass;
    hkInertiaTensorComputer::computeBoxVolumeMassProperties(kExtents, 5000.0f, kMass);
    hkRigidBodyCinfo kInfo;
    kInfo.m_shape = new hkBoxShape(kExtents);
    kInfo.m_mass = 1.0f;
    kInfo.m_friction = 0.001f;
    kInfo.m_inertiaTensor = kMass.m_inertiaTensor;
    kInfo.m_position = hkVector4((bottom.x + top.x) * 0.5f, (bottom.y + top.y) * 0.5f, (bottom.z + top.z) * 0.5f);
    kInfo.m_motionType = hkMotion::MOTION_KEYFRAMED;
    kInfo.m_collisionFilterInfo = CHavokUtils::CalcFilterInfo(HK_LAYER_CHARACTER, _lCharacterGroup);
    kInfo.m_restitution = 0.0f;
    CHavokBody *pBody = new CHavokBody(kInfo, _bTrackModifiedBodies);
    kInfo.m_shape->removeReference();  // (the original forgets it)
    AttachBody(pBody, false);
    pBody->removeReference();
    return pBody;
}

void CHavokManager::LoadSave(CBitStream *pStream, TLoadSavePass ePass) {
    if (ePass == LSP_SAVE) {
        pStream->WriteBits(_lNextRigidBodyID, 16);
        pStream->WriteBits(_lNextSystemGroup, 16);
        pStream->WriteBits(static_cast<unsigned short>(_kModifiedBodies.GetCount()), 16);
        for (auto *pNode = _kModifiedBodies.GetFirst(); pNode; pNode = pNode->GetNext()) {
            pStream->WriteBits(pNode->info->_lID, 16);
            pNode->info->Save(pStream);
        }
        pStream->WriteBits(static_cast<unsigned short>(_kGoawayBodies.GetCount()), 16);
        for (auto *pNode = _kGoawayBodies.GetFirst(); pNode; pNode = pNode->GetNext()) {
            const CHavokBody *pBody = pNode->info;
            pStream->WriteBits(pBody->_lID, 16);
            if (!(pBody->_lFlags & 0x200))
                pStream->WriteBits(FloatBits(CHavokUtils::GetEntityGoawayTimer(pBody)), 32);
        }
    } else if (ePass == LSP_LOAD) {
        _lNextRigidBodyID = static_cast<unsigned short>(pStream->ReadBits(16));
        _lNextSystemGroup = static_cast<unsigned short>(pStream->ReadBits(16));
        for (uint32_t n = pStream->ReadBits(16); n; n--) {
            CHavokBody *pBody = FindBodyByID(static_cast<unsigned short>(pStream->ReadBits(16)));
            if (!pBody)
                continue;
            pBody->Load(pStream);
            if (ZeroObject *pObject = pBody->_pReference; pObject && (pBody->_lFlags & 0x400)) {
                if (pObject->_Flags & 0x10000) {
                    pObject->SetHidden(true);
                } else if (pObject->_Flags & 0x8000) {
                    pObject->SetWorldMatrix(pBody->GetWorldMatrix());
                    if (pObject->GetParent())
                        pObject->SetLocalMatrix(pObject->_WorldMtx * pObject->GetParent()->_WorldMtx.GetInverse());
                    pObject->UpdateWorldMatrix(true);
                }
            }
            if (!(pBody->_lFlags & 0x100)) {
                pBody->_lFlags |= 0x100;
                _kModifiedBodies.Append(pBody);
                pBody->addReference();
            }
            if (!_kActivatedBodies.Find(pBody)) {
                _kActivatedBodies.Insert(pBody, pBody);
                pBody->addReference();
            }
            if (!pBody->m_world && _kGoawayBodies.Remove(pBody))
                pBody->removeReference();
        }
        for (uint32_t n = pStream->ReadBits(16); n; n--) {
            const unsigned short lID = static_cast<unsigned short>(pStream->ReadBits(16));
            CHavokBody *pBody = lID ? FindBodyByID(lID) : nullptr;
            if (!pBody)
                continue;
            CHavokUtils::SetEntityGoawayTimer(pBody, std::bit_cast<float>(pStream->ReadBits(32)));
            if (!(pBody->_lFlags & 0x800)) {
                pBody->_lFlags |= 0x800;
                _kGoawayBodies.Append(pBody);
                pBody->addReference();
            }
        }
        UpdateActiveEntities();
    }
}

void CHavokManager::ApplyCharacterKeyframe(CHavokBody *rb, const hkVector4 &newPosition,
        const hkQuaternion &newRotation, float invDeltaTime, float velocityGain, float linearCap, float angularCap) {
    const hkMotion &kMotion = *rb->getMotion();
    const auto Cap = [](hkVector4 &kVelocity, float fCap) {
        const float fSpeed = kVelocity.length3();
        if (fSpeed > fCap)
            kVelocity *= fCap / fSpeed;
    };
    hkVector4 kLinear =
            (hkRotation(newRotation) * kMotion.m_centerOfMassLocal + newPosition - kMotion.m_centerOfMass) * invDeltaTime;
    Cap(kLinear, linearCap);
    hkQuaternion kDifference;
    kDifference.setMul(newRotation, kMotion.m_rotation.inverse());
    kDifference.normalize();
    hkVector4 kAngular;
    if (const float fAngle = kDifference.getAngle(); fAngle > 0.001f) {
        kDifference.getAxis(kAngular);
        kAngular *= fAngle * invDeltaTime;
    }
    Cap(kAngular, angularCap);
    kLinear = kMotion.m_linearVelocity * (1.0f - velocityGain) + kLinear * velocityGain;
    kAngular = kMotion.m_angularVelocity * (1.0f - velocityGain) + kAngular * velocityGain;
    rb->activate();
    rb->setLinearVelocity(kLinear);
    rb->setAngularVelocity(kAngular);
}

int CHavokManager::GetCharacterGroup() const {
    return _lCharacterGroup;  // inlined
}

CRagdollSkeleton *CHavokManager::GetRagdollSkeleton() const {
    return _pRagdollSkeleton;  // inlined
}

const CHavokMopp &CHavokManager::GetStandardMOPP() const {
    return *_pStandardMOPP;  // inlined
}

hkWorld *CHavokManager::GetHKWorld() const {
    return _pHKWorld;  // inlined
}

void CHavokCollisionListener::Enable(bool bEnabled) {
    _bEnabled = bEnabled;  // inlined
}

void CHavokCollisionListener::contactPointConfirmedCallback(hkContactPointConfirmedEvent &kEvent) {}

CHavokBroadPhaseBorder::CHavokBroadPhaseBorder(hkWorld *) : _bWarningEnabled(true) {}  // inlined

void CHavokBroadPhaseBorder::EnableWarning(bool bEnabled) {
    _bWarningEnabled = bEnabled;  // inlined
}

CRCPair::CRCPair(const CRC crc1, const CRC crc2) : _crc1(crc1), _crc2(crc2) {}  // inlined

int CRCPair::operator==(const CRCPair &o) const {
    return _crc1.crc == o._crc1.crc && _crc2.crc == o._crc2.crc;  // inlined
}

int CRCPair::operator<(const CRCPair &o) const {
    return _crc1.crc < o._crc1.crc || _crc2.crc < o._crc2.crc;  // inlined; no real order, but it sorts the constraints
}

int CRCPair::operator>(const CRCPair &o) const {
    return _crc1.crc > o._crc1.crc || _crc2.crc > o._crc2.crc;  // inlined
}

const char *CHavokManager::GetDebugName() const {
    return "CHavokManager";
}

}  // namespace fswth
