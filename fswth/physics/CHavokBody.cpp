#include "fswth/physics/CHavokBody.h"

#include "fswth/libraries/physics/Constraints.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/runtime/xbox_types.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

static CRC s_crcType("CHavokBody");

CHavokBody::CHavokBody(const hkRigidBodyCinfo &kInfo, bool bDynamic)
    : hkRigidBody(kInfo), _lFlags(0), _lID(0), _pReference(nullptr), _fEffectTimer(0), _kReferenceMatrix(GetIdentityMatrix()) {
    addProperty(0x2000, hkPropertyValue(static_cast<int>(s_crcType.GetCRC())));
    if (bDynamic)
        _lFlags |= 0x200;
    else
        _lID = CHavokManager::Get()._lNextRigidBodyID++;
}

CHavokBody::~CHavokBody() {
    for (int i = 0; i < _kIdleConstraints.GetCount(); i++)
        if (_kIdleConstraints[i])
            _kIdleConstraints[i]->removeReference();
}

bool CHavokBody::IsHavokBody(const hkEntity *pEntity) {
    return static_cast<uint32_t>(pEntity->getProperty(0x2000).m_int) == s_crcType.GetCRC();
}

void CHavokBody::SetReference(ZeroObject *pObject) {
    _pReference = pObject;
}

void CHavokBody::SetReferenceMatrix(const ZeroMatrix &kMatrix) {
    _lFlags |= 0x2000;
    _kReferenceMatrix = kMatrix;
}

ZeroMatrix CHavokBody::GetWorldMatrix() const {
    return convert(getTransform());
}

void CHavokBody::SetWorldMatrix(const ZeroMatrix &kMatrix) {
    setTransform(convert(kMatrix));
}

void CHavokBody::AttachIdleConstraint(hkConstraintInstance *pCSInstance) {
    _kIdleConstraints.Add(pCSInstance);
    pCSInstance->addReference();
}

void CHavokBody::DetachIdleConstraint(hkConstraintInstance *pCSInstance) {
    const int i = _kIdleConstraints.Find(pCSInstance);
    if (i < 0)
        return;  // the original assumes that it is there
    _kIdleConstraints[i] = nullptr;
    pCSInstance->removeReference();
}

void CHavokBody::RemoveEmptyIdleConstraints() {
    int nCount = 0;
    for (int i = 0; i < _kIdleConstraints.GetCount(); i++)
        if (_kIdleConstraints[i])
            _kIdleConstraints[nCount++] = _kIdleConstraints[i];
    _kIdleConstraints.SetCount(nCount);
}

void CHavokBody::DetachAllIdleConstraints() {
    for (int i = 0; i < _kIdleConstraints.GetCount(); i++) {
        hkConstraintInstance *pInstance = _kIdleConstraints[i];
        if (!pInstance)
            continue;
        CHavokBody *pOther = static_cast<CHavokBody *>(pInstance->m_entities[pInstance->m_entities[0] == this]);
        _kIdleConstraints[i] = nullptr;
        if (pOther) {
            pOther->DetachIdleConstraint(pInstance);
            pOther->RemoveEmptyIdleConstraints();
        }
        pInstance->removeReference();
    }
    _kIdleConstraints.Reset();
}

bool CHavokBody::Load(CBitStream *pStream) {
    m_collidable.m_collisionFilterInfo = pStream->ReadBits(32);
    if (m_world)
        m_world->changed(this);
    const bool bWasPinned = CHavokUtils::IsPinned(this), bPinned = pStream->ReadBit();
    if (bWasPinned)
        CHavokUtils::UnPin(this);
    const bool bWasInWorld = m_world != nullptr, bInWorld = pStream->ReadBit();
    const bool bWasFixed = isFixed(), bFixed = pStream->ReadBit();
    const bool bWasKeyframed = isFixedOrKeyframed() && !isFixed(), bKeyframed = pStream->ReadBit();
    hkTransform t;
    for (int i = 0; i < 3; i++)
        t.m_translation[i] = pStream->ReadF32();
    for (int i = 0; i < 3; i++)
        for (hkVector4 *pColumn : {&t.m_rotation.m_col0, &t.m_rotation.m_col1, &t.m_rotation.m_col2})
            (*pColumn)[i] = pStream->ReadF32();
    setTransform(t);
    if (bWasInWorld && !bInWorld)
        CHavokUtils::DetachBodyAndConstraints(this);
    if ((bWasFixed || bWasKeyframed) && !bFixed && !bKeyframed)
        setMotionType(hkMotion::MOTION_DYNAMIC);
    else if (bFixed && !bWasFixed)
        setMotionType(hkMotion::MOTION_FIXED);
    else if (bKeyframed && !bWasKeyframed)
        setMotionType(hkMotion::MOTION_KEYFRAMED);
    if (!bWasInWorld && bInWorld) {
        CHavokManager::Get().AttachBody(this, false);
        CHavokUtils::AttachConstraints(this);
    }
    if (pStream->ReadBit()) {
        hkVector4 v[2];
        for (hkVector4 &f : v)
            for (int i = 0; i < 4; i++)
                f[i] = pStream->ReadF32();
        setLinearVelocity(v[0]);
        setAngularVelocity(v[1]);
        activate();
    }
    if (bPinned)
        CHavokUtils::Pin(this);
    _lFlags = static_cast<unsigned short>((_lFlags & ~0x400) | (pStream->ReadBit() ? 0x400 : 0));
    return true;
}

bool CHavokBody::Save(CBitStream *pStream) const {
    pStream->WriteBits(m_collidable.m_collisionFilterInfo, 32);
    pStream->WriteBit(CHavokUtils::IsPinned(this));
    pStream->WriteBit(m_world != nullptr);
    pStream->WriteBit(isFixed());
    pStream->WriteBit(isFixedOrKeyframed() && !isFixed());
    const hkTransform &t = getTransform();
    for (int i = 0; i < 3; i++)
        pStream->WriteF32(t.m_translation[i]);
    for (int i = 0; i < 3; i++)
        for (const hkVector4 *pColumn : {&t.m_rotation.m_col0, &t.m_rotation.m_col1, &t.m_rotation.m_col2})
            pStream->WriteF32((*pColumn)[i]);
    pStream->WriteBit(isActive());
    if (isActive())
        for (const hkVector4 *v : {&getLinearVelocity(), &getAngularVelocity()})
            for (int i = 0; i < 4; i++)
                pStream->WriteF32((*v)[i]);
    pStream->WriteBit(_lFlags >> 10 & 1);
    return true;
}

CHavokBody *CHavokBody::DynamicCast_(const hkEntity *pEntity) {
    return pEntity && IsHavokBody(pEntity) ? const_cast<CHavokBody *>(static_cast<const CHavokBody *>(pEntity)) : nullptr;
}

ZeroObject *CHavokBody::GetReference() const {
    return _pReference;  // inlined
}

const ZeroMatrix &CHavokBody::GetReferenceMatrix() const {
    return _kReferenceMatrix;  // inlined
}

unsigned short CHavokBody::GetID() const {
    return _lID;  // inlined
}

uint32_t CHavokBody::GetFlags(uint32_t lMask) const {
    return _lFlags & lMask;  // inlined
}

void CHavokBody::SetFlags(uint32_t lNewFlags, uint32_t lMask) {
    _lFlags = static_cast<unsigned short>((_lFlags & ~lMask) | (lNewFlags & lMask));  // inlined
}

float CHavokBody::GetEffectTimer() const {
    return _fEffectTimer;  // inlined
}

void CHavokBody::SetEffectTimer(float value) {
    _fEffectTimer = value;  // inlined
}

const ZeroDynArray<hkConstraintInstance *,1> &CHavokBody::GetIdleConstraints() const {
    return _kIdleConstraints;  // inlined
}

}  // namespace fswth
