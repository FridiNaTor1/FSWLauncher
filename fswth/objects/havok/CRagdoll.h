#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/objects/havok/CRagdollSkeleton.h"

namespace fswth {

class CRagdoll {
public:
    CRagdoll();
    ~CRagdoll();
    void Setup(CRagdollSkeleton *pPhysicalSkeleton, CGameObject *pVisualSkeleton);
    void Activate();
    void Deactivate();
    void ActivateLegs();
    void Update(float fDelta);
    bool Load(CBitStream *pStream);
    bool Save(CBitStream *pStream);
    static void DebugRenderAll(ZeroCamera *);
    void DebugRender(ZeroCamera *);
    void SetActivationImpulse(const ZeroVector3 &kPosition, const ZeroVector3 &kForce);
    bool ValidatePosition();
    void RestorePosition(float fDelta);
    void EnablePosture(CRagdollSkeleton::POSTURE ePosture, float fAmount, float fTime);
    void DisablePosture();
    void FreeFromGeometry(CHavokBody *pBody);
    void FreeFromGeometry();
    void UpdateBones(float fDelta);
    int GetBoneCount() const;
    CHavokBody *GetPhysicalBone(ZeroObject *pObject) const;
    CHavokBody *GetPhysicalBone(int) const;
    ZeroObject *GetVisualBone(CHavokBody *pBody) const;
    ZeroObject *GetVisualBone(int) const;
    int GetFilterGroup() const;
    CHavokBody *GetTorso() const;
    CRagdollSkeleton *GetSkeleton() const;
    bool IsActive() const;
    bool IsInPickUpPosition() const;
    bool IsGettingIntoPickupPosition() const;
    bool IsPickupPositionAllowed() const;
    uint32_t HashState() const;
    static uint32_t HashRagdollBones();
    static void UpdateMatrix(ZeroObject *pObject);
    void Reset();
    int FindIndexByRigidBody(CHavokBody *pBody) const;
    CHavokBody *FindRigidBodyByCRC(CRC) const;
    ZeroObject *FindObjectByCRC(CRC) const;
    void RenderBody(ZeroCamera *, CHavokBody *, const ZeroMatrix &);

    CRagdollSkeleton *_pSkeleton;
    bool _bActive;
    float _fActiveTime;
    float _fActivationImpulse;
    ZeroVector3 _kActivationImpulsePosition;
    ZeroVector3 _kActivationImpulseForce;
    CRagdollSkeleton::POSTURE _ePosture;
    float _fPostureForce;
    float _fPostureForceTarget;
    float _fPostureForceDelta;
    int _lFilterGroup;
    int _nBones;
    CHavokBody **_paPhysicalBones;
    ZeroObject **_paVisualBones;
    ZeroObject *_pRoot;
    CHavokBody *_pLeftFoot;
    CHavokBody *_pRightFoot;
    CHavokBody *_pLeftArm;
    CHavokBody *_pRightArm;
    CHavokBody *_pTorso;
    CHavokBody *_pCog;
    CAICell *_pValidCell;
    ZeroVector3 _kValidPosition;
    int _nConstraints;
    hkConstraintInstance **_paConstraints;
    hkPositionConstraintMotor *_pMotor;
};

}  // namespace fswth
