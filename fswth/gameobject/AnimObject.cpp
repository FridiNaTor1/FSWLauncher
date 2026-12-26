#include "fswth/gameobject/AnimObject.h"

#include "fswth/libraries/animation/Animation.h"
#include "fswth/libraries/animation/AnimationDatabase.h"
#include "fswth/libraries/zero/ZeroAABB.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroSkinMesh.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/SceneManager.h"

namespace fswth {

const ZeroRttiInfo CAnimObject::rtti("CAnimObject");

CAnimObject::CAnimObject() : _Pos(nullptr), _Rot(nullptr), _Objects(nullptr), _Animations(nullptr) {}

CAnimObject::~CAnimObject() {
    delete[] _Pos;
    delete[] _Rot;
    delete[] _Objects;
}

// Without a set of its own it moves by the one with its mesh's name
void CAnimObject::InitInstance(CRC name, CRC mesh, CRC abk) {
    if (abk == CRC())
        abk = mesh;
    LoadMesh(this, mesh, true);
    _Animations = AnimDatabaseManager::Get().GetAnimationSet(abk);
    _crcMesh = mesh;
    id = name;
    SetupBones();
}

void CAnimObject::ReplaceMesh(CRC mesh) {
    ZeroObject *pSrcObject = FindMesh(mesh);
    if (!pSrcObject)
        return;
    GetChild()->id = pSrcObject->id;
    RebuildHierarchy(pSrcObject, pSrcObject);
    RemoveUnwantedMeshes(this, pSrcObject);
    RemapBones(this, pSrcObject, this);
    SetupBones();
}

void CAnimObject::RebuildHierarchy(ZeroObject *pSrcObject, ZeroObject *pSrcRoot) {
    ZeroObject *pParent = this;
    if (pSrcObject != pSrcRoot && pSrcObject->GetParent())
        pParent = static_cast<ZeroObject *>(Find(pSrcObject->GetParent()->id));
    ZeroObject *pObject = static_cast<ZeroObject *>(Find(pSrcObject->id));
    if (!pObject) {
        const bool bRecursive = s_bCloneRecursive;
        s_bCloneRecursive = false;
        ZeroObject *pClone = static_cast<ZeroObject *>(pSrcObject->CreateClone());
        pClone->Attach(pParent);
        pClone->Release();
        s_bCloneRecursive = bRecursive;
    } else {
        if (pObject->GetParent() != pParent) {
            pObject->AddRef();
            pObject->Detach();
            pObject->Attach(pParent);
            pObject->Release();
        }
        RebuildMesh(pObject, pSrcObject);
    }
    for (ZeroObject *obj = pSrcObject->GetChild(); obj; obj = obj->GetSibling())
        RebuildHierarchy(obj, pSrcRoot);
}

void CAnimObject::RebuildMesh(ZeroObject *pDestObject, ZeroObject *pSrcObject) {
    ZeroMesh *pDest = pDestObject->GetMesh(), *pSrc = pSrcObject->GetMesh();
    if (!pSrc) {
        if (pDest)
            pDestObject->AttachMesh(nullptr);
        return;
    }
    if (pDest) {
        if (pDest->GetTypeID() == pSrc->GetTypeID()) {
            pDest->Cleanup();
            pDest->AttachPrimitivesFrom(pSrc);
            return;
        }
        // The picture may still need it
        CSceneManager::Get().RegisterDelayedRelease(pDest);
        pDest->AddRef();
    }
    ZeroMesh *pClone = pSrc->CreateClone();
    pDestObject->AttachMesh(pClone);
    pClone->Release();
}

void CAnimObject::RemoveUnwantedMeshes(ZeroObject *pDestObject, ZeroObject *pSrcRoot) {
    const ZeroObject *pSrc = static_cast<ZeroObject *>(pSrcRoot->Find(pDestObject->id));
    if ((!pSrc || !pSrc->_pMesh) && pDestObject->GetMesh())
        pDestObject->AttachMesh(nullptr);
    for (ZeroObject *obj = pDestObject->GetChild(); obj; obj = obj->GetSibling())
        RemoveUnwantedMeshes(obj, pSrcRoot);
}

void CAnimObject::RemapBones(ZeroObject *pDestObject, ZeroObject *pSrcObjectRoot, ZeroObject *pDestObjectRoot) {
    ZeroObject *pSrc = pDestObject == pDestObjectRoot ? pSrcObjectRoot
            : static_cast<ZeroObject *>(pSrcObjectRoot->Find(pDestObject->id));
    ZeroMesh *pMesh = pDestObject->GetMesh();
    if (pSrc && pSrc->GetMesh() && pMesh && pMesh->IsTypeID(ZeroSkinMesh::rtti.typeId))
        static_cast<ZeroSkinMesh *>(pMesh)->RemapBones(static_cast<ZeroSkinMesh *>(pSrc->GetMesh()), pDestObjectRoot);
    for (ZeroObject *obj = pDestObject->GetChild(); obj; obj = obj->GetSibling())
        RemapBones(obj, pSrcObjectRoot, pDestObjectRoot);
}

void CAnimObject::SetupBones() {
    delete[] _Pos;
    delete[] _Rot;
    delete[] _Objects;
    _Pos = nullptr;
    _Rot = nullptr;
    _Objects = nullptr;
    if (!_Animations)
        return;
    const size_t bones = static_cast<size_t>(_Animations->_BoneCount);
    _Pos = new ZeroVector3[bones];
    _Rot = new ZeroQuaternion[bones];
    _Objects = new ZeroObject *[bones];
    for (size_t i = 0; i < bones; i++)
        _Objects[i] = static_cast<ZeroObject *>(Find(_Animations->_pBones[i]._Name));
}

void CAnimObject::Update() {
    for (int i = 0; i < _Animations->_BoneCount; i++)
        if (_Objects[i])
            _Objects[i]->SetLocalMatrix(ZeroMatrix(_Rot[i], ZeroVector4(_Pos[i], 1.0f)));
    UpdateWorldMatrix(true);
}

void CAnimObject::UpdateBeside() {
    for (int i = 0; i < _Animations->_BoneCount; i++)
        if (_Objects[i])
            _Objects[i]->SetLocalMatrixBeside(ZeroMatrix(_Rot[i], ZeroVector4(_Pos[i], 1.0f)));
    UpdateWorldMatrixBeside();
}

CRC CAnimObject::GetRttiTypeID() {
    return rtti.GetTypeID();  // inlined
}

bool CAnimObject::IsTypeID(CRC idcrc) const {
    return rtti.IsTypeID(idcrc) || CGameObject::IsTypeID(idcrc);
}

CRC CAnimObject::GetTypeID() const {
    return rtti.GetTypeID();
}

}  // namespace fswth
