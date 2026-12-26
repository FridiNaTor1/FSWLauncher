#include "fswth/script/behaviors/ai_behaviors/CActivateGroupAIVehicle.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CVehicleScript.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CActivateGroupAIVehicle> g_CActivateGroupAIVehicle("[CActivateGroupAIVehicleDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CActivateGroupAIVehicle>(&CActivateGroupAIVehicle::OnStart, CRC("CActivateGroupAIVehicle::OnStart"));

CActivateGroupAIVehicle::CActivateGroupAIVehicle() {
    // Unset in the original
    _bActivated = false;
}

bool CActivateGroupAIVehicle::Setup() {
    _pCore = CSpawnManager::Get().GetCore(_cUnitName);
    return _pCore != nullptr;
}

void CActivateGroupAIVehicle::OnActivate(bool bActivated) {
    CBehaviorVehicle::OnActivate(bActivated);
    OnStart();
}

bool CActivateGroupAIVehicle::OnStart() {
    if (CVehicleScript *pScript = _pCore->GetVehicleScript()) {
        pScript->_pBehavior = nullptr;
        pScript->SetController(CEntityScript::CONTROLLER_COMPUTER);
    }
    return false;
}

void CActivateGroupAIVehicle::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Unit", sToken))
        _cUnitName = GetCRC(buf);
    else if (!str::CompareNoCase("UseTrigger", sToken))
        _bUseTrigger = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Trigger", sToken))
        ParseTriggerItem(buf, _lTriggerList, _lBooleanList);
}

CScriptAction *CActivateGroupAIVehicle::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CActivateGroupAIVehicle::GetDebugName() const {
    return "CActivateGroupAIVehicle";
}

}  // namespace fswth
