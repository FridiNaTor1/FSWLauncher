#include "fswth/script/behaviors/CMultiRemoveSpawnNode.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CMultiRemoveSpawnNode> g_CMultiRemoveSpawnNode("[CMultiRemoveSpawnNodeDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CMultiRemoveSpawnNode>(&CMultiRemoveSpawnNode::OnStart, CRC("CMultiRemoveSpawnNode::OnStart"));

CMultiRemoveSpawnNode::CMultiRemoveSpawnNode() {
    _cNodeName = CRC();
}

bool CMultiRemoveSpawnNode::Setup() {
    return true;
}

void CMultiRemoveSpawnNode::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CMultiRemoveSpawnNode::OnStart() {
    for (auto *pNode = _encounterList.GetFirst(); pNode; pNode = pNode->next) {
        if (CSpawnEncounter *pEncounter = CSpawnManager::Get().FindEncounter(pNode->info))
            pEncounter->_spawnNodeList.Remove(_cNodeName);
    }
    return false;
}

void CMultiRemoveSpawnNode::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Node", sToken))
        _cNodeName = GetCRC(buf);
    else if (!str::CompareNoCase("GenericString", sToken))
        _encounterList.Append(GetCRC(buf));
}

CScriptAction *CMultiRemoveSpawnNode::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CMultiRemoveSpawnNode::GetDebugName() const {
    return "CMultiRemoveSpawnNode";
}

}  // namespace fswth
