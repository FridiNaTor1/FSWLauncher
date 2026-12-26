#include "fswth/script/behaviors/CRequestSpawn.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CRequestSpawn> g_CRequestSpawn("[CRequestSpawnDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CRequestSpawn>(&CRequestSpawn::OnStart,
        CRC("CRequestSpawn::OnStart"));

CRequestSpawn::CRequestSpawn() {}

bool CRequestSpawn::Setup() {
    return true;
}

void CRequestSpawn::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CRequestSpawn::OnStart() {
    if (CSpawnEncounter *pEncounter = CSpawnManager::Get().FindEncounter(_crcEncounterName))
        CSpawnManager::Get().SpawnFrom(pEncounter, -1);
    return false;
}

void CRequestSpawn::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Encounter", sToken))
        _crcEncounterName = GetCRC(buf);
}

CScriptAction *CRequestSpawn::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CRequestSpawn::GetDebugName() const {
    return "CRequestSpawn";
}

}  // namespace fswth
