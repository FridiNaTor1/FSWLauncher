#include "fswth/script/behaviors/CActivateSpawnEncounter.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CActivateSpawnEncounter> g_CActivateSpawnEncounter("[CActivateSpawnEncounterDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CActivateSpawnEncounter>(&CActivateSpawnEncounter::OnStart, CRC("CActivateSpawnEncounter::OnStart"));

CActivateSpawnEncounter::CActivateSpawnEncounter() {}

bool CActivateSpawnEncounter::Setup() {
    return true;
}

void CActivateSpawnEncounter::PostParse() {
    if (_ActivateOnStartup && !_bUseTrigger)
        CSpawnManager::Get()._preactivateList.Append(_crcEncounterName);
}

void CActivateSpawnEncounter::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CActivateSpawnEncounter::OnStart() {
    CSpawnManager::Get().ActivateEncounter(_crcEncounterName);
    return false;
}

void CActivateSpawnEncounter::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Encounter", sToken))
        _crcEncounterName = GetCRC(buf);
}

CScriptAction *CActivateSpawnEncounter::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CActivateSpawnEncounter::GetDebugName() const {
    return "CActivateSpawnEncounter";
}

}  // namespace fswth
