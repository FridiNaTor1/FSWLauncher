#include "fswth/script/behaviors/CVehicleChange.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/CVehicleScript.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CVehicleChange> g_CVehicleChange("[CVehicleChangeDescriptor]");
[[maybe_unused]] static CRC crcOnChange = RegisterScriptAction<CVehicleChange>(&CVehicleChange::OnChange,
        CRC("CVehicleChange::OnChange"));

bool CVehicleChange::Setup() {
    _pUnit = CSpawnManager::Get().GetCore(_cUnitName);
    if (const CScript *pScript = CScriptManager::Get().GetScript(_cNewScript))
        _NewScript = pScript->_ID;
    return true;
}

void CVehicleChange::OnActivate(bool Activated) {
    if (!Setup())
        return;
    _tChangeCondition = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    // The original reads through _pCore, which this behaviour never sets.
    if (Activated)
        CreateScriptAction(this, crcOnChange, CCondition(_tChangeCondition), _fChangeDelay);
    else if (_pCore && _pCore->GetVehicleScript())
        _pCore->GetVehicleScript()->SetActive(false);
}

bool CVehicleChange::OnChange() {
    const TDifficulty difficulty = CRulesManager::Get()._Difficulty;
    if (!_bEasy && difficulty == DIFFICULTY_EASY)
        return false;
    if (!_bHard && (difficulty == DIFFICULTY_HARD || difficulty == DIFFICULTY_IRON))
        return false;
    if (_bCheat && !CScriptManager::Get()._bCheatFlag)
        return false;
    CBehaviorVehicle *pNewScript = static_cast<CBehaviorVehicle *>(CScript::FindScript(_NewScript));
    CVehicleScript *pVehicle = pNewScript && _pUnit ? _pUnit->GetVehicleScript() : nullptr;
    if (!pVehicle)
        return false;
    pVehicle->KillAIActions();
    if (CBehaviorVehicle *pOld = pVehicle->GetVehicleBehavior())
        pOld->Kill();
    pNewScript->_pCore = _pUnit;
    pVehicle->SetActive(true);
    pNewScript->SetActive(true);
    return false;
}

void CVehicleChange::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Unit", sToken))
        _cUnitName = GetCRC(buf);
    else if (!str::CompareNoCase("NewScript", sToken))
        _cNewScript = GetCRC(buf);
    else if (!str::CompareNoCase("ChangeDelay", sToken))
        _fChangeDelay = GetFloat(buf);
}

CVehicleChange::CVehicleChange() {
    _fChangeDelay = 0.0f;
    // Unset in the original
    _pUnit = nullptr;
}

}  // namespace fswth
