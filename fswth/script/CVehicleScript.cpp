#include "fswth/script/CVehicleScript.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAITeamFireAction.h"
#include "fswth/ai/actions/CAIVehiclePathAction.h"
#include "fswth/ai/actions/CAIVehiclePointFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CBehaviorVehicle.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CBusyTrigger.h"
#include "fswth/script/triggers/CThreatTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CObjectFactoryT<CScript,CScriptDescriptor,CVehicleScript> g_CVehicleScript("CVehicleScript");
[[maybe_unused]] static CRC crcOnAutoFire = RegisterScriptAction<CVehicleScript>(&CVehicleScript::OnAutoFire,
        CRC("CVehicleScript::OnAutoFire"));
[[maybe_unused]] static CRC crcOnResetAutoFire = RegisterScriptAction<CVehicleScript>(&CVehicleScript::OnResetAutoFire, CRC("CVehicleScript::OnResetAutoFire"));
[[maybe_unused]] static CRC crcOnKillAutoFire = RegisterScriptAction<CVehicleScript>(&CVehicleScript::OnKillAutoFire, CRC("CVehicleScript::OnKillAutoFire"));

CVehicleScript::CVehicleScript() {
    _AutoFireAH._ResourceIndex = -1;
    _pBehavior = nullptr;
    _bAutoFireEnabled = false;
    _fIdleTime = 0.0f;
}

void CVehicleScript::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (!pStream)
        return;
    CEntityScript::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pBehavior);
        break;
    case LSP_LINK_LOAD:
        _pBehavior = static_cast<CBehaviorVehicle *>(CLoadSave::LoadPtr(pStream));
        break;
    case LSP_SAVE:
        pStream->WriteF32(_fIdleTime);
        _AutoFireAH.LoadSave(pStream, pass);
        pStream->WriteBit(_bAutoFireEnabled);
        break;
    case LSP_LOAD:
        _fIdleTime = pStream->ReadF32();
        _AutoFireAH.LoadSave(pStream, pass);
        _bAutoFireEnabled = pStream->ReadBit();
        break;
    default:
        break;
    }
}

void CVehicleScript::SetActive(bool Activate) {
    if (IsActive() == Activate)
        return;
    GetVehicle().GetVehicle()->SetHidden(!Activate);
    CScript::SetActive(Activate);
    _tBusy = CBusyTrigger::CreateTrigger(GetCore(), true);
    _tThreat = CThreatTrigger::CreateTrigger(GetCore());
    if (GetVehicle().GetVehicle()->_pWeapons[WEAPON_MACHINEGUN]) {
        _bAutoFireEnabled = true;
        CreateAutoFireActions();
    }
}

void CVehicleScript::InitInstance(const CScriptDescriptor *pDesc) {
    CEntityScript::InitInstance(pDesc);
    RemoveBehavior();
}

void CVehicleScript::SetFOVDot(float d) {
    _pActor->_CurFOVDot = d;
}

void CVehicleScript::SetPosition(ZeroVector3 Position) {
    GetVehicle().GetVehicle()->SetCurrPosition(Position);
}

void CVehicleScript::KillAIActions() {
    _pActor->KillActions(true, nullptr, true, false, AER_ABORTED);
}

bool CVehicleScript::OnKillAutoFire() {
    if (CAIResourceManager::Get().GetActionPtrFromHandle(_AutoFireAH))
        KillAutoFire(false);
    return true;
}

// What SetActive and UnpauseAI have in common
void CVehicleScript::CreateAutoFireActions() {
    CreateScriptAction(this, crcOnAutoFire, !_tBusy && _tThreat, 0.0f);
    CreateScriptAction(this, crcOnResetAutoFire, _tBusy || !_tThreat, 0.0f);
    CreateScriptAction(this, crcOnKillAutoFire, !_tThreat, 0.0f);
}

void CVehicleScript::KillAutoFire(bool bAimFront) {
    if (CAIAction *const pAction = CAIResourceManager::Get().GetActionPtrFromHandle(_AutoFireAH))
        pAction->End(AER_COMPLETED);
    OnResetAutoFire();
    if (bAimFront)
        GetVehicle().GetVehicle()->AimFront();
}

void CVehicleScript::SetActive(EntityID Who, bool Activate) {
    if (CEntityScript *const pScript = CEntityScript::FindEntityScriptByID(Who))
        pScript->SetActive(Activate);
}

ZeroVector3 CVehicleScript::GetPosition() {
    const ZeroVector4 &pos = GetVehicle()._pVehicle->_WorldMtx.posit___;
    return ZeroVector3(pos.x, pos.y, pos.z);
}

bool CVehicleScript::OnAutoFire() {
    if (!GetVehicle().GetVehicle()->_pTurret)
        return false;
    if (_bAutoFireEnabled && _eController != CONTROLLER_SCRIPT &&
            ZeroTime::GetSimTime().GetTime() - _fIdleTime > 5.0f) {
        ZeroVector3 v(0.0f, 0.0f, 1.0f);
        PointFire(v, nullptr, 0, WEAPON_MACHINEGUN, true, &_AutoFireAH, false);
    }
    return true;
}

bool CVehicleScript::OnResetAutoFire() {
    if (!GetVehicle().GetVehicle()->_pTurret)
        return false;
    if (_bAutoFireEnabled)
        _fIdleTime = ZeroTime::GetSimTime().GetTime();
    return true;
}

void CVehicleScript::PauseAI() {
    KillAllScriptActions(this);
}

void CVehicleScript::UnpauseAI() {
    KillAllScriptActions(this);
    OnResetAutoFire();
    CreateAutoFireActions();
}

bool CVehicleScript::PointFire(ZeroVector3 &Target, float *fDot, int nShots, EVehicleWeapons WEAPON_TYPE,
        bool bUseThreatTracker, CAIActionHandle *pHandle, bool bInitialAim) {
    if (_pActor->IsOut())
        return true;
    CAIVehicle &vehicle = GetVehicle();
    vehicle.KillActions(true, vehicle.GetVehiclePathActionPtr(), true, false, AER_ABORTED);
    ZeroVector3 vPos = Normalize(Target - vehicle.GetEyePos(false, false));
    vPos = CAITeamFireAction::GenerateTargetPointFromRay(vehicle.GetEyePos(false, false), vPos, nullptr, true, false, 100.0f);
    if (WEAPON_TYPE == WEAPON_CANNON) {
        if (vehicle.GetVehicle()->_pWeapons[WEAPON_CANNON]->_Type == WEAPON_BRADLEY_CANNON)
            nShots = 5;
        else if (vehicle.GetVehicle()->_pWeapons[WEAPON_CANNON]->_Type == WEAPON_BMP_CANNON)
            nShots = 1;
    } else if (WEAPON_TYPE == WEAPON_SMOKE) {
        nShots = vehicle.GetVehicle()->_pWeapons[WEAPON_SMOKE]->_pParams->ShotsPerVolley;
    }
    CAIActionHandle actionH;
    if (!pHandle)
        pHandle = &actionH;
    CAIVehiclePointFireActionSetup setup(&vehicle, vPos, WEAPON_TYPE, nShots, 1e36f, 0.3f, 0.0f, 0.0f, fDot,
            bUseThreatTracker, bInitialAim);
    *pHandle = CAIResourceManager::Get().AllocAction(static_cast<CAIVehiclePointFireAction *>(nullptr), &setup);
    vehicle.QueueAction(*pHandle, AQT_DEFAULT, nullptr, false);
    return true;
}

void CVehicleScript::Kill() {
    KillAIActions();
    GetVehicle().Kill();
}

CBehaviorVehicle *CVehicleScript::GetVehicleBehavior() {
    return _pBehavior;
}

void CVehicleScript::SetBehavior(CBehaviorVehicle *pBeh) {
    if (!pBeh) {
        RemoveBehavior();
        return;
    }
    _pBehavior = pBeh;
    SetController(CONTROLLER_SCRIPT);
}

void CVehicleScript::RemoveBehavior() {
    _pBehavior = nullptr;
    SetController(CONTROLLER_COMPUTER);
}

CScriptAction *CVehicleScript::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

EntityID CVehicleScript::GetMe() {
    return _ID;  // inlined
}

CAIVehicle &CVehicleScript::GetVehicle() {
    return *static_cast<CAIVehicle *>(_pActor);  // inlined
}

ZeroVector3 CVehicleScript::GetFacing() {
    return ZeroVector3();
}

CVehicleScript *CVehicleScript::FindVehicleScriptByID(EntityID ID) {
    return static_cast<CVehicleScript *>(FindEntityScriptByID(ID));  // inlined
}

CVehicleScript *CVehicleScript::FindVehicleScriptByCRC(CRC NameCRC) {
    return FindVehicleScriptByID(FindEntityIDByCRC(NameCRC));  // inlined
}

EntityID CVehicleScript::FindEntityIDByActor(const CAIActor *pActor) {
    return CEntityScript::FindEntityIDByActor(pActor);  // inlined
}

EntityID CVehicleScript::FindEntityIDByRole(CAISoldier::TRole, CRC) {
    UNPORTED_RETURN("CVehicleScript::FindEntityIDByRole", EntityID);  // inlined
}

void CVehicleScript::EnableAutoFire(bool value) {
    _bAutoFireEnabled = value;  // inlined
}

void CVehicleScript::InitData() {
    _pBehavior = nullptr;  // inlined
    _bAutoFireEnabled = false;
    _fIdleTime = 0.0f;
}

const char *CVehicleScript::GetDebugName() const {
    return "CVehicleScript";
}

EntityID CVehicleScript::FindEntityIDByCRC(CRC NameCRC) {
    return CEntityScript::FindEntityIDByCRC(NameCRC);
}

}  // namespace fswth
