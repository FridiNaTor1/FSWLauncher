#include "fswth/script/behaviors/CSideChange.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CSideChange> g_CSideChange("[CSideChangeDescriptor]");

CSideChange::CSideChange() {
    _Side = 0;
}

void CSideChange::OnActivate(bool Activated) {
    for (auto *pNode = CGroupManager::Get().GetGroupDefinition(_crcGroup)->_coreList.GetFirst(); pNode; pNode = pNode->next)
        pNode->info->SetSide(_Side);
    Finished();
}

void CSideChange::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Group", sToken))
        _crcGroup = GetCRC(buf);
    else if (!str::CompareNoCase("Side", sToken))
        _Side = static_cast<unsigned short>(GetInt(buf));
}

CScriptAction *CSideChange::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
