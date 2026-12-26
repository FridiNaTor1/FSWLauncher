#include "fswth/script/behaviors/opfor_behaviors/moving/CVehicleGunner.h"

#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/threat/CAIThreatTracker.h"
#include "fswth/cinematics/eventcinematics/CVehicleEnterExitCinematic.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/havok/CPhysicalVehicleData.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/CVehicleScript.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

static CVehicle *FindVehicle(CRC cVehicle) {
    CEntityScript *pScript = CEntityScript::FindEntityScriptByID(CVehicleScript::FindEntityIDByCRC(cVehicle));
    return static_cast<CAIVehicle *>(pScript->_pActor)->GetVehicle();
}

[[maybe_unused]] static CBehaviorFactoryT<CVehicleGunner> g_CVehicleGunner("[CVehicleGunnerDescriptor]");
[[maybe_unused]] static CRC crcOnFire = RegisterScriptAction<CVehicleGunner>(&CVehicleGunner::OnFire,
        CRC("CVehicleGunner::OnFire"));
[[maybe_unused]] static CRC crcOnBail = RegisterScriptAction<CVehicleGunner>(&CVehicleGunner::OnBail,
        CRC("CVehicleGunner::OnBail"));
[[maybe_unused]] static CRC crcOnGottenOut = RegisterScriptAction<CVehicleGunner>(&CVehicleGunner::OnGottenOut,
        CRC("CVehicleGunner::OnGottenOut"));
[[maybe_unused]] static CRC crcOnManGun = RegisterScriptAction<CVehicleGunner>(&CVehicleGunner::OnManGun,
        CRC("CVehicleGunner::OnManGun"));

bool CVehicleGunner::Setup() {
    COpforBehavior::Setup();
    if (CAISoldier *pSoldier = _pCore->GetAISoldier())
        pSoldier->_bAfraidOfVehicles = false;
    return true;
}

void CVehicleGunner::OnActivate(bool bActivated) {
    COpforBehavior::OnActivate(bActivated);
    if (_pCore)
        OnEnter();
}

bool CVehicleGunner::OnEnter() {
    CAISoldier *pSoldier = _pCore->GetAISoldier();
    if (!pSoldier || pSoldier->IsOut())
        return false;
    if (_bEnterInstant) {
        OnManGun();
        return false;
    }
    const CRC cDone = CRC(CalcLowerCRC("DoneTrigger", id.crc));
    CTrigger tDone = CManualTrigger::CreateTrigger(false, true, cDone);
    CVehicleEnterExitCinematic::CreateAndPlay(pSoldier, _cVehicle, GetEnterLocator(), MOVE_RUN, cDone, CRC(), false);
    CreateScriptAction(this, crcOnManGun, CCondition(tDone), 0.0f);
    return false;
}

void CVehicleGunner::GetExitInfo(ZeroObject **pObj, char **sAnim, TIdlePosture *endIdle) {
    CVehicle *pVehicle = FindVehicle(_cVehicle);
    const CRC cType = pVehicle->_pPhysicalVehicle->_pData->_crcType;
    if (cType == CRC("humvee")) {
        *pObj = static_cast<ZeroObject *>(pVehicle->Find(CRC("LB_exit")));
        *sAnim = const_cast<char *>("sld1_humGun_get_out_LB");
        *endIdle = IDLE_STD;
    } else if (cType == CRC("technical")) {
        *pObj = static_cast<ZeroObject *>(pVehicle->Find(CRC("ground_gunner_locator")));
        *sAnim = const_cast<char *>("sld1_gnr_jump_toStdSight");
        *endIdle = IDLE_STD;
    }
}

CRC CVehicleGunner::GetEnterLocator() {
    const CRC cType = FindVehicle(_cVehicle)->_pPhysicalVehicle->_pData->_crcType;
    if (cType == CRC("humvee"))
        return CRC("LB_ENTER_GUN");
    // The third type's name is not known.
    if (cType == CRC("technical") || cType == CRC("technical_jeep") || cType.crc == 0x38006ede)
        return CRC("LOCATOR_GETIN_GUNNER");
    return CRC();
}

CRC CVehicleGunner::GetExitLocator() {
    const CRC cType = FindVehicle(_cVehicle)->_pPhysicalVehicle->_pData->_crcType;
    if (cType == CRC("humvee"))
        return CRC("LB_EXIT_GUN");
    if (cType == CRC("technical") || cType == CRC("technical_jeep") || cType.crc == 0x38006ede)
        return CRC("ground_gunner_locator");
    return CRC();
}

bool CVehicleGunner::OnManGun() {
    CSoldier *pGunner = _pCore->GetAISoldier()->_pSoldier->GetSoldier();
    CVehicle *pVehicle = FindVehicle(_cVehicle);
    if (_bEnterInstant) {
        pVehicle->AddPassenger(_pCore);
        pGunner->_crcProp = _cVehicle;
        pGunner->MountGun(true);
    }
    if (_pTargetCore && _pTargetCore->_pActor)
        _pCore->_pActor->_ThreatTracker.SetThreatLock(true, _pTargetCore);
    OnFire();
    _tBail = CScriptManager::Get().CreateTrigger(_cBailTrigger);
    CreateScriptAction(this, crcOnBail, CCondition(_tBail), 0.0f);
    return false;
}

bool CVehicleGunner::OnFire() {
    if (CAISoldier *pSoldier = _pCore->GetAISoldier())
        pSoldier->_bScanPermission = true;
    const CVehicle *pVehicle = FindVehicle(_cVehicle);
    const ZeroVector3 vTarget = pVehicle->_pAIVehicle->GetEyePos(false, false) + pVehicle->_WorldMtx.front___ * 3.0f;
    float fDot = 0.9f;
    _pCore->GetHumanScript()->PointFire(vTarget, false, false, 0.0f, &fDot, -1, false, false);
    return false;
}

bool CVehicleGunner::OnBail() {
    if (!_pCore->_pActor || _pCore->_pActor->IsOut())
        return false;
    CAISoldier *pSoldier = _pCore->GetAISoldier();
    if (pSoldier)
        pSoldier->_bScanPermission = false;
    CVehicleEnterExitCinematic::CreateAndPlay(pSoldier, _cVehicle, GetExitLocator(), MOVE_RUN, _cGottenOutTrigger, CRC(),
            false);
    return false;
}

bool CVehicleGunner::OnGottenOut() {
    CManualTrigger::SetManualTrigger(_cGottenOutTrigger, true, CRC());
    return false;
}

void CVehicleGunner::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pStream)
        CNPCBehavior::LoadSave(pStream, pass);
}

void CVehicleGunner::ParseLine(const char *sToken, char *buf) {
    CNPCBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Target", sToken))
        _cTargetName = GetCRC(buf);
    else if (!str::CompareNoCase("Vehicle", sToken))
        _cVehicle = GetCRC(buf);
    else if (!str::CompareNoCase("EnterInstant", sToken))
        _bEnterInstant = GetInt(buf) == 1;
    else if (!str::CompareNoCase("ExitTrigger", sToken))
        _cBailTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("GottenOutTrigger", sToken))
        _cGottenOutTrigger = GetCRC(buf);
}

bool CVehicleGunner::OnDetectGrenade() {
    return false;
}

CScriptAction *CVehicleGunner::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CVehicleGunner::GetDebugName() const {
    return "CVehicleGunner";
}

}  // namespace fswth
