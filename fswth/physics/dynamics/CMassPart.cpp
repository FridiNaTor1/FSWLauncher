#include "fswth/physics/dynamics/CMassPart.h"

#include <algorithm>
#include <cmath>

#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroLine.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static const float CPART_REST_VELOCITY = 0.5f;

// What a particle moves: nothing, an object, a triangle of three corners (and nothing again)
enum : unsigned short { PARTICLE_OBJECT = 1, PARTICLE_POLYGON = 2, PARTICLE_FREE = 3 };

static ZeroVector3 Center(const CMPZeroPolyObjWrap &kPoly) {
    return (*kPoly._pV0 + *kPoly._pV1 + *kPoly._pV2) * 0.33333334f;
}

static void Move(const CMPZeroPolyObjWrap &kPoly, const ZeroVector3 &kBy) {
    *kPoly._pV0 += kBy;
    *kPoly._pV1 += kBy;
    *kPoly._pV2 += kBy;
}

CMassParticle::CMassParticle(float mass, void *pConnection, unsigned short eType)
    : _eType(eType), _pNext(nullptr), _mass(mass), _ooMass(1.0f / mass), _epsilon(0.4f), _startDelay(0.0f),
      _restCoeff(CPART_REST_VELOCITY), _bEvolveComplete(false), _bInContact(false) {
    if (eType == PARTICLE_POLYGON)
        _pZeroPolyObjWrap = static_cast<CMPZeroPolyObjWrap *>(pConnection);
    else
        _pZeroObject = static_cast<ZeroObject *>(pConnection);
}

void CMassParticle::SetPosition(ZeroVector3 position) {
    _position.x = position.x;
    _position.y = position.y;
    _position.z = position.z;
}

ZeroVector3 CMassParticle::GetPosition() {
    return _position;
}

void CMassParticle::Evolve(float t) {
    if (_bEvolveComplete)
        return;
    if (_startDelay > 0.0f) {
        _startDelay -= t;
        return;
    }
    _startDelay = 0.0f;
    if (_velocity.GetLength() < _restCoeff && _bInContact) {
        UpdateVisualObj(nullptr);
        _bEvolveComplete = true;
        return;
    }
    _lastFramePosition = _position;
    ODEDeriveStatesEuler(t);
    CalculateAuxilaries(t);
    const float fDrag = 1.0f - t * 0.29999998f;
    _linearMomentum.x *= fDrag;
    _linearMomentum.z *= fDrag;
    _force = ZeroVector3(0.0f, _mass * -5.0f, 0.0f);
}

void CMassParticle::UpdateVisualObj(const ZeroMatrix *pOwnerWorldMatrix) {
    if (_bEvolveComplete)
        return;
    if (_eType == PARTICLE_OBJECT) {
        _pZeroObject->SetLocalPosition(_position);
        _pZeroObject->UpdateWorldMatrix(true);
    } else if (_eType == PARTICLE_POLYGON && pOwnerWorldMatrix) {
        Move(*_pZeroPolyObjWrap, _position - Center(*_pZeroPolyObjWrap));
    }
}

void CMassParticle::ODEDeriveStatesEuler(float t) {
    _linearMomentum += _force * t;
    _position += _velocity * t;
}

void CMassParticle::CalculateAuxilaries(float t) {
    _velocity = _linearMomentum * _ooMass;
}

void CMassParticle::AddForce(ZeroVector3 addForce) {
    if (_startDelay <= 0.0f)
        _force += addForce;
}

void CMassParticle::AddImpulse(ZeroVector3 impulse) {
    if (_startDelay > 0.0f)
        return;
    _linearMomentum += impulse;
    _velocity = _linearMomentum * _ooMass;
    _bEvolveComplete = false;
}

void CMassParticle::SetInitalVelocity(ZeroVector3 initVel) {
    _velocity = initVel;
    _linearMomentum = _velocity * _mass;
}

CMassParticle::~CMassParticle() {
    if (_eType == PARTICLE_POLYGON)
        delete _pZeroPolyObjWrap;
}

bool CMassParticle::Bounce(const ZeroVector3 &kPoint, const ZeroVector3 &kNormal, float fGap) {
    const float fSpeed = kNormal.Dot(_linearMomentum);
    if (!(fSpeed < 0.0f))
        return false;
    const ZeroVector3 kSlide = (_linearMomentum - kNormal * fSpeed) * -1.0f;
    _position = kPoint + kNormal * fGap;
    AddImpulse(kNormal * (-fSpeed * (_epsilon + 1.0f)));
    const float fSlide = kSlide.GetLength(), fFriction = std::min(-fSpeed, fSlide * 0.01f);
    if (fFriction > 1e-05f)
        AddImpulse(kSlide * (1.0f / fSlide * fFriction));
    return true;
}

COriMassParticle::COriMassParticle(float mass, void *pConnection, unsigned short eType)
    : CMassParticle(mass, pConnection, eType), _angularDamping(1.0f), _matrix(GetIdentityMatrix()),
      _angularImpactCoeff(0.01f) {}

void COriMassParticle::Evolve(float t) {
    CMassParticle::Evolve(t);
    if (_bEvolveComplete) {
        _angularVelocity = ZeroVector3();
        return;
    }
    // A triangle keeps what it turned, so it gets the step alone
    ZeroVector3 kAngles = _angularVelocity * t;
    _eulerOrientation += kAngles;
    if (_eType != PARTICLE_POLYGON)
        kAngles = _eulerOrientation;
    _matrix = YawPitchRollMatrix(kAngles.x, kAngles.y, kAngles.z, ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f));
    _angularVelocity *= 1.0f - _angularDamping * t;
}

void COriMassParticle::AddImpulse(ZeroVector3 impulse) {
    CMassParticle::AddImpulse(impulse);
    const float fHit = (impulse * _ooMass).GetLengthSq() * _angularImpactCoeff * 20.0f;
    const uint32_t lSpin = static_cast<uint32_t>(std::max(fHit, 1.0f));
    ZeroRandom &kRand = CRandomManager::Get().GetEffectsRand();
    ZeroVector3 kSpin;
    kSpin.z = static_cast<float>(kRand.GetRand() % lSpin);
    kSpin.y = static_cast<float>(kRand.GetRand() % lSpin);
    kSpin.x = static_cast<float>(kRand.GetRand() % lSpin);
    _angularVelocity += kSpin;
}

void COriMassParticle::AddImpulse(ZeroVector3 pos, ZeroVector3 impulse) {
    _linearMomentum += impulse;
    _velocity = _linearMomentum * _ooMass;
    _angularVelocity = pos.Cross(impulse) * (_ooMass * 5.0f);
}

void COriMassParticle::UpdateVisualObj(const ZeroMatrix *pOwnerWorldMatrix) {
    if (_bEvolveComplete)
        return;
    if (_eType == PARTICLE_OBJECT) {
        _pZeroObject->SetLocalPosition(_position);
        _pZeroObject->UpdateWorldMatrix(true);
    } else if (_eType == PARTICLE_POLYGON && pOwnerWorldMatrix) {
        const CMPZeroPolyObjWrap &kPoly = *_pZeroPolyObjWrap;
        Move(kPoly, pOwnerWorldMatrix->UntransformVector(_position) - Center(kPoly));
        const ZeroVector3 kCenter = Center(kPoly);
        _matrix.Orthonormalize();
        for (ZeroVector3 *pCorner : {kPoly._pV0, kPoly._pV1, kPoly._pV2})
            *pCorner = _matrix.TransformVector(*pCorner - kCenter) + kCenter;
    }
}

COffsetOriMassParticle::COffsetOriMassParticle(float mass, void *pConnection, unsigned short eType)
    : COriMassParticle(mass, pConnection, eType) {}

void COffsetOriMassParticle::UpdateVisualObj(const ZeroMatrix *pOwnerWorldMatrix) {
    _position += _Offset;
    COriMassParticle::UpdateVisualObj(pOwnerWorldMatrix);
    _position -= _Offset;
}

CMassParticleGroup::CMassParticleGroup(unsigned short eType, ZeroObject *owner)
    : _eGroupType(eType), _pRoot(nullptr), _radius(0.0f), _timescale(1.0f), _bEnvInteractor(true), _pZeroOwner(owner) {}

void CMassParticleGroup::Evolve(float t) {
    for (CMassParticle *p = _pRoot; p; p = p->_pNext)
        p->Evolve(_timescale * t);
    for (CMassParticle *p = _pRoot; p; p = p->_pNext)
        p->UpdateVisualObj(_pZeroOwner ? &_pZeroOwner->GetWorldMatrixFast() : nullptr);
    if (!_bEnvInteractor)
        return;
    for (CMassParticle *p = _pRoot; p; p = p->_pNext) {
        if (p->_bEvolveComplete)
            continue;
        p->_bInContact = false;
        CHavokUtils::CCastResult kResult(3);
        if (!CHavokUtils::CastRay(p->_lastFramePosition, p->_position, kResult, HK_LAYER_RAYCAST_DEFAULT, 0))
            continue;
        const bool bGround = std::fabs(kResult._kNormal.y) > 0.2f;
        p->_bInContact = p->Bounce(kResult._kPoint, kResult._kNormal, 0.0001f) && bGround;
    }
}

void CMassParticleGroup::AddMassParticle(CMassParticle *pPart) {
    pPart->_pNext = _pRoot;
    _pRoot = pPart;
}

bool CMassParticleGroup::RemoveMassParticle(CMassParticle *pPart) {
    for (CMassParticle **p = &_pRoot; *p; p = &(*p)->_pNext)
        if (*p == pPart) {
            *p = pPart->_pNext;
            delete pPart;
            return true;
        }
    return false;
}

void CMassParticleGroup::DebugRender(ZeroCamera *pCam) {
    const ZeroColor kRed(0xffff0000u);
    for (const CMassParticle *p = _pRoot; p; p = p->_pNext) {
        const ZeroVector3 &at = p->_position;
        WorldCLine(pCam, kRed, kRed, at - ZeroVector3(0.0f, 0.1f, 0.0f), at + ZeroVector3(0.0f, 0.1f, 0.0f));
        WorldCLine(pCam, kRed, kRed, at + ZeroVector3(0.1f, 0.0f, 0.1f), at - ZeroVector3(0.1f, 0.0f, 0.1f));
    }
}

CMassParticleGroup::~CMassParticleGroup() {
    while (_pRoot) {
        CMassParticle *pPart = _pRoot;
        _pRoot = pPart->_pNext;
        delete pPart;
    }
    for (ZeroList<ZeroVector3 *>::Node *n = _segmentVertexList.GetFirst(); n; n = n->GetNext())
        delete[] n->info;
}

CMassParticle *CMassParticleCreator::CreateObjParticle(ZeroObject *pObj, float mass, unsigned short eType) {
    if (eType == PARTICLE_FREE)
        return new CMassParticle(mass, nullptr, eType);
    if (eType == PARTICLE_OBJECT)
        return new CMassParticle(mass, pObj, eType);
    return nullptr;
}

COriMassParticle *CMassParticleCreator::CreateOriObjParticle(ZeroObject *pObj, float mass, unsigned short eType) {
    return nullptr;
}

CMassParticleGroup *CMassParticleCreator::CreateOriPolyGroup(ZeroObject *pObj, float mass) {
    ZeroMesh *pMesh = pObj->GetMesh();
    if (!pMesh)
        return nullptr;
    CMassParticleGroup *pGroup = new CMassParticleGroup(PARTICLE_POLYGON, pObj);
    pGroup->_timescale = 0.85f;
    for (short n = 0; n < pMesh->GetNumPrimitives(); n++) {
        ZeroRenderDescriptor *pDesc = pMesh->GetPrimitive(n);
        ZeroVertexRecord rec;
        pDesc->Lock(0, rec);
        if (pDesc->primitive == ZERO_PRIMITIVE_TRIANGLELIST && pDesc->indexCount > 0) {
            ZeroVector3 *pCorners = new ZeroVector3[static_cast<size_t>(pDesc->indexCount)];
            pGroup->_segmentVertexList.Append(pCorners);
            for (int i = 0; i + 2 < pDesc->indexCount; i += 3, pCorners += 3) {
                for (int k = 0; k < 3; k++)
                    pCorners[k] = rec.GetPosition(rec.indexArray[i + k]);
                CMPZeroPolyObjWrap *pPoly = new CMPZeroPolyObjWrap{pCorners, pCorners + 1, pCorners + 2};
                COriMassParticle *pPart = new COriMassParticle(mass, pPoly, PARTICLE_POLYGON);
                pPart->_position = pObj->GetWorldMatrixFast().TransformVector(Center(*pPoly));
                pPart->_lastFramePosition = pPart->_position;
                pGroup->AddMassParticle(pPart);
            }
        }
        pDesc->Unlock();
    }
    return pGroup;
}

void COriMassParticle::SetOrientation(ZeroVector3) {
    UNPORTED("COriMassParticle::SetOrientation");  // inlined
}

ZeroVector3 COriMassParticle::GetOrientation() {
    UNPORTED_RETURN("COriMassParticle::GetOrientation", ZeroVector3);  // inlined
}

void COffsetOriMassParticle::SetOffset(const ZeroVector3 &value) {
    _Offset = value;  // inlined
}

const ZeroVector3 &COffsetOriMassParticle::GetOffset() {
    return _Offset;  // inlined
}

}  // namespace fswth
