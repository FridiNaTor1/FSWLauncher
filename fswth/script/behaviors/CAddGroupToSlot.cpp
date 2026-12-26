#include "fswth/script/behaviors/CAddGroupToSlot.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CAddGroupToSlot> g_CAddGroupToSlot("[CAddGroupToSlotDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CAddGroupToSlot>(&CAddGroupToSlot::OnStart,
        CRC("CAddGroupToSlot::OnStart"));

CAddGroupToSlot::CAddGroupToSlot() {
    _cSlotName = CRC();
    _cGroupDefName = CRC();
}

bool CAddGroupToSlot::Setup() {
    return true;
}

void CAddGroupToSlot::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CAddGroupToSlot::OnStart() {
    CSlot *pSlot = CFactionManager::Get().GetSlot(_cSlotName);
    if (pSlot)
        pSlot->_GroupNames.Append(_cGroupDefName);
    const CFaction *pFaction = CFactionManager::Get().GetFaction(pSlot);
    for (auto *pNode = CGroupManager::Get().GetGroupDefinition(_cGroupDefName)->_coreList.GetFirst(); pNode; pNode = pNode->next)
        pNode->info->_cFaction = pFaction->_crcFactionName;
    return false;
}

void CAddGroupToSlot::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Group", sToken))
        _cGroupDefName = GetCRC(buf);
    else if (!str::CompareNoCase("Slot", sToken))
        _cSlotName = GetCRC(buf);
}

CScriptAction *CAddGroupToSlot::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CAddGroupToSlot::GetDebugName() const {
    return "CAddGroupToSlot";
}

}  // namespace fswth
