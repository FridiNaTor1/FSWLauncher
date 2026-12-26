#include "fswth/script/triggers/CSeeTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CSeeTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CSeeTrigger::CreateInstance, "CSeeTrigger");

CTrigger CSeeTrigger::CreateTrigger(CCore *pObserver, unsigned int lFlags, float fDist) {
    return CTrigger(new CSeeTrigger(pObserver, lFlags, fDist));
}

CTrigger CSeeTrigger::CreateTrigger(unsigned int lFlags, CCore *pTarget, float fDist) {
    return CTrigger(new CSeeTrigger(lFlags, pTarget, fDist));
}

CTrigger CSeeTrigger::CreateTrigger(CCore *pObserver, CCore *pTarget, float fDist, bool bThreatTrackerOnly) {
    return CTrigger(new CSeeTrigger(pObserver, pTarget, fDist, bThreatTrackerOnly));
}

CTrigger CSeeTrigger::CreateTrigger(CGroupDefinition *pObserver, CCore *pTarget, float fDist, bool bThreatTrackerOnly) {
    return CTrigger(new CSeeTrigger(pObserver, pTarget, fDist, bThreatTrackerOnly));
}

CTrigger CSeeTrigger::CreateTrigger(CCore *pObserver, CGroupDefinition *pTarget, float fDist, bool bThreatTrackerOnly) {
    return CTrigger(new CSeeTrigger(pObserver, pTarget, fDist, bThreatTrackerOnly));
}

CTrigger CSeeTrigger::CreateTrigger(CGroupDefinition *pObserver, CGroupDefinition *pTarget, float fDist,
        bool bThreatTrackerOnly) {
    return CTrigger(new CSeeTrigger(pObserver, pTarget, fDist, bThreatTrackerOnly));
}

CSeeTrigger::CSeeTrigger(CCore *pObserver, unsigned int lTargetFlags, float fDist)
    : CTriggerExpression(true), _pObserver(pObserver), _pObserverGroupDef(), _lObserverFlags(), _pTarget(),
      _pTargetGroupDef(),
      _lTargetFlags(lTargetFlags), _fDist(fDist), _bThreatTrackerOnly(true), _targetList() {}

CSeeTrigger::CSeeTrigger(unsigned int lObserverFlags, CCore *pTarget, float fDist)
    : CTriggerExpression(true), _pObserver(), _pObserverGroupDef(), _lObserverFlags(lObserverFlags), _pTarget(pTarget),
      _pTargetGroupDef(),
      _lTargetFlags(), _fDist(fDist), _bThreatTrackerOnly(true), _targetList() {}

CSeeTrigger::CSeeTrigger(CCore *pObserver, CCore *pTarget, float fDist, bool bThreatTrackerOnly)
    : CTriggerExpression(true), _pObserver(pObserver), _pObserverGroupDef(), _lObserverFlags(), _pTarget(pTarget),
      _pTargetGroupDef(),
      _lTargetFlags(), _fDist(fDist), _bThreatTrackerOnly(bThreatTrackerOnly), _targetList() {}

CSeeTrigger::CSeeTrigger(CGroupDefinition *pObserverGroupDef, CCore *pTarget, float fDist, bool bThreatTrackerOnly)
    : CTriggerExpression(true), _pObserver(), _pObserverGroupDef(pObserverGroupDef), _lObserverFlags(),
      _pTarget(pTarget), _pTargetGroupDef(),
      _lTargetFlags(), _fDist(fDist), _bThreatTrackerOnly(bThreatTrackerOnly), _targetList() {}

CSeeTrigger::CSeeTrigger(CCore *pObserver, CGroupDefinition *pTargetGroupDef, float fDist, bool bThreatTrackerOnly)
    : CTriggerExpression(true), _pObserver(pObserver), _pObserverGroupDef(), _lObserverFlags(), _pTarget(),
      _pTargetGroupDef(pTargetGroupDef),
      _lTargetFlags(), _fDist(fDist), _bThreatTrackerOnly(bThreatTrackerOnly), _targetList() {}

CSeeTrigger::CSeeTrigger(CGroupDefinition *pObserverGroupDef, CGroupDefinition *pTargetGroupDef, float fDist,
        bool bThreatTrackerOnly)
    : CTriggerExpression(true), _pObserver(), _pObserverGroupDef(pObserverGroupDef), _lObserverFlags(), _pTarget(),
      _pTargetGroupDef(pTargetGroupDef), _lTargetFlags(), _fDist(fDist), _bThreatTrackerOnly(bThreatTrackerOnly),
      _targetList() {}

void CSeeTrigger::Clear() {
    _pObserver = nullptr;
    _pObserverGroupDef = nullptr;
    _pTarget = nullptr;
    _pTargetGroupDef = nullptr;
    _lObserverFlags = 0;
    _lTargetFlags = 0;
    _targetList.RemoveAll();
    _fDist = 0.0f;
    _bThreatTrackerOnly = true;
}

bool CSeeTrigger::Update(float fDelta) {
    _targetList.RemoveAll();
    if (_pObserver) {
        CAIActor *pObserver = _pObserver->_pActor;
        if (!pObserver)
            return false;
        if (_pTarget) {
            if (_pTarget->_pActor && Check(pObserver, _pTarget->_pActor))
                _targetList.Append(_pTarget);
        } else {
            for (auto *node = _pTargetGroupDef ? _pTargetGroupDef->_coreList.GetFirst() : nullptr; node;
                    node = node->GetNext()) {
                if (node->info->_pActor && Check(pObserver, node->info->_pActor))
                    _targetList.Append(node->info);
            }
        }
        return _targetList.GetCount() > 0;
    }
    if (!_pObserverGroupDef || (_pTarget && !_pTarget->_pActor))
        return false;
    for (auto *observer = _pObserverGroupDef->_coreList.GetFirst(); observer; observer = observer->GetNext()) {
        CAIActor *pObserver = observer->info->_pActor;
        if (!pObserver)
            continue;
        if (_pTarget) {
            if (Check(pObserver, _pTarget->_pActor)) {
                _targetList.Append(_pTarget);
                break;
            }
            continue;
        }
        for (auto *node = _pTargetGroupDef ? _pTargetGroupDef->_coreList.GetFirst() : nullptr; node;
                node = node->GetNext()) {
            if (node->info->_pActor && Check(pObserver, node->info->_pActor))
                _targetList.Append(node->info);
        }
    }
    return _targetList.GetCount() > 0;
}

bool CSeeTrigger::Check(CAIActor *pObserverActor, CAIActor *pTargetActor) {
    if (_bThreatTrackerOnly || pTargetActor->IsHostileTo(*pObserverActor)) {
        const CAIThreat *pThreat = pObserverActor->_ThreatTracker.FindThreatByActor(pTargetActor);
        if (!pThreat || pThreat->_bLostAndGone)
            return false;
    } else {
        ZeroVector3 sourcePos = pObserverActor->GetEyePos(true, false);
        const ZeroVector3 destPos = pTargetActor->GetTargetPos(&sourcePos);
        const float dx = sourcePos.x - destPos.x, dy = sourcePos.y - destPos.y, dz = sourcePos.z - destPos.z;
        if (pObserverActor->GetFOVDistance() < Zero_sqrt(dx * dx + dy * dy + dz * dz))
            return false;
        const CAISoldier *pSoldier = pObserverActor->GetSoldierPtr();
        const bool inVehicle = pSoldier && pSoldier->_pVehicle;
        if (!pObserverActor->PointIsForward(destPos, 0.0f, !inVehicle, false, nullptr))
            return false;
        if (CPhysicsManager::IsBlocked(sourcePos, destPos, true))
            return false;
    }
    if (_fDist == -1.0f)
        return true;
    const ZeroVector3 from = pObserverActor->GetFeetPos(), to = pTargetActor->GetFeetPos();
    const float dx = to.x - from.x, dz = to.z - from.z;
    return !(_fDist < Zero_sqrt(dx * dx + dz * dz));
}

void CSeeTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        SavePtr(pStream, _pObserver);
        SavePtr(pStream, _pTarget);
        SaveGroup(pStream, _pObserverGroupDef);
        SaveGroup(pStream, _pTargetGroupDef);
        break;
    case LSP_LINK_LOAD:
        _pObserver = static_cast<CCore *>(LoadPtr(pStream));
        _pTarget = static_cast<CCore *>(LoadPtr(pStream));
        LoadGroup(pStream, _pObserverGroupDef);
        LoadGroup(pStream, _pTargetGroupDef);
        break;
    case LSP_SAVE:
        pStream->WriteI8(_lObserverFlags);
        pStream->WriteI8(_lTargetFlags);
        pStream->WriteBit(_bThreatTrackerOnly);
        pStream->WriteF32(_fDist);
        break;
    case LSP_LOAD:
        _lObserverFlags = pStream->ReadI8();
        _lTargetFlags = pStream->ReadI8();
        _bThreatTrackerOnly = pStream->ReadBit();
        _fDist = pStream->ReadF32();
        break;
    default: break;
    }
}

uint32_t CSeeTrigger::HashState() const {
    // The original takes in observer and target twice, so they cancel out
    return CExpression::HashState() ^ _lObserverFlags ^ _lTargetFlags ^ HashCores(_targetList);
}

CCore *CSeeTrigger::GetCore() const {
    return FirstCore(_targetList);
}

CSeeTrigger::CSeeTrigger()
    : CTriggerExpression(true), _pObserver(), _pObserverGroupDef(), _lObserverFlags(), _pTarget(),
      _pTargetGroupDef(), _lTargetFlags(), _fDist(),
      _bThreatTrackerOnly(true), _targetList() {}

CExpression *CSeeTrigger::CreateInstance(CBitStream *pStream) {
    return new CSeeTrigger();
}

CRC CSeeTrigger::GetTypeID() const {
    return _crcTrigger;
}

const ZeroList<CCore *> &CSeeTrigger::GetCoreList() const {
    return _targetList;
}

const char *CSeeTrigger::GetDebugName() const {
    return "CSeeTrigger";
}

}  // namespace fswth
