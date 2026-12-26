#include "fswth/objects/havok/CRagdollSkeleton.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/runtime/unported.h"

namespace fswth {

[[maybe_unused]] static const char *s_aszBones[11] = {"rb_sld1_ct_rt_femur_root", "rb_sld1_ct_lf_femur_root",
        "rb_sld1_ct_lf_humerus_root", "rb_sld1_ct_lf_ulna", "rb_sld1_ct_thorA", "rb_sld1_ct_rt_humerus_root",
        "rb_sld1_ct_rt_ulna", "rb_sld1_ct_cog", "rb_sld1_ct_cervA", "rb_sld1_ct_lf_knee", "rb_sld1_ct_rt_knee"};
[[maybe_unused]] static CRC RAGDOLL_HEAD_ENTITY_CRC("headentity");
[[maybe_unused]] static CRC RAGDOLL_TORSO_ENTITY_CRC("torsoentity");
[[maybe_unused]] static CRC RAGDOLL_HIP_ENTITY_CRC("hipentity");
[[maybe_unused]] static CRC RAGDOLL_LEFT_UPPER_LEG_ENTITY_CRC("leftupperlegentity");
[[maybe_unused]] static CRC RAGDOLL_LEFT_LOWER_LEG_ENTITY_CRC("leftlowerlegentity");
[[maybe_unused]] static CRC RAGDOLL_RIGHT_UPPER_LEG_ENTITY_CRC("rightupperlegentity");
[[maybe_unused]] static CRC RAGDOLL_RIGHT_LOWER_LEG_ENTITY_CRC("rightlowerlegentity");
[[maybe_unused]] static CRC RAGDOLL_LEFT_UPPER_ARM_ENTITY_CRC("leftupperarmentity");
[[maybe_unused]] static CRC RAGDOLL_LEFT_LOWER_ARM_ENTITY_CRC("leftlowerarmentity");
[[maybe_unused]] static CRC RAGDOLL_RIGHT_UPPER_ARM_ENTITY_CRC("rightupperarmentity");
[[maybe_unused]] static CRC RAGDOLL_RIGHT_LOWER_ARM_ENTITY_CRC("rightlowerarmentity");

// A body's name is its bone's behind "rb_"
CRC CRagdollSkeleton::TranslateName(CRC crcReference) {
    for (const char *pBone : s_aszBones)
        if (CRC(pBone) == crcReference)
            return CRC(pBone + 3);
    return CRC();
}

CRagdollSkeleton::CRagdollSkeleton() {
    _pMeshDescriptor = nullptr;
    _nMatrices = 0;
    _pReferenceMatrices = _pReferenceInverses = nullptr;
    _apPostureMatrices[0] = nullptr;
    _apPostureMatrices[1] = nullptr;
    _apPostureMatrices[2] = nullptr;
}

CRagdollSkeleton::~CRagdollSkeleton() {
    delete[] _pReferenceMatrices;
    delete[] _pReferenceInverses;
    for (ZeroMatrix *pMatrices : _apPostureMatrices)
        delete[] pMatrices;
}

void CRagdollSkeleton::Load(CRC crcMesh) {
    if (_pMeshDescriptor)
        return;
    _pMeshDescriptor = CHavokManager::Get().FindMeshDescriptor(crcMesh);
    if (_pMeshDescriptor)
        for (auto *pNode = _pMeshDescriptor->_kShapes.Minimum(); pNode; pNode = pNode->Next())
            pNode->info->_flags = 0xf;  // flesh
}

int CRagdollSkeleton::GetRigidBodyDescriptorCount() const {
    return _pMeshDescriptor ? static_cast<int>(_pMeshDescriptor->_kBodies.GetCount()) : 0;
}

int CRagdollSkeleton::GetConstraintDescriptorCount() const {
    return _pMeshDescriptor ? static_cast<int>(_pMeshDescriptor->_kConstraints.GetCount()) : 0;
}

ZeroHavokRBDescriptor *CRagdollSkeleton::GetRigidBodyDescriptor(int iRigidBody) const {
    auto *pNode = _pMeshDescriptor ? _pMeshDescriptor->_kBodies.Minimum() : nullptr;
    while (pNode && iRigidBody-- > 0)
        pNode = pNode->Next();
    return pNode ? pNode->info : nullptr;
}

ZeroHavokCSDescriptor *CRagdollSkeleton::GetConstraintDescriptor(int iConstraint) const {
    auto *pNode = _pMeshDescriptor ? _pMeshDescriptor->_kConstraints.Minimum() : nullptr;
    while (pNode && iConstraint-- > 0)
        pNode = pNode->Next();
    return pNode ? pNode->info : nullptr;
}

// From a body to its bone: the bone in the skeleton against the body in the ragdoll's mesh
void CRagdollSkeleton::SetupMappings(ZeroObject *pSkeleton) {
    if (!_pMeshDescriptor || _nMatrices)
        return;
    _nMatrices = static_cast<int>(_pMeshDescriptor->_kBodies.GetCount());
    _pReferenceMatrices = new ZeroMatrix[_nMatrices];
    _pReferenceInverses = new ZeroMatrix[_nMatrices];
    const ZeroMatrix kInverse = pSkeleton->GetWorldMatrixSlow().GetInverse();
    int i = 0;
    for (auto *pNode = _pMeshDescriptor->_kBodies.Minimum(); pNode; pNode = pNode->Next()) {
        ZeroObject *pBone = static_cast<ZeroObject *>(pSkeleton->Find(TranslateName(pNode->info->_transFormCRC)));
        _pReferenceMatrices[i] =
                pBone->GetWorldMatrixSlow() * kInverse * pNode->info->_worldMatrix.GetInverse();
        _pReferenceInverses[i] = _pReferenceMatrices[i].GetInverse();
        i++;
    }
}

void CRagdollSkeleton::SetupPosture(CRagdollSkeleton::POSTURE ePosture, ZeroObject *pSkeleton) {
    if (_apPostureMatrices[ePosture])
        return;
    _apPostureMatrices[ePosture] = new ZeroMatrix[_nMatrices];
    const ZeroMatrix kInverse = pSkeleton->GetWorldMatrixSlow().GetInverse();
    auto *pNode = _pMeshDescriptor->_kBodies.Minimum();
    for (int i = 0; i < _nMatrices && pNode; i++, pNode = pNode->Next()) {
        ZeroObject *pBone = static_cast<ZeroObject *>(pSkeleton->Find(TranslateName(pNode->info->_transFormCRC)));
        _apPostureMatrices[ePosture][i] = pBone->GetWorldMatrixSlow() * kInverse;
    }
}

const ZeroMatrix &CRagdollSkeleton::GetPostureMatrix(CRagdollSkeleton::POSTURE ePosture, int iMatrix) const {
    return _apPostureMatrices[ePosture][iMatrix];
}

const ZeroMatrix &CRagdollSkeleton::GetReferenceMatrix(int iMatrix) const {
    return _pReferenceMatrices[iMatrix];  // inlined
}

const ZeroMatrix &CRagdollSkeleton::GetReferenceInverse(int i) const {
    return _pReferenceInverses[i];
}

void CRagdollSkeleton::SetTargetMatrices(ZeroObject *, int, CRC, CRC, const char *, const char *) {
    UNPORTED("CRagdollSkeleton::SetTargetMatrices");  // inlined
}

}  // namespace fswth
