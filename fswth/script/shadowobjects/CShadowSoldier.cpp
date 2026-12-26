#include "fswth/script/shadowobjects/CShadowSoldier.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

CShadowSoldier::CShadowSoldier() {
    CShadowSoldier::ClearData();
}

CShadowSoldier::CShadowSoldier(int iID) : CPhysicalObject(iID) {
    CShadowSoldier::ClearData();
}

void CShadowSoldier::ClearData() {
    CPhysicalObject::ClearData();
    _fMaxActionPoints = 10.0f;
    _fActionPoints = 12.0f;
    _fRegenRate = 2.0f;
    _objectType = SHADOW_SOLDIER;
    _pParentCore = nullptr;
    _fMovementCost = 5.0f;
}

void CShadowSoldier::Update(float fElapsedTime) {
    if (!_pParentCore || !_pParentCore->GetAISoldier())
        return;
    CPhysicalObject::Update(fElapsedTime);
    SetPosition(_pParentCore->GetAISoldier()->GetWorldPos());
    if (_fActionPoints < _fMaxActionPoints)
        _fActionPoints += _fRegenRate * fElapsedTime;
    if (_fActionPoints > _fMaxActionPoints)
        _fActionPoints = _fMaxActionPoints;
    if (_pParentCore->GetAISoldier()->_bMoving) {
        _fActionPoints -= _fMovementCost * fElapsedTime;
        if (_fActionPoints < 0.0f)
            _fActionPoints = 0.0f;
    }
}

void CShadowSoldier::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CPhysicalObject::LoadSave(pStream, pass);
}

CShadowSoldier::~CShadowSoldier() {

}

void CShadowSoldier::SetParentCore(CCore *value) {
    _pParentCore = value;  // inlined
}

CCore *CShadowSoldier::GetParentCore() {
    return _pParentCore;  // inlined
}

float CShadowSoldier::GetActionPoints() {
    return _fActionPoints;  // inlined
}

float CShadowSoldier::GetMaxActionPoints() {
    return _fMaxActionPoints;  // inlined
}

}  // namespace fswth
