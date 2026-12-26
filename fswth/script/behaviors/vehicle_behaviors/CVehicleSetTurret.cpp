#include "fswth/script/behaviors/vehicle_behaviors/CVehicleSetTurret.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CVehicleSetTurret> g_CVehicleSetTurret("[CVehicleSetTurretDescriptor]");

CVehicleSetTurret::CVehicleSetTurret() {
    _fTurretRotation = 0.0f;
}

bool CVehicleSetTurret::Setup() {
    _pCore = CSpawnManager::Get().GetCore(_cUnitName);
    return _pCore != nullptr;
}

void CVehicleSetTurret::OnActivate(bool Activated) {
    // The turret itself is never turned in this build.
    CBehaviorVehicle::OnActivate(Activated);
}

void CVehicleSetTurret::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Unit", sToken))
        _cUnitName = GetCRC(buf);
    if (!str::CompareNoCase("Rotation", sToken))
        _fTurretRotation = GetFloat(buf);
    // At every line, as in the original: only a rotation in the last line comes out right.
    _fTurretRotation *= 0.017453292f;
}

CScriptAction *CVehicleSetTurret::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
