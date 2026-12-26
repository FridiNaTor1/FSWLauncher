#include "fswth/script/behaviors/vehicle_behaviors/CVehStatic.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/actions/CAIVehiclePointFireAction.h"
#include "fswth/ai/threat/CAIThreatTracker.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/CVehicleScript.h"
#include "fswth/script/triggers/CBusyTrigger.h"
#include "fswth/script/triggers/CSeeTrigger.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CVehStatic> g_CVehStatic("[CVehStaticDescriptor]");
[[maybe_unused]] static CRC crcOnEnemyDown = RegisterScriptAction<CVehStatic>(&CVehStatic::OnEnemyDown,
        CRC("CVehStatic::OnEnemyDown"));
[[maybe_unused]] static CRC crcOnAttack = RegisterScriptAction<CVehStatic>(&CVehStatic::OnAttack,
        CRC("CVehStatic::OnAttack"));
[[maybe_unused]] static CRC crcOnFireAtNextPoint = RegisterScriptAction<CVehStatic>(&CVehStatic::OnFireAtNextPoint,
        CRC("CVehStatic::OnFireAtNextPoint"));

CVehStatic::CVehStatic() {
    _pPath = nullptr;
    _pPoint = nullptr;
    _nCurrentPoint = 0;
    _bCeaseFire = false;
    // Unset in the original
    _bUseCannon = false;
}

bool CVehStatic::Setup() {
    _pCore = CSpawnManager::Get().GetCore(_cUnitName);
    _pPath = CScriptManager::Get().GetPath(_cTarget);
    _pPoint = CScriptManager::Get().GetLocator(_cTarget);
    return true;
}

void CVehStatic::OnActivate(bool Activated) {
    CBehaviorVehicle::OnActivate(Activated);
    _pCore->_pActor->_ThreatTracker.SetThreatLock(false, nullptr);
    CCore *pTarget = _pPath || _pPoint ? nullptr : CSpawnManager::Get().GetCore(_cTarget);
    if (pTarget) {
        _pCore->_pActor->_ThreatTracker.SetThreatLock(true, pTarget);
        _tEnemySighted = CSeeTrigger::CreateTrigger(_pCore, pTarget, -1.0f, true);
        CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
        CreateScriptAction(this, crcOnAttack, _tEnemySighted && !tBusy, 0.0f);
    } else {
        CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
        CreateScriptAction(this, crcOnAttack, !tBusy, 0.0f);
    }
    _tTimer = CTimerTrigger::CreateTrigger(10.0f, false, true, false);
}

bool CVehStatic::OnAttack() {
    if (_bCeaseFire) {
        _pCore->GetVehicleScript()->KillAIActions();
        return false;
    }
    if (_pPath || _pPoint) {
        CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
        CreateScriptAction(this, crcOnFireAtNextPoint, !tBusy, 0.0f);
        return false;
    }
    ZeroVector3 vec(0.0f, 0.0f, 1.0f);
    if (_cTarget != CRC("ANY_THREAT")) {
        CEntityScript *pTarget = CEntityScript::FindEntityScriptByID(CEntityScript::FindEntityIDByCRC(_cTarget));
        _pCore->_pActor->_ThreatTracker.SetThreatLock(true, CSpawnManager::Get().GetCore(_cTarget));
        vec = pTarget->GetPosition();
    }
    _pCore->GetVehicleScript()->PointFire(vec, nullptr, 0, _bUseCannon ? WEAPON_CANNON : WEAPON_MACHINEGUN, true, nullptr, true);
    if (!_bUseCannon)
        return false;
    CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
    if (_tEnemySighted.GetExpression())
        CreateScriptAction(this, crcOnAttack, _tEnemySighted && !tBusy, 10.0f);
    else
        CreateScriptAction(this, crcOnAttack, !tBusy, 10.0f);
    return false;
}

bool CVehStatic::OnEnemyDown() {
    _pCore->_pActor->_ThreatTracker.SetThreatLock(false, nullptr);
    return false;
}

bool CVehStatic::OnFireAtNextPoint() {
    KillScriptAction(this, crcOnFireAtNextPoint, true);
    // Without a path and a point the original fires at an uninitialised place.
    ZeroVector3 vTarget(0.0f, 0.0f, 0.0f);
    if (_pPath) {
        if (++_nCurrentPoint >= _pPath->_kLocatorList.GetCount())
            _nCurrentPoint = 0;
        vTarget = _pPath->GetLocator(_nCurrentPoint)->_position;
    } else if (_pPoint) {
        vTarget = _pPoint->_position;
    }
    _pCore->GetVehicleScript()->KillAIActions();
    _pCore->GetVehicleScript()->PointFire(vTarget, nullptr, 0, _bUseCannon ? WEAPON_CANNON : WEAPON_MACHINEGUN, false, nullptr,
            true);
    if (_tTimer.GetExpression())
        _tTimer.GetExpression()->Reset();
    CreateScriptAction(this, crcOnFireAtNextPoint, CCondition(_tTimer), 0.0f);
    return false;
}

void CVehStatic::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Unit", sToken))
        _cUnitName = GetCRC(buf);
    else if (!str::CompareNoCase("Target", sToken))
        _cTarget = GetCRC(buf);
    else if (!str::CompareNoCase("CeaseFire", sToken))
        _bCeaseFire = 0 < GetInt(buf);
    else if (!str::CompareNoCase("UseCannon", sToken))
        _bUseCannon = 0 < GetInt(buf);
}

CScriptAction *CVehStatic::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
