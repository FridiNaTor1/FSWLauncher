#include "fswth/script/behaviors/CSetDeathDelay.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CSetDeathDelay> g_CSetDeathDelay("[CSetDeathDelayDescriptor]");

CSetDeathDelay::CSetDeathDelay() {
    _fDeathDelay = 0.0f;
}

bool CSetDeathDelay::Setup() {
    if (_fDeathDelay < 0.0f)
        _fDeathDelay = 0.0f;
    CSpawnManager::Get()._fRespawnDelay = _fDeathDelay;
    return false;
}

void CSetDeathDelay::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Delay", sToken))
        _fDeathDelay = GetFloat(buf);
}

CScriptAction *CSetDeathDelay::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CSetDeathDelay::GetDebugName() const {
    return "CSetDeathDelay";
}

}  // namespace fswth
