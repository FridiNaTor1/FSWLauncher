#include "fswth/script/behaviors/vehicle_behaviors/CVehicleMoveToPoint.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAIVehiclePathAction.h"
#include "fswth/ai/actions/CAIVehiclePointFireAction.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/CVehicleScript.h"
#include "fswth/script/triggers/CActionTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CVehicleMoveToPoint> g_CVehicleMoveToPoint("[CVehicleMoveToPointDescriptor]");
[[maybe_unused]] static CRC crcOnFinish = RegisterScriptAction<CVehicleMoveToPoint>(&CVehicleMoveToPoint::OnFinish,
        CRC("CVehicleMoveToPoint::OnFinish"));

CVehicleMoveToPoint::CVehicleMoveToPoint() {
    _cManualTrigger = CRC();
}

bool CVehicleMoveToPoint::Setup() {
    _pCore = CSpawnManager::Get().GetCore(_cUnitName);
    return true;
}

void CVehicleMoveToPoint::OnActivate(bool bActivated) {
    CBehaviorVehicle::OnActivate(bActivated);
    CAIVehicle *pVehicle = _pCore->_pActor ? _pCore->_pActor->GetVehiclePtr() : nullptr;
    if (!pVehicle)
        return;
    pVehicle->KillActions(true, pVehicle->GetVehicleFireActionPtr(), true, false, AER_ABORTED);
    CVehicleScript *pScript = _pCore->GetVehicleScript();
    pScript->_pBehavior = nullptr;
    pScript->SetController(CEntityScript::CONTROLLER_COMPUTER);
    pScript->KillAutoFire(true);
    TAIActionQueueType eQueue = AQT_DEFAULT;
    CAIAction *pPath = pVehicle->GetVehiclePathActionPtr();
    if (pPath && !pPath->_bFinished)
        eQueue = pVehicle->FindAction(pPath);
    CAIVehiclePathActionSetup setup(pVehicle, _vDest);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAIVehiclePathAction *>(nullptr), &setup);
    pVehicle->QueueAction(actionH, eQueue, nullptr, false);
    CTrigger tMoving = CActionTrigger::CreateTrigger(actionH);
    CreateScriptAction(this, crcOnFinish, CCondition(tMoving), 0.0f);
}

bool CVehicleMoveToPoint::OnFinish() {
    CManualTrigger::SetManualTrigger(_cManualTrigger, true, CRC());
    return false;
}

void CVehicleMoveToPoint::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Unit", sToken))
        _cUnitName = GetCRC(buf);
    if (!str::CompareNoCase("Destination", sToken))
        if (const auto *pLocator = CScriptManager::Get().GetLocator(GetCRC(buf)))  // the original doesn't ask
            _vDest = pLocator->_position;
    if (!str::CompareNoCase("Manual", sToken))
        _cManualTrigger = GetCRC(buf);
}

CScriptAction *CVehicleMoveToPoint::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
