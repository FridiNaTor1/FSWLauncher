#include "fswth/script/behaviors/CChangeMaxSpawn.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CChangeMaxSpawn> g_CChangeMaxSpawn("[CChangeMaxSpawnDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CChangeMaxSpawn>(&CChangeMaxSpawn::OnStart,
        CRC("CChangeMaxSpawn::OnStart"));

CChangeMaxSpawn::CChangeMaxSpawn() {
    // Unset in the original
    _iNewMax = 0;
}

bool CChangeMaxSpawn::Setup() {
    return true;
}

void CChangeMaxSpawn::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CChangeMaxSpawn::OnStart() {
    if (CSpawnEncounter *pEncounter = CSpawnManager::Get().FindEncounter(_crcEncounterName)) {
        pEncounter->_iMaxValue = _iNewMax;
        if (_iNewMax < pEncounter->_iMinValue)
            pEncounter->_iMinValue = _iNewMax;
    }
    return false;
}

void CChangeMaxSpawn::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Encounter", sToken))
        _crcEncounterName = GetCRC(buf);
    else if (!str::CompareNoCase("MaxValue", sToken))
        _iNewMax = GetInt(buf);
}

CScriptAction *CChangeMaxSpawn::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CChangeMaxSpawn::GetDebugName() const {
    return "CChangeMaxSpawn";
}

}  // namespace fswth
