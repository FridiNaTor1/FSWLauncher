#include "fswth/objects/havok/CRagdoll.h"

#include <algorithm>

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/physics/Constraints.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/gameobject/GameObject.h"
#include "fswth/objects/havok/CRagdollSkeleton.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/unported.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

// The bone's place comes from the world, the local matrix follows
static constexpr uint32_t FLAG_WORLD_CHANGED = 0x400000;

CRagdoll::CRagdoll() {
    Reset();
}

CRagdoll::~CRagdoll() {
    Deactivate();
    CHavokManager &kManager = CHavokManager::Get();
    for (int i = 0; i < _nConstraints; i++)
        if (_paConstraints[i])
            kManager.ReleaseConstraint(_paConstraints[i]);
    for (int i = 0; i < _nBones; i++)
        if (_paPhysicalBones[i]) {
            kManager.DetachBody(_paPhysicalBones[i]);
            _paPhysicalBones[i]->_pReference = nullptr;
            kManager.ReleaseRigidBody(_paPhysicalBones[i]);
        }
    if (_pMotor)
        _pMotor->removeReference();
    delete[] _paConstraints;
    delete[] _paPhysicalBones;
    delete[] _paVisualBones;
}

void CRagdoll::Reset() {
    _pSkeleton = nullptr;
    _bActive = false;
    _fActiveTime = 0.0f;
    _fActivationImpulse = 0.0f;
    _kActivationImpulsePosition = ZeroVector3(0.0f, 0.0f, 0.0f);
    _kActivationImpulseForce = ZeroVector3(0.0f, 0.0f, 0.0f);
    _ePosture = CRagdollSkeleton::POSTURE_DEFAULT;
    _fPostureForce = 0.0f;
    _fPostureForceTarget = 0.0f;
    _fPostureForceDelta = 0.0f;
    _lFilterGroup = 0;
    _nBones = 0;
    _paPhysicalBones = nullptr;
    _paVisualBones = nullptr;
    _pRoot = nullptr;
    _pLeftFoot = nullptr;
    _pRightFoot = nullptr;
    _pLeftArm = nullptr;
    _pRightArm = nullptr;
    _pTorso = nullptr;
    _pCog = nullptr;
    _pValidCell = nullptr;
    _kValidPosition = ZeroVector3(0.0f, 0.0f, 0.0f);
    _nConstraints = 0;
    _paConstraints = nullptr;
    _pMotor = nullptr;
}

// The bodies follow the animated bones until the ragdoll is switched on
void CRagdoll::Setup(CRagdollSkeleton *pPhysicalSkeleton, CGameObject *pVisualSkeleton) {
    if (!pPhysicalSkeleton || !pVisualSkeleton || _pSkeleton)
        return;
    CHavokManager &kManager = CHavokManager::Get();
    _bActive = false;
    _pSkeleton = pPhysicalSkeleton;
    _nBones = _pSkeleton->GetRigidBodyDescriptorCount();
    _paPhysicalBones = new CHavokBody *[_nBones]();
    _paVisualBones = new ZeroObject *[_nBones]();
    _nConstraints = _pSkeleton->GetConstraintDescriptorCount();
    _paConstraints = new hkConstraintInstance *[_nConstraints]();
    _pRoot = pVisualSkeleton;
    if (!_lFilterGroup)
        _lFilterGroup = kManager.CreateFilterGroup();
    for (int i = 0; i < _nBones; i++) {
        ZeroHavokRBDescriptor *pDesc = _pSkeleton->GetRigidBodyDescriptor(i);
        const CRC crcBone = CRagdollSkeleton::TranslateName(pDesc->_transFormCRC);
        _paVisualBones[i] = static_cast<ZeroObject *>(_pRoot->Find(crcBone));
        if (!_paVisualBones[i])
            continue;
        const ZeroMatrix kMatrix = _pSkeleton->GetReferenceInverse(i) * _paVisualBones[i]->_WorldMtx;
        CHavokBody *pBody = kManager.CreateRigidBody(pDesc, _lFilterGroup);
        _paPhysicalBones[i] = pBody;
        pBody->_pReference = pVisualSkeleton;
        pBody->SetWorldMatrix(kMatrix);
        pBody->m_motion.m_angularDamping = 2.0f;
        pBody->m_motion.m_linearDamping = 1.0f;
        pBody->setMotionType(hkMotion::MOTION_KEYFRAMED);
        CHavokUtils::SetEntityFilterLayerAndGroup(pBody, HK_LAYER_CHARACTER, _lFilterGroup);
        kManager.AttachBody(pBody, false);
        if (crcBone == CRC("sld1_ct_lf_knee"))
            _pLeftFoot = pBody;
        else if (crcBone == CRC("sld1_ct_rt_knee"))
            _pRightFoot = pBody;
        else if (crcBone == CRC("sld1_ct_lf_ulna"))
            _pLeftArm = pBody;
        else if (crcBone == CRC("sld1_ct_rt_ulna"))
            _pRightArm = pBody;
        else if (crcBone == CRC("sld1_ct_cog"))
            _pCog = pBody;
        else if (crcBone == CRC("sld1_ct_thorA"))
            _pTorso = pBody;
    }
    _pMotor = new hkPositionConstraintMotor(0.0f);
    _pMotor->m_constantRecoveryVelocity = 0.01f;
    for (int i = 0; i < _nConstraints; i++) {
        ZeroHavokCSDescriptor *pDesc = _pSkeleton->GetConstraintDescriptor(i);
        CHavokBody *pBodyA = FindRigidBodyByCRC(CRagdollSkeleton::TranslateName(pDesc->_RB1TransformCRC));
        CHavokBody *pBodyB = FindRigidBodyByCRC(CRagdollSkeleton::TranslateName(pDesc->_RB2TransformCRC));
        hkConstraintInstance *pConstraint = kManager.CreateConstraint(pDesc, pBodyA, pBodyB, false);
        if (!pConstraint)
            continue;
        _paConstraints[i] = pConstraint;
        if (auto *pRagdoll = dynamic_cast<hkPoweredRagdollConstraintData *>(pConstraint->m_data)) {
            pRagdoll->setConeMotor(_pMotor);
            pRagdoll->setPlaneMotor(_pMotor);
            pRagdoll->setTwistMotor(_pMotor);
        } else if (auto *pHinge = dynamic_cast<hkPoweredHingeConstraintData *>(pConstraint->m_data)) {
            pHinge->setMotor(_pMotor);
            pHinge->setTargetAngle(0.0f);
            pHinge->m_ignoreLimits = false;
        }
    }
}

void CRagdoll::SetActivationImpulse(const ZeroVector3 &kPosition, const ZeroVector3 &kForce) {
    _fActivationImpulse = 0.2f;
    _kActivationImpulsePosition.x = kPosition.x;
    _kActivationImpulsePosition.y = kPosition.y;
    _kActivationImpulsePosition.z = kPosition.z;
    _kActivationImpulseForce.x = kForce.x;
    _kActivationImpulseForce.y = kForce.y;
    _kActivationImpulseForce.z = kForce.z;
}

// Remembers the last place on the ground's cells; false when it lies outside of them or had to be moved
bool CRagdoll::ValidatePosition() {
    if (!_pRoot)
        return true;
    const ZeroVector3 kPosition = _pCog->getPosition().zero3();
    const auto Usable = [](CAICell *pCell) { return !pCell->IsStairs() && !(pCell->_Flags & 0x100); };
    CAICell *pCell = _pValidCell;
    if (!pCell || !pCell->ContainsPoint(&kPosition, true, nullptr, false, 2.0f) || !Usable(pCell))
        pCell = CAICellmap::Get().GetCell(kPosition, nullptr, 2.0f);
    if (!pCell || !Usable(pCell))
        return false;
    _kValidPosition = kPosition;
    _pValidCell = pCell;
    ZeroVector3 kNewPosition;
    ZeroList<ZeroVector3> kConstraints;
    if (!CAICellmap::Get().FreeCircleFromClosedEdges(
                kPosition, 1.0f, kNewPosition, pCell, &kConstraints, true, nullptr, false))
        return true;
    _kValidPosition.x = kNewPosition.x;
    _kValidPosition.z = kNewPosition.z;
    return false;
}

// At once for a negative time, else drawn there
void CRagdoll::RestorePosition(float fDelta) {
    if (!_pValidCell)
        return;
    if (fDelta < 0.0f) {
        _pCog->setPosition(hkVector4(_kValidPosition));
        _pRoot->ChangeLocal().posit___ = ZeroVector4(_kValidPosition.x, _kValidPosition.y, _kValidPosition.z, 1.0f);
        return;
    }
    const hkVector4 kPull = (hkVector4(_kValidPosition) - _pCog->getPosition()) * 10.0f;
    for (int i = 0; i < _nBones; i++)
        if (CHavokBody *pBody = _paPhysicalBones[i]; pBody && !pBody->isFixedOrKeyframed())
            pBody->applyForce(fDelta, kPull * pBody->getMass());
}

void CRagdoll::Activate() {
    _bActive = true;
    _fActiveTime = 0.0f;
    for (int i = 0; i < _nBones; i++)
        if (CHavokBody *pBody = _paPhysicalBones[i]; pBody->isFixedOrKeyframed()) {
            CHavokUtils::SetEntityFilterLayerAndGroup(pBody, HK_LAYER_RAGDOLL, _lFilterGroup);
            pBody->setMotionType(hkMotion::MOTION_DYNAMIC);
        }
    for (int i = 0; i < _nConstraints; i++)
        if (hkConstraintInstance *pConstraint = _paConstraints[i]; pConstraint && !pConstraint->m_world)
            CHavokManager::Get().AttachConstraint(pConstraint);
}

void CRagdoll::Deactivate() {
    if (!_bActive)
        return;
    _bActive = false;
    for (int i = 0; i < _nConstraints; i++)
        if (hkConstraintInstance *pConstraint = _paConstraints[i]; pConstraint && pConstraint->m_world)
            CHavokManager::Get().DetachConstraint(pConstraint);
    for (int i = 0; i < _nBones; i++)
        if (CHavokBody *pBody = _paPhysicalBones[i]; pBody->m_motion.m_type != hkMotion::MOTION_KEYFRAMED) {
            CHavokUtils::SetEntityFilterLayerAndGroup(pBody, HK_LAYER_CHARACTER, _lFilterGroup);
            pBody->setMotionType(hkMotion::MOTION_KEYFRAMED);
        }
}

// The motors get their targets but stay off: only the friction of the joints works. As in the original, which asks
// for the default posture whatever the wanted one is.
void CRagdoll::EnablePosture(CRagdollSkeleton::POSTURE ePosture, float fAmount, float fTime) {
    if (const float fForce = fAmount * 100.0f; _fPostureForceTarget != fForce) {
        _fPostureForceTarget = fForce;
        if (fTime <= 0.0f) {
            _fPostureForceDelta = 0.0f;
            _fPostureForce = fForce;
        } else {
            _fPostureForceDelta = (fForce - _fPostureForce) / fTime;
        }
        if (_pMotor)
            _pMotor->m_maxForce = _fPostureForce;
    }
    if (_ePosture == ePosture)
        return;
    _ePosture = ePosture;
    if (_paPhysicalBones[0])
        _paPhysicalBones[0]->activate();
    const auto Turn = [](ZeroMatrix kMatrix) {
        kMatrix.posit___ = ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f);
        return kMatrix;
    };
    for (int i = 0; i < _nConstraints; i++) {
        hkConstraintInstance *pConstraint = _paConstraints[i];
        if (!pConstraint)
            continue;
        auto *pRagdoll = dynamic_cast<hkPoweredRagdollConstraintData *>(pConstraint->m_data);
        auto *pHinge = dynamic_cast<hkPoweredHingeConstraintData *>(pConstraint->m_data);
        if (!pRagdoll && !pHinge)
            continue;
        const int iA = FindIndexByRigidBody(static_cast<CHavokBody *>(pConstraint->m_entities[0]));
        const int iB = FindIndexByRigidBody(static_cast<CHavokBody *>(pConstraint->m_entities[1]));
        const ZeroMatrix &kRefA = _pSkeleton->GetReferenceMatrix(iA), &kRefB = _pSkeleton->GetReferenceMatrix(iB);
        const ZeroQuaternion kWanted(
                Turn(kRefA * _pSkeleton->GetPostureMatrix(CRagdollSkeleton::POSTURE_DEFAULT, iA)) *
                Turn(kRefB * _pSkeleton->GetPostureMatrix(CRagdollSkeleton::POSTURE_DEFAULT, iB)).GetInverse());
        const ZeroQuaternion kNow(
                Turn(kRefA * _paVisualBones[iA]->_WorldMtx) * Turn(kRefB * _paVisualBones[iB]->_WorldMtx).GetInverse());
        const ZeroQuaternion q = (kWanted.GetConjugate() * kNow).GetNormalize();
        const hkQuaternion kTurn(q.x, q.y, q.z, q.s);
        if (pRagdoll) {
            pRagdoll->setTargetFromRelativeFrame(hkRotation(kTurn));
            pRagdoll->setMotorsActive(false);
        } else {
            hkQuaternion kAngle, kRest;
            kAngle.setMul(hkQuaternion(pHinge->m_frameA.m_rotation.transpose() * pHinge->m_frameB.m_rotation),
                    hkQuaternion(hkRotation(kTurn)));
            float fAngle;
            kAngle.decomposeRestAxis(pHinge->m_frameA.m_rotation.m_col0, kRest, fAngle);
            pHinge->setTargetAngle(fAngle);
            pHinge->setMotorActive(false);
        }
    }
}

void CRagdoll::FreeFromGeometry() {
    for (CHavokBody *pBody : {_pLeftArm, _pRightArm, _pLeftFoot, _pRightFoot})
        if (pBody)
            FreeFromGeometry(pBody);
}

// A limb's end that is behind a face comes out of it along the face's normal
void CRagdoll::FreeFromGeometry(CHavokBody *pBody) {
    hkAabb box;
    pBody->m_collidable.m_shape->getAabb(hkTransform(), 0.0f, box);
    hkTransform t = pBody->getTransform();
    const hkVector4 size = box.m_max - box.m_min;
    int iAxis = size.y > size.x;
    if (size.z > size[iAxis])
        iAxis = 2;
    const hkVector4 axis = t.m_rotation.columns()[iAxis];
    const ZeroVector3 kFrom = (axis * box.m_max[iAxis] + t.m_translation).zero3();
    const ZeroVector3 kTo = (axis * box.m_min[iAxis] + t.m_translation).zero3();
    CHavokUtils::CCastResult kResult(7);
    if (!CHavokUtils::CastRay(kFrom, kTo, kResult, HK_LAYER_RAYCAST_DEFAULT, 0))
        return;
    const ZeroVector3 &n = kResult._kNormal;
    const float fDepth = 0.0f - (n.z * (kTo.z - kResult._kPoint.z) + n.y * (kTo.y - kResult._kPoint.y) +
                                        (kTo.x - kResult._kPoint.x) * n.x);
    t.m_translation += hkVector4(n.x * fDepth, n.y * fDepth, n.z * fDepth);
    pBody->setTransform(t);
}

// Moves the bodies after the bones, or the bones after the bodies when the ragdoll works
void CRagdoll::UpdateBones(float fDelta) {
    const bool bTime = fDelta > 0.0f && fDelta < 0.1f;
    bool bMoved = false;
    for (int i = 0; i < _nBones; i++) {
        CHavokBody *pBody = _paPhysicalBones[i];
        ZeroObject *pBone = _paVisualBones[i];
        if (!pBody || !pBone)
            continue;
        const ZeroMatrix &kReference = _pSkeleton->GetReferenceMatrix(i);
        if (!pBody->isFixedOrKeyframed()) {
            if (!pBody->isActive())
                continue;
            pBone->SetWorldMatrix(kReference * pBody->GetWorldMatrix());
            pBone->_Flags |= FLAG_WORLD_CHANGED;
            bMoved = true;
            continue;
        }
        hkTransform t;
        t.setMul(hkTransform(pBone->_WorldMtx), hkTransform(_pSkeleton->GetReferenceInverse(i)));
        if (bTime)
            hkKeyFrameUtility::applyHardKeyFrame(t.m_translation, hkQuaternion(t.m_rotation), 1.0f / fDelta, pBody);
        else
            pBody->setTransform(t);
    }
    if (bMoved)
        UpdateMatrix(_pRoot);
}

void CRagdoll::Update(float fDelta) {
    if (!_pLeftFoot || !_pRightFoot || !_pCog || !_pRoot || !_bActive)
        return;
    if (_fPostureForceTarget != _fPostureForce) {
        _fPostureForce = _fPostureForceDelta * fDelta + _fPostureForce;
        if ((_fPostureForceDelta > 0.0f && _fPostureForceTarget <= _fPostureForce) ||
                (_fPostureForceDelta < 0.0f && _fPostureForce <= _fPostureForceTarget)) {
            _fPostureForce = _fPostureForceTarget;
            _fPostureForceDelta = 0.0f;
        }
        if (_pMotor)
            _pMotor->m_maxForce = _fPostureForce;
    }
    // The bones' speed from the animation comes in slowly, upwards least of all
    if (_fActiveTime <= 0.25f) {
        const float f = _fActiveTime * 4.0f;
        for (int i = 0; i < _nBones; i++) {
            const hkVector4 &v = _paPhysicalBones[i]->getLinearVelocity();
            _paPhysicalBones[i]->setLinearVelocity({v.x * f, v.y > 0.0f ? v.y * (f * 0.25f) : v.y, v.z * f});
        }
    }
    if (_fActivationImpulse > 0.0f) {
        for (int i = 0; i < _nBones; i++) {
            const float fDistance =
                    (_kActivationImpulsePosition - _paPhysicalBones[i]->getPosition().zero3()).GetLength();
            if (fDistance <= 1.0f)
                _paPhysicalBones[i]->applyForce(
                        fDelta, hkVector4(_kActivationImpulseForce) * (1.0f - fDistance * 0.25f) * 100.0f);
        }
        _fActivationImpulse -= fDelta;
    }
    _fActiveTime += fDelta;
    // The man lies where his hips are, his front away from the feet
    const hkVector4 &kCog = _pCog->getPosition(), &kLeft = _pLeftFoot->getPosition(), &kRight = _pRightFoot->getPosition();
    ZeroVector3 kFront(kCog.x - (kLeft.x + kRight.x) * 0.5f, kCog.y - (kLeft.y + kRight.y) * 0.5f,
            kCog.z - (kLeft.z + kRight.z) * 0.5f);
    ZeroMatrix kMatrix = GetIdentityMatrix();
    kMatrix.posit___ = ZeroVector4(kCog.x, kCog.y, kCog.z, 1.0f);
    if (kFront.z * kFront.z + kFront.x * kFront.x > 0.0f) {
        kFront.NormalizeXZ();
        kMatrix.right___ = ZeroVector4(kFront.x, 0.0f, kFront.z, 0.0f);
        kMatrix.front___ = ZeroVector4(kFront.z, 0.0f, 0.0f - kFront.x, 0.0f);
    }
    _pRoot->SetLocalMatrix(kMatrix);
}

CHavokBody *CRagdoll::GetPhysicalBone(ZeroObject *pObject) const {
    for (int i = 0; i < _nBones; i++)
        if (_paVisualBones[i] == pObject)
            return _paPhysicalBones[i];
    return nullptr;
}

ZeroObject *CRagdoll::GetVisualBone(CHavokBody *pBody) const {
    const int i = FindIndexByRigidBody(pBody);
    return i < 0 ? nullptr : _paVisualBones[i];
}

int CRagdoll::FindIndexByRigidBody(CHavokBody *pBody) const {
    for (int i = 0; i < _nBones; i++)
        if (_paPhysicalBones[i] == pBody)
            return i;
    return -1;
}

CHavokBody *CRagdoll::FindRigidBodyByCRC(CRC crcName) const {
    for (int i = 0; i < _nBones; i++)
        if (_paVisualBones[i]->id == crcName)
            return _paPhysicalBones[i];
    return nullptr;
}

ZeroObject *CRagdoll::FindObjectByCRC(CRC crcName) const {
    for (int i = 0; i < _nBones; i++)
        if (_paVisualBones[i]->id == crcName)
            return _paVisualBones[i];
    return nullptr;
}

// Like UpdateWorldMatrix, but bones that a body moved get their local matrix instead
void CRagdoll::UpdateMatrix(ZeroObject *pObject) {
    ZeroObject *pParent = pObject->GetParent();
    if (pObject->_Flags & FLAG_WORLD_CHANGED) {
        pObject->SetLocalMatrix(pParent ? pObject->_WorldMtx * pParent->_WorldMtx.GetInverse() : pObject->_WorldMtx);
        pObject->_Flags &= ~FLAG_WORLD_CHANGED;
    } else {
        const ZeroMatrix &kLocal = pObject->_LocalMtx;
        pObject->SetWorldMatrix(pParent ? kLocal * pParent->_WorldMtx : kLocal);
    }
    for (ZeroObject *pChild = pObject->GetChild(); pChild; pChild = pChild->GetSibling())
        UpdateMatrix(pChild);
}

// The turning part of a matrix, row by row
template <class F>
static void ForRotation(hkMatrix3 &m, F f) {
    for (int i = 0; i < 3; i++)
        for (hkVector4 *pColumn : {&m.m_col0, &m.m_col1, &m.m_col2})
            f((*pColumn)[i]);
}

bool CRagdoll::Load(CBitStream *pStream) {
    _bActive = pStream->ReadBit();
    _fActiveTime = pStream->ReadF32();
    _ePosture = static_cast<CRagdollSkeleton::POSTURE>(
            pStream->ReadBits(CBitStream::CalcBitSize(CRagdollSkeleton::POSTURE_COUNT)));
    _fPostureForce = pStream->ReadF32();
    _fPostureForceTarget = pStream->ReadF32();
    _fPostureForceDelta = pStream->ReadF32();
    if (pStream->ReadBit()) {
        _fActivationImpulse = pStream->ReadF32();
        _kActivationImpulsePosition = pStream->ReadVector3();
        _kActivationImpulseForce = pStream->ReadVector3();
    }
    if (const int lFilterGroup = static_cast<int>(pStream->ReadBits(16)); _lFilterGroup != lFilterGroup) {
        _lFilterGroup = lFilterGroup;
        for (int i = 0; i < _nBones; i++)
            CHavokUtils::SetEntityFilterGroup(_paPhysicalBones[i], lFilterGroup);
    }
    if (!_bActive)
        return true;
    for (int i = 0; i < _nBones; i++)
        if (_paPhysicalBones[i] && !_paPhysicalBones[i]->Load(pStream))
            return false;
    if (_pMotor)
        _pMotor->m_maxForce = pStream->ReadF32();
    for (int i = 0; i < _nConstraints; i++) {
        hkConstraintInstance *pConstraint = _paConstraints[i];
        if (!pConstraint)
            continue;
        CHavokManager::Get().AttachConstraint(pConstraint);
        if (auto *pRagdoll = dynamic_cast<hkPoweredRagdollConstraintData *>(pConstraint->m_data)) {
            ForRotation(pRagdoll->m_target, [&](float &f) { f = pStream->ReadF32(); });
            pRagdoll->setMotorsActive(pStream->ReadBit());
        } else if (auto *pHinge = dynamic_cast<hkPoweredHingeConstraintData *>(pConstraint->m_data)) {
            pHinge->setTargetAngle(pStream->ReadF32());
            pHinge->setMotorActive(pStream->ReadBit());
        }
    }
    return true;
}

bool CRagdoll::Save(CBitStream *pStream) {
    pStream->WriteBit(_bActive);
    pStream->WriteF32(_fActiveTime);
    pStream->WriteBits(_ePosture, CBitStream::CalcBitSize(CRagdollSkeleton::POSTURE_COUNT));
    pStream->WriteF32(_fPostureForce);
    pStream->WriteF32(_fPostureForceTarget);
    pStream->WriteF32(_fPostureForceDelta);
    pStream->WriteBit(_fActivationImpulse > 0.0f);
    if (_fActivationImpulse > 0.0f) {
        pStream->WriteF32(_fActivationImpulse);
        pStream->WriteVector3(_kActivationImpulsePosition);
        pStream->WriteVector3(_kActivationImpulseForce);
    }
    pStream->WriteBits(static_cast<uint32_t>(_lFilterGroup) & 0xffff, 16);
    if (!_bActive)
        return true;
    for (int i = 0; i < _nBones; i++)
        if (_paPhysicalBones[i] && !_paPhysicalBones[i]->Save(pStream))
            return false;
    if (_pMotor)
        pStream->WriteF32(_pMotor->m_maxForce);
    for (int i = 0; i < _nConstraints; i++) {
        if (!_paConstraints[i])
            continue;
        if (auto *pRagdoll = dynamic_cast<hkPoweredRagdollConstraintData *>(_paConstraints[i]->m_data)) {
            ForRotation(pRagdoll->m_target, [&](float &f) { pStream->WriteF32(f); });
            pStream->WriteBit(pRagdoll->getMotorsActive());
        } else if (auto *pHinge = dynamic_cast<hkPoweredHingeConstraintData *>(_paConstraints[i]->m_data)) {
            pStream->WriteF32(pHinge->m_targetAngle);
            pStream->WriteBit(pHinge->m_motorActive);
        }
    }
    return true;
}

uint32_t CRagdoll::HashState() const {
    uint32_t hash = _bActive ^ _pRoot->id.crc;
    for (int i = 0; i < _nBones; i++) {
        if (!_paVisualBones[i])
            continue;
        const ZeroMatrix &m = _paVisualBones[i]->_WorldMtx;
        for (const ZeroVector4 *pRow : {&m.front___, &m.up___, &m.right___, &m.posit___})
            hash ^= FloatBits(pRow->x) ^ FloatBits(pRow->y) ^ FloatBits(pRow->z) ^ FloatBits(pRow->w);
        if (_paPhysicalBones[i] && _bActive)
            for (const hkVector4 *v : {&_paPhysicalBones[i]->getLinearVelocity(), &_paPhysicalBones[i]->getAngularVelocity()})
                hash ^= FloatBits(v->x) ^ FloatBits(v->y) ^ FloatBits(v->z);
    }
    return hash;
}

uint32_t CRagdoll::HashRagdollBones() {
    uint32_t hash = 0;
    ZeroList<CCore *> kCores;
    CAIManager::Get().GetHumanTargetList(kCores);
    for (auto *pNode = kCores.first; pNode; pNode = pNode->next) {
        CAIActor *pActor = pNode->info->_pActor;
        CAISoldier *pSoldier = pActor ? pActor->GetSoldierPtr() : nullptr;
        if (pSoldier && pSoldier->_pSoldier && pSoldier->_pSoldier->_pRagdoll)
            hash ^= pSoldier->_pSoldier->_pRagdoll->HashState();
    }
    return hash;
}

void CRagdoll::ActivateLegs() {}

void CRagdoll::DebugRenderAll(ZeroCamera *) {
    UNPORTED("CRagdoll::DebugRenderAll");  // inlined
}

void CRagdoll::DebugRender(ZeroCamera *) {
    UNPORTED("CRagdoll::DebugRender");  // inlined
}

void CRagdoll::DisablePosture() {}

int CRagdoll::GetBoneCount() const {
    return _nBones;  // inlined
}

CHavokBody *CRagdoll::GetPhysicalBone(int i) const {
    return _paPhysicalBones[i];  // inlined
}

ZeroObject *CRagdoll::GetVisualBone(int i) const {
    return _paVisualBones[i];  // inlined
}

int CRagdoll::GetFilterGroup() const {
    return _lFilterGroup;  // inlined
}

CHavokBody *CRagdoll::GetTorso() const {
    return _pTorso;  // inlined
}

CRagdollSkeleton *CRagdoll::GetSkeleton() const {
    return _pSkeleton;  // inlined
}

bool CRagdoll::IsActive() const {
    return _bActive;  // inlined
}

bool CRagdoll::IsInPickUpPosition() const {
    UNPORTED_RETURN("CRagdoll::IsInPickUpPosition", bool);  // inlined
}

bool CRagdoll::IsGettingIntoPickupPosition() const {
    UNPORTED_RETURN("CRagdoll::IsGettingIntoPickupPosition", bool);  // inlined
}

bool CRagdoll::IsPickupPositionAllowed() const {
    UNPORTED_RETURN("CRagdoll::IsPickupPositionAllowed", bool);  // inlined
}

void CRagdoll::RenderBody(ZeroCamera *, CHavokBody *, const ZeroMatrix &) {
    UNPORTED("CRagdoll::RenderBody");  // inlined
}

}  // namespace fswth
