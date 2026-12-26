#include "fswth/script/behaviors/CDeactivateSpawnEncounter.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CDeactivateSpawnEncounter> g_CDeactivateSpawnEncounter("[CDeactivateSpawnEncounterDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CDeactivateSpawnEncounter>(&CDeactivateSpawnEncounter::OnStart, CRC("CDeactivateSpawnEncounter::OnStart"));

CDeactivateSpawnEncounter::CDeactivateSpawnEncounter() {}

bool CDeactivateSpawnEncounter::Setup() {
    return true;
}

void CDeactivateSpawnEncounter::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CDeactivateSpawnEncounter::OnStart() {
    CSpawnManager::Get().DeactivateEncounter(_crcEncounterName);
    return false;
}

void CDeactivateSpawnEncounter::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Encounter", sToken))
        _crcEncounterName = GetCRC(buf);
}

CScriptAction *CDeactivateSpawnEncounter::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CDeactivateSpawnEncounter::GetDebugName() const {
    return "CDeactivateSpawnEncounter";
}

}  // namespace fswth
