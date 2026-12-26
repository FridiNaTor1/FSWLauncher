#include "fswth/script/behaviors/vehicle_behaviors/CVehicleStop.h"

#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/havok/CPhysicalVehicleController.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CVehicleStop> g_CVehicleStop("[CVehicleStopDescriptor]");

CVehicleStop::CVehicleStop() {}

void CVehicleStop::OnActivate(bool Activated) {
    CBehaviorVehicle::OnActivate(Activated);
    CAIVehicle *pAI = _pCore->_pActor ? _pCore->_pActor->GetVehiclePtr() : nullptr;
    CPhysicalVehicle *pPhysical = pAI->GetVehicle()->_pPhysicalVehicle;
    CPhysicalVehicleInput input;
    input._bHandbrake = true;
    pPhysical->SetInput(input);
    CPhysicalVehicleController *pController = pPhysical->_pController;
    pPhysical->_pController = nullptr;
    delete pController;
}

void CVehicleStop::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Unit", sToken))
        _cUnitName = GetCRC(buf);
}

CScriptAction *CVehicleStop::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
