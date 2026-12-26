#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CRagdollSkeleton {
public:
    enum POSTURE : int {
        POSTURE_DEFAULT, POSTURE_RELAXED, POSTURE_CUSTOM, POSTURE_COUNT,
    };

    static CRC TranslateName(CRC);
    CRagdollSkeleton();
    ~CRagdollSkeleton();
    void Load(CRC);
    void SetupMappings(ZeroObject *pSkeleton);
    void SetupPosture(CRagdollSkeleton::POSTURE ePosture, ZeroObject *pSkeleton);
    int GetRigidBodyDescriptorCount() const;
    int GetConstraintDescriptorCount() const;
    ZeroHavokRBDescriptor *GetRigidBodyDescriptor(int iRigidBody) const;
    ZeroHavokCSDescriptor *GetConstraintDescriptor(int iConstraint) const;
    const ZeroMatrix &GetReferenceMatrix(int) const;
    const ZeroMatrix &GetReferenceInverse(int) const;
    const ZeroMatrix &GetPostureMatrix(CRagdollSkeleton::POSTURE ePosture, int iMatrix) const;
    void SetTargetMatrices(ZeroObject *, int, CRC, CRC, const char *, const char *);

    CHavokMeshDescriptor *_pMeshDescriptor;
    int _nMatrices;
    ZeroMatrix *_pReferenceMatrices;
    ZeroMatrix *_pReferenceInverses;  // the original inverts them at every step
    ZeroMatrix *_apPostureMatrices[3];
};

}  // namespace fswth
