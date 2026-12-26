#include "fswth/script/behaviors/CAlterSpawnPoolSize.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CAlterSpawnPoolSize> g_CAlterSpawnPoolSize("[CAlterSpawnPoolSizeDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CAlterSpawnPoolSize>(&CAlterSpawnPoolSize::OnStart,
        CRC("CAlterSpawnPoolSize::OnStart"));

CAlterSpawnPoolSize::CAlterSpawnPoolSize() {
    // Unset in the original
    _bSet = false;
    _iValue = 0;
}

bool CAlterSpawnPoolSize::Setup() {
    return true;
}

void CAlterSpawnPoolSize::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CAlterSpawnPoolSize::OnStart() {
    CSpawnEncounter *pEncounter = CSpawnManager::Get().FindEncounter(_crcEncounterName);
    if (!pEncounter)
        return false;
    // Below nothing is without a limit.
    if (_bSet)
        pEncounter->_iPoolSize = _iValue < 0 ? -1 : _iValue;
    else if (pEncounter->_iPoolSize >= 0)
        pEncounter->_iPoolSize = std::max(pEncounter->_iPoolSize + _iValue, 0);
    return false;
}

void CAlterSpawnPoolSize::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Encounter", sToken))
        _crcEncounterName = GetCRC(buf);
    else if (!str::CompareNoCase("Set", sToken))
        _bSet = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Value", sToken))
        _iValue = GetInt(buf);
}

CScriptAction *CAlterSpawnPoolSize::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CAlterSpawnPoolSize::GetDebugName() const {
    return "CAlterSpawnPoolSize";
}

}  // namespace fswth
