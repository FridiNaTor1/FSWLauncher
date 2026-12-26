#include "fswth/script/behaviors/ai_behaviors/CActivateGroupAI.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CActivateGroupAI> g_CActivateGroupAI("[CActivateGroupAIDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CActivateGroupAI>(&CActivateGroupAI::OnStart,
        CRC("CActivateGroupAI::OnStart"));

CActivateGroupAI::CActivateGroupAI() {}

bool CActivateGroupAI::Setup() {
    _pCore = CSpawnManager::Get().GetCore(_cUnitName);
    _pTargetCore = CSpawnManager::Get().GetCore(_cTargetName);
    if (_pCore && _pCore->_pActor && _pCore->_pActor->GetSoldierPtr())
        _pCore->_pActor->GetSoldierPtr()->_bSelfPreservationLockout = true;
    return true;
}

void CActivateGroupAI::OnActivate(bool bActivated) {
    COpforBehavior::OnActivate(bActivated);
    if (_pCore != nullptr)
        OnStart();
}

bool CActivateGroupAI::OnStart() {
    const TDifficulty difficulty = CRulesManager::Get()._Difficulty;
    if (!_bEasy && difficulty == DIFFICULTY_EASY)
        return false;
    if (!_bHard && (difficulty == DIFFICULTY_HARD || difficulty == DIFFICULTY_IRON))
        return false;
    if (CHumanScript *pScript = _pCore->GetHumanScript()) {
        pScript->SetBehavior(nullptr);
        pScript->SetController(CEntityScript::CONTROLLER_COMPUTER);
    }
    return false;
}

void CActivateGroupAI::ParseLine(const char *sToken, char *buf) {
    CNPCBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Target", sToken))
        _cTargetName = GetCRC(buf);
}

CScriptAction *CActivateGroupAI::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CActivateGroupAI::GetDebugName() const {
    return "CActivateGroupAI";
}

}  // namespace fswth
