#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/physics/World.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroMatrix.h"

namespace fswth {

class CHavokBody : public hkRigidBody {
public:
    CHavokBody(const hkRigidBodyCinfo &kInfo, bool bDynamic);
    ~CHavokBody() override;
    static CHavokBody *DynamicCast_(const hkEntity *pEntity);
    static bool IsHavokBody(const hkEntity *pEntity);
    bool Load(CBitStream *pStream);
    bool Save(CBitStream *pStream) const;
    ZeroMatrix GetWorldMatrix() const;
    void SetWorldMatrix(const ZeroMatrix &kMatrix);
    ZeroObject *GetReference() const;
    void SetReference(ZeroObject *pObject);
    const ZeroMatrix &GetReferenceMatrix() const;
    void SetReferenceMatrix(const ZeroMatrix &kMatrix);
    unsigned short GetID() const;
    uint32_t GetFlags(uint32_t) const;
    void SetFlags(uint32_t, uint32_t);
    float GetEffectTimer() const;
    void SetEffectTimer(float);
    const ZeroDynArray<hkConstraintInstance *,1> &GetIdleConstraints() const;
    void AttachIdleConstraint(hkConstraintInstance *pCSInstance);
    void DetachIdleConstraint(hkConstraintInstance *pCSInstance);
    void RemoveEmptyIdleConstraints();
    void DetachAllIdleConstraints();

    unsigned short _lFlags;
    unsigned short _lID;
    ZeroObject *_pReference;
    float _fEffectTimer;
    ZeroMatrix _kReferenceMatrix;
    ZeroDynArray<hkConstraintInstance *,1> _kIdleConstraints;
};


}  // namespace fswth
