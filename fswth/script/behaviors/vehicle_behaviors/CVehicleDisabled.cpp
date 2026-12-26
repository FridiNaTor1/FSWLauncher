#include "fswth/script/behaviors/vehicle_behaviors/CVehicleDisabled.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CVehicleDisabled> g_CVehicleDisabled("[CVehicleDisabledDescriptor]");
CRC crcOnUpdateVehicleDisabled = RegisterScriptAction<CVehicleDisabled>(&CVehicleDisabled::OnUpdateVehicleDisabled,
        CRC("CVehicleDisabled::OnUpdateVehicleDisabled"));

CVehicleDisabled::CVehicleDisabled() {
    _crcVehicleName = CRC();
    _crcTriggerName = CRC();
}

void CVehicleDisabled::OnActivate(bool active) {
    _tActivate = CManualTrigger::CreateTrigger(true, true, CRC());
    CreateScriptAction(this, crcOnUpdateVehicleDisabled, CCondition(_tActivate), 0.0f);
}

bool CVehicleDisabled::OnUpdateVehicleDisabled() {
    const CAIActor *pActor = CAIManager::Get().GetActorByCRC(_crcVehicleName);
    if (!pActor || !pActor->_pCore->_pActor)
        return true;
    CAIVehicle *pAI = pActor->_pCore->_pActor->GetVehiclePtr();
    const CVehicle *pVehicle = pAI ? pAI->GetVehicle() : nullptr;
    if (pVehicle)
        CManualTrigger::SetManualTrigger(_crcTriggerName,
                pVehicle->_eVehicleState == VEHICLE_STATE_DISABLED || pVehicle->_eVehicleState == VEHICLE_STATE_DEAD, CRC());
    return true;
}

void CVehicleDisabled::ParseLine(const char *sToken, char *buf) {
    if (!str::CompareNoCase("VehicleName", sToken))
        _crcVehicleName = GetCRC(buf);
    else if (!str::CompareNoCase("ManualTrigger", sToken))
        _crcTriggerName = GetCRC(buf);
}

CScriptAction *CVehicleDisabled::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
