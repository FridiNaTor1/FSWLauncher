#include "fswth/script/behaviors/vehicle_behaviors/CVehBMP.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/actions/CAIVehiclePointFireAction.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/ai/threat/CAIThreatTracker.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/CVehicleScript.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/script/triggers/CBusyTrigger.h"
#include "fswth/script/triggers/CExplosionTrigger.h"
#include "fswth/script/triggers/CThreatTrigger.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

namespace {

CVehicle *VehicleOf(CCore *pCore) {
    CAIVehicle *pAI = pCore->_pActor ? pCore->_pActor->GetVehiclePtr() : nullptr;
    return pAI ? pAI->GetVehicle() : nullptr;
}

void Restart(CTrigger &trigger) {
    if (trigger.GetExpression())
        trigger.GetExpression()->Reset();
}

}  // namespace

[[maybe_unused]] static CBehaviorFactoryT<CVehBMP> g_CVehBMP("[CVehicleBMPDescriptor]");
[[maybe_unused]] static CRC crcOnRotateTurret = RegisterScriptAction<CVehBMP>(&CVehBMP::OnRotateTurret,
        CRC("CVehBMP::OnRotateTurret"));
[[maybe_unused]] static CRC crcOnAttackTriggerChange = RegisterScriptAction<CVehBMP>(&CVehBMP::OnAttackTriggerChange, CRC("CVehBMP::OnAttackTriggerChange"));
[[maybe_unused]] static CRC crcOnExplosion = RegisterScriptAction<CVehBMP>(&CVehBMP::OnExplosion,
        CRC("CVehBMP::OnExplosion"));
[[maybe_unused]] static CRC crcOnRecover = RegisterScriptAction<CVehBMP>(&CVehBMP::OnRecover,
        CRC("CVehBMP::OnRecover"));
[[maybe_unused]] static CRC crcOnSeeSoldiers = RegisterScriptAction<CVehBMP>(&CVehBMP::OnSeeSoldiers,
        CRC("CVehBMP::OnSeeSoldiers"));
[[maybe_unused]] static CRC crcOnSoldiersStopped = RegisterScriptAction<CVehBMP>(&CVehBMP::OnSoldiersStopped,
        CRC("CVehBMP::OnSoldiersStopped"));
[[maybe_unused]] static CRC crcOnAimed = RegisterScriptAction<CVehBMP>(&CVehBMP::OnAimed, CRC("CVehBMP::OnAimed"));
[[maybe_unused]] static CRC crcOnFire = RegisterScriptAction<CVehBMP>(&CVehBMP::OnFire, CRC("CVehBMP::OnFire"));
[[maybe_unused]] static CRC crcOnDontSeeSoldiers = RegisterScriptAction<CVehBMP>(&CVehBMP::OnDontSeeSoldiers,
        CRC("CVehBMP::OnDontSeeSoldiers"));

CVehBMP::CVehBMP() {
    _fFOVDot = -1.0f;
    _pLastExpression = nullptr;
    _fDownTime = 5.0f;
    // Unset in the original
    _pFocus = nullptr;
}

bool CVehBMP::Setup() {
    _pCore = CSpawnManager::Get().GetCore(_cUnitName);
    _pCore->GetVehicleScript()->SetFOVDot(-1.0f);
    return true;
}

void CVehBMP::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBehaviorVehicle::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE) {
        pStream->WriteBits(static_cast<uint8_t>(_trigList.GetCount()), 8);
        for (auto *pNode = _trigList.GetFirst(); pNode; pNode = pNode->next)
            CLoadSave::SavePtr(pStream, pNode->info);
    } else if (pass == LSP_LINK_LOAD) {
        for (uint32_t n = pStream->ReadBits(8); n; --n)
            _trigList.Append(static_cast<CExpression *>(CLoadSave::LoadPtr(pStream)));
    }
}

void CVehBMP::OnActivate(bool Activated) {
    CBehaviorVehicle::OnActivate(Activated);
    ResetMe();
    CTrigger tThreat = CThreatTrigger::CreateTrigger(_pCore);
    CreateScriptAction(this, crcOnSeeSoldiers, CCondition(tThreat), 0.0f);
    _tRotateTimer = CTimerTrigger::CreateTrigger(6.0f, false, true, false);
    CreateScriptAction(this, crcOnRotateTurret, CCondition(_tRotateTimer), 0.0f);
    _tExplosion = CExplosionTrigger::CreateTrigger(_pCore, 3.0f, CExplosion::NUM_TYPES, static_cast<CCore *>(nullptr));
    CreateScriptAction(this, crcOnExplosion, CCondition(_tExplosion), 0.0f);
    _tRecoverTime = CTimerTrigger::CreateTrigger(_fDownTime, false, true, false);
}

bool CVehBMP::OnRotateTurret() {
    Restart(_tRotateTimer);
    for (auto *pNode = _trigList.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info->Evaluate())
            return true;
    }
    ZeroVector3 dir(0.0f, 0.0f, 0.0f);
    dir.x = GetRandomFloat(-1.0f, 1.0f);
    dir.z = GetRandomFloat(-1.0f, 1.0f);
    VehicleOf(_pCore)->Aim(dir);
    return true;
}

void CVehBMP::ResetMe() {
    Restart(_tRecoverTime);
    Restart(_tRotateTimer);
    KillScriptAction(this, crcOnAttackTriggerChange, true);
}

bool CVehBMP::OnAttackTriggerChange() {
    const CExpression *pChanged = CScriptManager::Get()._pLastExpression;
    ResetMe();
    // Nothing fills the list in this build: the gun only goes quiet.
    bool bAttack = false;
    for (auto *pNode = _trigList.GetFirst(); pNode; pNode = pNode->next) {
        CTrigger trigger(pNode->info);
        if (trigger.GetExpression() && trigger.GetExpression()->Evaluate()) {
            CreateScriptAction(this, crcOnAttackTriggerChange, !trigger, 0.0f);
            bAttack = true;
        } else {
            CreateScriptAction(this, crcOnAttackTriggerChange, CCondition(trigger), 0.0f);
        }
    }
    if (!bAttack) {
        _pCore->GetVehicleScript()->KillAIActions();
        return false;
    }
    for (auto *pNode = _trigList.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info == pChanged)
            _pLastExpression = CScriptManager::Get()._pLastExpression;
    }
    CExpression *pTarget = _pLastExpression;
    if (!pTarget)
        return false;
    if (!pTarget->Evaluate()) {
        for (auto *pNode = _trigList.GetFirst(); pNode; pNode = pNode->next) {
            if (pNode->info && pNode->info->Evaluate())
                pTarget = pNode->info;
        }
    }
    const auto *pBox = static_cast<const CBoxTriggerParser *>(static_cast<CBoxTrigger *>(pTarget)->_pScriptData);
    ZeroVector3 vTarget = pBox->_Matrix.posit___ + ZeroVector3(0.0f, 0.5f, 0.0f);
    _pCore->GetVehicleScript()->PointFire(vTarget, &_fFOVDot, 0, WEAPON_MACHINEGUN, true, nullptr, true);
    return false;
}

void CVehBMP::SetSeeSoldiers() {
    CTrigger tThreat = CThreatTrigger::CreateTrigger(_pCore);
    CreateScriptAction(this, crcOnSeeSoldiers, CCondition(tThreat), 0.0f);
}

void CVehBMP::SetDontSeeSoldiers() {
    CTrigger tThreat = CThreatTrigger::CreateTrigger(_pCore);
    CreateScriptAction(this, crcOnDontSeeSoldiers, !tThreat, 0.0f);
}

bool CVehBMP::OnSeeSoldiers() {
    KillScriptAction(this, crcOnSeeSoldiers, true);
    KillScriptAction(this, crcOnRotateTurret, true);
    SetDontSeeSoldiers();
    const CAIThreat *pThreat = _pCore->_pActor->_ThreatTracker.ChooseThreat();
    if (!pThreat)
        return false;
    _pFocus = pThreat->_pActor->_pActor->_pCore;
    if (!_pFocus)
        return false;
    _vTarget = pThreat->_LastKnownPos - _pCore->GetVehicleScript()->GetPosition();
    VehicleOf(_pCore)->Aim(_vTarget);
    CTrigger tBusy = CBusyTrigger::CreateTrigger(_pFocus, true);
    CreateScriptAction(this, crcOnSoldiersStopped, !tBusy, 0.0f);
    return false;
}

bool CVehBMP::OnSoldiersStopped() {
    const CAIThreat *pThreat =
            _pFocus ? _pCore->_pActor->_ThreatTracker.FindThreatByActor(_pFocus->_pActor) : nullptr;
    if (pThreat) {
        _vTarget = pThreat->_LastKnownPos - _pCore->GetVehicleScript()->GetPosition();
        VehicleOf(_pCore)->Aim(_vTarget);
        if (!pThreat->_bLostAndGone) {
            CTrigger tTimer = CTimerTrigger::CreateTrigger(0.5f, false, true, false);
            CreateScriptAction(this, crcOnAimed, CCondition(tTimer), 0.0f);
            return false;
        }
    }
    SetSeeSoldiers();
    return false;
}

bool CVehBMP::OnAimed() {
    const CVehicle *pVehicle = VehicleOf(_pCore);
    if (pVehicle->_pTurret && !pVehicle->_bLockedFront &&
            (pVehicle->_CurTurretHorizAngle != pVehicle->_ReqTurretHorizAngle ||
                    pVehicle->_CurTurretVertAngle != pVehicle->_ReqTurretVertAngle))
        return true;
    CTrigger tTimer = CTimerTrigger::CreateTrigger(4.0f, false, true, false);
    CreateScriptAction(this, crcOnFire, CCondition(tTimer), 0.0f);
    return false;
}

bool CVehBMP::OnFire() {
    // Fired at the aiming direction, taken as a place.
    VehicleOf(_pCore)->Fire(WEAPON_CANNON, _vTarget, nullptr);
    SetSeeSoldiers();
    return false;
}

bool CVehBMP::OnDontSeeSoldiers() {
    SetSeeSoldiers();
    Restart(_tRotateTimer);
    CreateScriptAction(this, crcOnRotateTurret, CCondition(_tRotateTimer), 0.0f);
    return false;
}

bool CVehBMP::OnExplosion() {
    KillAllScriptActions(this);
    _pCore->GetVehicleScript()->KillAIActions();
    Restart(_tRecoverTime);
    CreateScriptAction(this, crcOnRecover, CCondition(_tRecoverTime), 0.0f);
    return false;
}

bool CVehBMP::OnRecover() {
    SetSeeSoldiers();
    Restart(_tRotateTimer);
    CreateScriptAction(this, crcOnRotateTurret, CCondition(_tRotateTimer), 0.0f);
    CreateScriptAction(this, crcOnExplosion, CCondition(_tExplosion), 0.0f);
    return false;
}

void CVehBMP::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Unit", sToken))
        _cUnitName = GetCRC(buf);
    else if (!str::CompareNoCase("DownTime", sToken))
        _fDownTime = GetFloat(buf);
    else if (!str::CompareNoCase("FOVDot", sToken))
        _fFOVDot = GetFloat(buf);
}

CScriptAction *CVehBMP::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
