#include "fswth/script/behaviors/CSlotTaken.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/ui/manager/CPlayerManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CSlotTaken> g_CSlotTaken("[CSlotTakenDescriptor]");

CSlotTaken::CSlotTaken() {
    _bAll = false;
    _cTrigger = CRC();
}

bool CSlotTaken::Setup() {
    return true;
}

void CSlotTaken::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
    bool bFree = false;
    for (auto *pNode = _cGroupList.GetFirst(); pNode; pNode = pNode->next) {
        if (!CPlayerManager::Get().SlotTaken(CFactionManager::Get().GetSlot(pNode->info))) {
            bFree = true;
        } else if (!_bAll) {
            CManualTrigger::SetManualTrigger(_cTrigger, true, CRC());
            return;
        }
    }
    if (_bAll && !bFree)
        CManualTrigger::SetManualTrigger(_cTrigger, true, CRC());
}

void CSlotTaken::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("SetTrigger", sToken))
        _cTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("All", sToken))
        _bAll = GetInt(buf) == 1;
    else if (!str::CompareNoCase("GenericString", sToken))
        _cGroupList.Append(GetCRC(buf));
}

CScriptAction *CSlotTaken::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CSlotTaken::GetDebugName() const {
    return "CSlotTaken";
}

}  // namespace fswth
