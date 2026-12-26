#include "fswth/script/behaviors/CRemoveSpawnNode.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CRemoveSpawnNode> g_CRemoveSpawnNode("[CRemoveSpawnNodeDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CRemoveSpawnNode>(&CRemoveSpawnNode::OnStart,
        CRC("CRemoveSpawnNode::OnStart"));

CRemoveSpawnNode::CRemoveSpawnNode() {
    _cEncounterName = CRC();
    _cNodeName = CRC();
}

bool CRemoveSpawnNode::Setup() {
    return true;
}

void CRemoveSpawnNode::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CRemoveSpawnNode::OnStart() {
    if (CSpawnEncounter *pEncounter = CSpawnManager::Get().FindEncounter(_cEncounterName))
        pEncounter->_spawnNodeList.Remove(_cNodeName);
    return false;
}

void CRemoveSpawnNode::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Node", sToken))
        _cNodeName = GetCRC(buf);
    else if (!str::CompareNoCase("Encounter", sToken))
        _cEncounterName = GetCRC(buf);
}

CScriptAction *CRemoveSpawnNode::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CRemoveSpawnNode::GetDebugName() const {
    return "CRemoveSpawnNode";
}

}  // namespace fswth
