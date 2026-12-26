#include "fswth/script/behaviors/vehicle_behaviors/CVehicleDisableAutofire.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CVehicleScript.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CVehicleDisableAutofire> g_CVehicleDisableAutofire("[CVehicleDisableAutofireDescriptor]");

CVehicleDisableAutofire::CVehicleDisableAutofire() {
    // Unset in the original
    _bDisable = false;
}

bool CVehicleDisableAutofire::Setup() {
    _pCore = CSpawnManager::Get().GetCore(_cUnitName);
    return _pCore != nullptr;
}

void CVehicleDisableAutofire::OnActivate(bool Activated) {
    Setup();
    _pCore->GetVehicleScript()->EnableAutoFire(!_bDisable);
}

void CVehicleDisableAutofire::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Unit", sToken))
        _cUnitName = GetCRC(buf);
    else if (!str::CompareNoCase("Disable", sToken))
        _bDisable = GetInt(buf) == 1;
}

CScriptAction *CVehicleDisableAutofire::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
