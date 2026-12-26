#include "fswth/ai/actors/CAIProp.h"

#include "fswth/gameobject/GameObject.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"

namespace fswth {

// An object of the level as somebody to shoot at. No code of the original ever makes one. It is here for own maps and
// scripts, there is no mission to compare it with.

CAIProp::CAIProp(const char *sLabel) : CAIActor(sLabel) {}

CAIProp::CAIProp(CRC Label) : CAIActor(Label) {}

CAIProp::~CAIProp() {}

// _pTargetObject is the place in the object that people aim at, null in an object without one
bool CAIProp::Setup(CGameObject *pObj, unsigned short TeamNum) {
    CAIActor::Setup(TeamNum);
    _pGameObject = pObj;
    _bPhysical = pObj->_pRigidBody != nullptr;
    _pTargetObject = static_cast<ZeroObject *>(pObj->ZeroBaseNode::Find(CRC("targetposition")));
    return true;
}

// For somebody who shoots from pFrom at a prop with a body: the point his bullet hits, 0.1 m towards him. When
// something else is in between, or without a body, the place itself. Without pFrom 2 m above it.
ZeroVector3 CAIProp::GetTargetPos(ZeroVector3 *pFrom) {
    const ZeroObject *pTarget = _pTargetObject ? _pTargetObject : _pGameObject;
    const ZeroVector4 &place = pTarget->_WorldMtx.posit___;
    ZeroVector3 pos(place.x, place.y, place.z);
    if (!_bPhysical)
        return pos;
    if (!pFrom) {
        pos.y += 2.0f;
        return pos;
    }
    CHavokUtils::CCastResult kResult(0x11);
    if (CHavokUtils::CastRay(*pFrom, pos, kResult, HK_LAYER_RAYCAST_DEFAULT, 0) && kResult._pObject == _pGameObject) {
        const ZeroVector3 backRay = Normalize(*pFrom - pos);
        pos = ZeroVector3(backRay.x * 0.1f + kResult._kPoint.x, backRay.y * 0.1f + kResult._kPoint.y,
                backRay.z * 0.1f + kResult._kPoint.z);
    }
    return pos;
}

// The original doesn't save the object it stands for
void CAIProp::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActor::LoadSave(pStream, pass);
}

void CAIProp::Update(float dt) {
    CAIActor::Update(dt);
}

bool CAIProp::Threat(CAIThreat &ioThreat) {
    return true;
}

CAIProp *CAIProp::GetPropPtr() {
    return this;
}

CGameObject *CAIProp::GetProp() {
    return _pGameObject;
}

ZeroVector3 CAIProp::GetWorldPos() {
    const ZeroVector4 &pos = _pGameObject->_WorldMtx.posit___;
    return ZeroVector3(pos.x, pos.y, pos.z);
}

ZeroVector3 CAIProp::GetEyePos(bool bApplyShifting, const bool bDontChangeAnything) {
    return GetWorldPos();
}

ZeroVector3 CAIProp::GetFeetPos() {
    return GetWorldPos();
}

const char *CAIProp::GetDebugName() const {
    return "CAIProp";
}

bool CAIProp::IsDead() {
    return _pGameObject->_lCurrentHealth == 0;
}

bool CAIProp::IsKOd() {
    return IsDead();
}

}  // namespace fswth
