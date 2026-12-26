#include "fswth/script/behaviors/CActivateBehaviors.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CActivateBehaviors> g_CActivateBehaviors("[CActivateBehaviorsDescriptor]");

CActivateBehaviors::CActivateBehaviors() {}

CActivateBehaviors::~CActivateBehaviors() {}

void CActivateBehaviors::OnActivate(bool Activated) {
    _bActivated = Activated;
    if (!Activated)
        return;
    Setup();
    for (auto *pNode = _BehaviorList.GetFirst(); pNode; pNode = pNode->next) {
        if (CScript *pScript = CScriptManager::Get().GetScript(pNode->info))
            pScript->SetActive(true);
    }
}

void CActivateBehaviors::ParseLine(const char *token, char *buf) {
    CBehavior::ParseLine(token, buf);
    if (str::CompareNoCase("GenericString", token))
        return;
    const CRC behavior = GetCRC(buf);
    if (behavior == CRC())
        return;
    for (auto *pNode = _BehaviorList.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info == behavior)
            return;
    }
    _BehaviorList.Append(behavior);
}

CScriptAction *CActivateBehaviors::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
