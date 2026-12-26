#include "fswth/script/behaviors/CInactiveBehavior.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CInactiveBehavior> g_CInactiveBehavior("[CDeactivateDescriptor]");

bool CInactiveBehavior::Setup() {
    _pCore = CSpawnManager::Get().GetCore(_cUnitName);
    return true;
}

void CInactiveBehavior::OnActivate(bool Activated) {
    if (Setup() && _pCore && _pCore->_coreState == CCore::CSTATE_ACTIVE)
        CSpawnManager::Get().DespawnCore(_pCore);
}

CScriptAction *CInactiveBehavior::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

bool CInactiveBehavior::OnChange() {
    UNPORTED_RETURN("CInactiveBehavior::OnChange", bool);  // inlined
}

}  // namespace fswth
