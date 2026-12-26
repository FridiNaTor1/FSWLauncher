#include "fswth/script/behaviors/CEndgameAutoHeal.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CEndgameAutoHeal> g_CEndgameAutoHeal("[CEndgameAutoHealDescriptor]");

CEndgameAutoHeal::CEndgameAutoHeal() {}

void CEndgameAutoHeal::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
    CSpawnManager::Get().EndgameAutoHeal();
}

void CEndgameAutoHeal::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
}

CScriptAction *CEndgameAutoHeal::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CEndgameAutoHeal::GetDebugName() const {
    return "CEndgameAutoHeal";
}

}  // namespace fswth
