#include "fswth/script/behaviors/CMultiAddSpawnNode.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CMultiAddSpawnNode> g_CMultiAddSpawnNode("[CMultiAddSpawnNodeDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CMultiAddSpawnNode>(&CMultiAddSpawnNode::OnStart,
        CRC("CMultiAddSpawnNode::OnStart"));

CMultiAddSpawnNode::CMultiAddSpawnNode() {
    _cNodeName = CRC();
}

bool CMultiAddSpawnNode::Setup() {
    return true;
}

void CMultiAddSpawnNode::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CMultiAddSpawnNode::OnStart() {
    for (auto *pNode = _encounterList.GetFirst(); pNode; pNode = pNode->next) {
        CSpawnEncounter *pEncounter = CSpawnManager::Get().FindEncounter(pNode->info);
        if (!pEncounter)
            continue;
        if (!pEncounter->_spawnNodeList.Find(_cNodeName))
            pEncounter->_spawnNodeList.Append(_cNodeName);
        if (CSpawnNode *pSpawnNode = CSpawnManager::Get().FindSpawnNode(_cNodeName))
            pSpawnNode->_bUsed = true;
    }
    return false;
}

void CMultiAddSpawnNode::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Node", sToken))
        _cNodeName = GetCRC(buf);
    else if (!str::CompareNoCase("GenericString", sToken))
        _encounterList.Append(GetCRC(buf));
}

CScriptAction *CMultiAddSpawnNode::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CMultiAddSpawnNode::GetDebugName() const {
    return "CMultiAddSpawnNode";
}

}  // namespace fswth
