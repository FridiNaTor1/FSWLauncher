#include "fswth/script/triggers/CGrenadeDetectTrigger.h"

#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CGrenadeDetectTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CGrenadeDetectTrigger::CreateInstance, "CGrenadeDetectTrigger");

CTrigger CGrenadeDetectTrigger::CreateTrigger(CCore *pObserver, unsigned int lFlags, float fDistance, bool bSeenOnly) {
    return CTrigger(new CGrenadeDetectTrigger(pObserver, lFlags, fDistance, bSeenOnly));
}

CTrigger CGrenadeDetectTrigger::CreateTrigger(CLocator *pLocator, float fDistance) {
    return CTrigger(new CGrenadeDetectTrigger(pLocator, fDistance));
}

CGrenadeDetectTrigger::CGrenadeDetectTrigger(CCore *pObserver, unsigned int lFlags, float fDistance, bool bSeenOnly)
    : CTriggerExpression(true), _pObserver(pObserver), _vLocator(), _lFlags(lFlags), _kTriggerIDs(),
      _fDistance(fDistance), _bSeenOnly(bSeenOnly),
      _vAverageDir(), _vAveragePos() {}

CGrenadeDetectTrigger::CGrenadeDetectTrigger(CLocator *pLocator, float fDistance)
    : CTriggerExpression(true), _pObserver(), _vLocator(pLocator->_position), _lFlags(3), _kTriggerIDs(),
      _fDistance(fDistance), _bSeenOnly(),
      _vAverageDir(), _vAveragePos() {}

void CGrenadeDetectTrigger::Clear() {
    _lFlags = 0;
    _kTriggerIDs.RemoveAll();
    _fDistance = 0.0f;
    _bSeenOnly = false;
    _pObserver = nullptr;
    _vLocator = ZeroVector3(0.0f, 0.0f, 0.0f);
}

bool CGrenadeDetectTrigger::Update(float fDelta) {
    if (_pObserver && _pObserver->_coreState != CCore::CSTATE_ACTIVE)
        return false;
    CAISoldier *pSoldier = _pObserver ? _pObserver->GetAISoldier() : nullptr;
    CAIVehicle *pVehicle = _pObserver ? _pObserver->GetAIVehicle() : nullptr;
    ZeroVector3 pos = _vLocator, facing;
    if (pSoldier) {
        pos = pSoldier->GetWorldPos();
        if (_bSeenOnly)
            pSoldier->GetCurrFacing(&facing);
    } else if (pVehicle) {
        pos = pVehicle->GetEyePos(false, false);
        if (_bSeenOnly) {
            const ZeroVector4 &front = pVehicle->_pVehicle->_WorldMtx.front___;
            facing.Set(front.x, front.y, front.z);
        }
    }
    _kTriggerIDs.RemoveAll();
    _vAveragePos.Set(0.0f, 0.0f, 0.0f);
    _vAverageDir.Set(0.0f, 0.0f, 0.0f);
    for (auto *node = CProjectileManager::Get()._kProjectiles.GetFirst(); node; node = node->GetNext()) {
        const CProjectile &projectile = *node->info;
        CAISoldier *pThrower = projectile._pOwner ? projectile._pOwner->GetAISoldier() : nullptr;
        if (!pThrower || (projectile._eType != CProjectile::PR_HANDGRENADE &&
                projectile._eType != CProjectile::PR_M4GRENADE && projectile._eType != CProjectile::PR_SMOKEGRENADE))
            continue;
        if ((pSoldier && !pSoldier->TakesFireFrom(*pThrower, BT_NORMAL)) ||
                (pVehicle && !pVehicle->TakesFireFrom(*pThrower, BT_NORMAL)))
            continue;
        const ZeroVector3 &where = projectile._kPos;
        const float dx = pos.x - where.x, dy = pos.y - where.y, dz = pos.z - where.z;
        if (!(dz * dz + dy * dy + dx * dx <= _fDistance * _fDistance))
            continue;
        if (_bSeenOnly && !(facing.z * (where.z - pos.z) + (where.x - pos.x) * facing.x > 0.0f))
            continue;
        // Only those on their way down, not yet gone off
        if (!(projectile._kDir.y < 0.0f) || projectile._bHasDetonated)
            continue;
        _vAveragePos += where;
        _vAverageDir += projectile._kDir;
        EntityID kID;
        kID._n = CScriptManager::Get().GetScriptIDForActor(pThrower)._n;
        _kTriggerIDs.Append(kID);
    }
    const int count = _kTriggerIDs.GetCount();
    if (count < 1)
        return false;
    const float scale = 1.0f / static_cast<float>(count);
    _vAveragePos *= scale;
    _vAverageDir *= scale;
    return true;
}

void CGrenadeDetectTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE: SavePtr(pStream, _pObserver); break;
    case LSP_LINK_LOAD: _pObserver = static_cast<CCore *>(LoadPtr(pStream)); break;
    case LSP_SAVE:
        pStream->WriteI8(_lFlags);
        pStream->WriteF32(_fDistance);
        pStream->WriteBit(_bSeenOnly);
        pStream->WriteVector3(_vLocator);
        break;
    case LSP_LOAD:
        _lFlags = static_cast<unsigned int>(pStream->ReadI8());
        _fDistance = pStream->ReadF32();
        _bSeenOnly = pStream->ReadBit();
        _vLocator = pStream->ReadVector3();
        break;
    default: break;
    }
}

uint32_t CGrenadeDetectTrigger::HashState() const {
    uint32_t hash = CExpression::HashState() ^ HashCore(_pObserver) ^ _lFlags ^ FloatBits(_fDistance);
    for (auto *node = _kTriggerIDs.GetFirst(); node; node = node->GetNext())
        hash ^= static_cast<uint32_t>(node->info._n);
    return hash;
}

CGrenadeDetectTrigger::CGrenadeDetectTrigger()
    : CTriggerExpression(true), _pObserver(), _vLocator(), _lFlags(), _kTriggerIDs(), _fDistance(), _bSeenOnly(),
      _vAverageDir(),
      _vAveragePos() {}

CExpression *CGrenadeDetectTrigger::CreateInstance(CBitStream *pStream) {
    return new CGrenadeDetectTrigger();
}

CRC CGrenadeDetectTrigger::GetTypeID() const {
    return _crcTrigger;
}

EntityID CGrenadeDetectTrigger::GetEntity() const {
    return _kTriggerIDs.GetFirst()->info;
}

const ZeroList<EntityID> &CGrenadeDetectTrigger::GetEntityList() const {
    return _kTriggerIDs;
}

ZeroVector3 CGrenadeDetectTrigger::GetVector() const {
    return _vAverageDir;
}

ZeroVector3 CGrenadeDetectTrigger::GetPosition() const {
    return _vAveragePos;
}

const char *CGrenadeDetectTrigger::GetDebugName() const {
    return "CGrenadeDetectTrigger";
}

}  // namespace fswth
