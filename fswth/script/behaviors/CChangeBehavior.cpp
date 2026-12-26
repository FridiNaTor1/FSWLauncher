#include "fswth/script/behaviors/CChangeBehavior.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroRandom.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CChangeBehavior> g_CChangeBehavior("[CChangeDescriptor]");
[[maybe_unused]] static CRC crcOnChange = RegisterScriptAction<CChangeBehavior>(&CChangeBehavior::OnChange,
        CRC("CChangeBehavior::OnChange"));

bool CChangeBehavior::Setup() {
    return true;
}

void CChangeBehavior::OnActivate(bool Activated) {
    if (!Setup())
        return;
    const CTrigger tCondition = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    CreateScriptAction(this, crcOnChange, CCondition(tCondition), _fChangeDelay);
}

CNPCBehavior *CChangeBehavior::FindRandomBehavior() {
    int n = static_cast<int>(CRandomManager::Get()._missionRand.GetRand(_lBehaviorList.GetCount()));
    auto *pNode = _lBehaviorList.GetFirst();
    for (; n > 0; --n)
        pNode = pNode->next;
    return static_cast<CNPCBehavior *>(CScriptManager::Get().GetScript(pNode->info));
}

bool CChangeBehavior::OnChange() {
    const TDifficulty difficulty = CRulesManager::Get()._Difficulty;
    if (!_bEasy && difficulty == DIFFICULTY_EASY)
        return false;
    if (!_bHard && (difficulty == DIFFICULTY_HARD || difficulty == DIFFICULTY_IRON))
        return false;
    if (_bCheat && !CScriptManager::Get()._bCheatFlag)
        return false;
    if (CNPCBehavior *pBehavior = FindRandomBehavior())
        pBehavior->Reset();
    return false;
}

void CChangeBehavior::ParseLine(const char *sToken, char *buf) {
    CNPCBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("NewScript", sToken)) {
        const CRC value = GetCRC(buf);
        if (value != CRC("<None>") && value != CRC())
            _lBehaviorList.Append(value);
    }
    if (!str::CompareNoCase("GenericString", sToken) || !str::CompareNoCase("Behavior", sToken)) {
        const CRC value = GetCRC(buf);
        if (value != CRC() && !_lBehaviorList.Find(value))
            _lBehaviorList.Append(value);
    }
    if (!str::CompareNoCase("ChangeDelay", sToken))
        _fChangeDelay = GetFloat(buf);
}

CScriptAction *CChangeBehavior::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

CChangeBehavior::CChangeBehavior() {
    _fChangeDelay = 0.0f;
    _bUseTrigger = true;
}

}  // namespace fswth
