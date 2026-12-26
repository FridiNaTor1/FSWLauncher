#include "fswth/script/triggers/CProximityTrigger.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CProximityTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CProximityTrigger::CreateInstance,
        "CProximityTrigger");

CTrigger CProximityTrigger::CreateTrigger(CRC cTarget, float fDist, CRC cObserver) {
    return CTrigger(new CProximityTrigger(cTarget, fDist, cObserver));
}

CTrigger CProximityTrigger::CreateTrigger(CCore *pTargetCore, float fDist, int lFlags) {
    return CTrigger(new CProximityTrigger(pTargetCore, fDist, lFlags));
}

CProximityTrigger::CProximityTrigger(CRC cTarget, float fDist, CRC cObserver)
    : CTriggerExpression(true), _pTargetCore(CSpawnManager::Get().GetCore(cTarget)),
      _pTargetLocator(CScriptManager::Get().GetLocator(cTarget)),
      _pTargetGroupDef(CGroupManager::Get().GetGroupDefinition(cTarget)), _DistanceSq(fDist * fDist),
      _pCore(CSpawnManager::Get().GetCore(cObserver)), _pGroupDef(CGroupManager::Get().GetGroupDefinition(cObserver)),
      _lFlags() {}

CProximityTrigger::CProximityTrigger(CCore *pTargetCore, float fDist, int lFlags) : CProximityTrigger() {
    _lFlags = lFlags;
    _pTargetCore = pTargetCore;
    _DistanceSq = fDist * fDist;
}

void CProximityTrigger::Clear() {
    _pTargetCore = nullptr;
    _pTargetGroupDef = nullptr;
    _pTargetLocator = nullptr;
    _DistanceSq = 0.0f;
    _pCore = nullptr;
    _pGroupDef = nullptr;
    _lFlags = 0;
    _coreList.RemoveAll();
}

bool CProximityTrigger::Update(float fDelta) {
    _coreList.RemoveAll();
    UpdateTargetCore();
    UpdateTargetGroupDef();
    UpdateTargetLocator();
    return _coreList.GetCount() > 0;
}

bool CProximityTrigger::UpdateTargetCore() {
    CAIActor *pTarget = _pTargetCore ? _pTargetCore->_pActor : nullptr;
    if (!pTarget || pTarget->IsOut())
        return false;
    if (_pCore) {
        CAIActor *pActor = _pCore->_pActor;
        if (pActor && !pActor->IsOut() && DistanceSq2D(pTarget->GetWorldPos(), pActor->GetWorldPos()) < _DistanceSq)
            _coreList.Append(_pCore);
        return _coreList.GetCount() > 0;
    }
    const ZeroVector3 pos = pTarget->GetWorldPos();
    const ZeroList<CCore *> &cores = _pGroupDef ? _pGroupDef->_coreList : CSpawnManager::Get()._CoreList;
    for (auto *node = cores.GetFirst(); node; node = node->GetNext()) {
        CCore *pCore = node->info;
        if (!pCore || pCore->_coreState != CCore::CSTATE_ACTIVE || pCore == _pTargetCore)
            continue;
        CAIActor *pActor = pCore->_pActor;
        // Flags 1 and 2 leave out friends and enemies, if every core is looked at
        if (!_pGroupDef && ((_lFlags & (pActor->IsHostileTo(*pTarget) ? 2 : 1)) || pActor->IsOut()))
            continue;
        if (DistanceSq2D(pActor->GetWorldPos(), pos) < _DistanceSq)
            _coreList.Append(pCore);
    }
    return _coreList.GetCount() > 0;
}

bool CProximityTrigger::UpdateTargetLocator() {
    if (!_pTargetLocator)
        return false;
    const ZeroVector3 pos = _pTargetLocator->_position;
    if (_pCore && _pCore->_pActor && !_pCore->_pActor->IsOut() &&
            DistanceSq2D(pos, _pCore->_pActor->GetWorldPos()) < _DistanceSq)
        _coreList.Append(_pCore);
    for (auto *node = _pGroupDef ? _pGroupDef->_coreList.GetFirst() : nullptr; node; node = node->GetNext()) {
        CCore *pCore = node->info;
        if (pCore && pCore->_coreState == CCore::CSTATE_ACTIVE &&
                DistanceSq2D(pos, pCore->_pActor->GetWorldPos()) < _DistanceSq)
            _coreList.Append(pCore);
    }
    return _coreList.GetCount() > 0;
}

bool CProximityTrigger::UpdateTargetGroupDef() {
    if (!_pTargetGroupDef)
        return false;
    if (_pCore) {
        if (!_pCore->_pActor)
            return false;
        // The targets go into the list here, not the observer
        const ZeroVector3 pos = _pCore->_pActor->GetWorldPos();
        for (auto *node = _pTargetGroupDef->_coreList.GetFirst(); node; node = node->GetNext()) {
            CCore *pCore = node->info;
            if (pCore && pCore->_coreState == CCore::CSTATE_ACTIVE && pCore != _pCore &&
                    DistanceSq2D(pCore->_pActor->GetWorldPos(), pos) < _DistanceSq)
                _coreList.Append(pCore);
        }
    }
    if (_pGroupDef) {
        for (auto *target = _pTargetGroupDef->_coreList.GetFirst(); target; target = target->GetNext()) {
            CCore *pTargetCore = target->info;
            if (!pTargetCore || pTargetCore->_coreState != CCore::CSTATE_ACTIVE)
                continue;
            const ZeroVector3 pos = pTargetCore->_pActor->GetWorldPos();
            for (auto *node = _pGroupDef->_coreList.GetFirst(); node; node = node->GetNext()) {
                CCore *pCore = node->info;
                if (pCore && pCore->_coreState == CCore::CSTATE_ACTIVE && pCore != pTargetCore &&
                        DistanceSq2D(pCore->_pActor->GetWorldPos(), pos) < _DistanceSq)
                    _coreList.Append(pCore);
            }
        }
    }
    return _coreList.GetCount() > 0;
}

void CProximityTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        SavePtr(pStream, _pCore);
        SavePtr(pStream, _pTargetCore);
        pStream->WriteBit(_pTargetLocator != nullptr);
        if (_pTargetLocator)
            pStream->WriteCRC(_pTargetLocator->_crcName);
        SaveGroup(pStream, _pGroupDef);
        SaveGroup(pStream, _pTargetGroupDef);
        break;
    case LSP_LINK_LOAD:
        _pCore = static_cast<CCore *>(LoadPtr(pStream));
        _pTargetCore = static_cast<CCore *>(LoadPtr(pStream));
        if (pStream->ReadBit())
            _pTargetLocator = CScriptManager::Get().GetLocator(pStream->ReadCRC());
        LoadGroup(pStream, _pGroupDef);
        LoadGroup(pStream, _pTargetGroupDef);
        break;
    case LSP_SAVE:
        pStream->WriteI8(_lFlags);
        pStream->WriteF32(_DistanceSq);
        break;
    case LSP_LOAD:
        _lFlags = pStream->ReadI8();
        _DistanceSq = pStream->ReadF32();
        _bFlagged = false;
        break;
    default: break;
    }
}

uint32_t CProximityTrigger::HashState() const {
    return CExpression::HashState() ^ (_pTargetLocator ? _pTargetLocator->_crcName.GetCRC() : 0) ^ HashCore(
            _pTargetCore) ^
           HashCore(_pCore) ^ FloatBits(_DistanceSq) ^ static_cast<uint32_t>(_lFlags) ^ HashCores(_coreList);
}

CCore *CProximityTrigger::GetCore() const {
    return FirstCore(_coreList);
}

const ZeroList<CCore *> &CProximityTrigger::GetCoreList() const {
    return _coreList;
}

CProximityTrigger::CProximityTrigger()
    : CTriggerExpression(true), _pTargetCore(), _pTargetLocator(), _pTargetGroupDef(), _DistanceSq(), _pCore(),
      _pGroupDef(), _lFlags() {}

CExpression *CProximityTrigger::CreateInstance(CBitStream *pStream) {
    return new CProximityTrigger();
}

CRC CProximityTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CProximityTrigger::GetDebugName() const {
    return "CProximityTrigger";
}

}  // namespace fswth
