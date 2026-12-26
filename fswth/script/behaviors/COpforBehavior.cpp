#include "fswth/script/behaviors/COpforBehavior.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/COutOfAmmoTrigger.h"
#include "fswth/script/triggers/CThreatTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

COpforBehavior::COpforBehavior() {
    _pTargetCore = nullptr;
}

bool COpforBehavior::Setup() {
    _pCore = CSpawnManager::Get().GetCore(_cUnitName);
    _pTargetCore = CSpawnManager::Get().GetCore(_cTargetName);
    CAISoldier *pSoldier = _pCore && _pCore->_pActor ? _pCore->_pActor->GetSoldierPtr() : nullptr;
    if (pSoldier)
        pSoldier->_bSelfPreservationLockout = true;
    return true;
}

void COpforBehavior::OnActivate(bool bActivated) {
    CNPCBehavior::OnActivate(bActivated);
    if (!_pCore)
        return;
    _tOutofAmmo = COutOfAmmoTrigger::CreateTrigger(_pCore);
    _tThreatTrigger = CThreatTrigger::CreateTrigger(_pCore);
}

void COpforBehavior::ParseLine(const char *sToken, char *buf) {
    CNPCBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Target", sToken))
        _cTargetName = GetCRC(buf);
}

}  // namespace fswth
