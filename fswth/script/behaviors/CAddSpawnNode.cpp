#include "fswth/script/behaviors/CAddSpawnNode.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CAddSpawnNode> g_CAddSpawnNode("[CAddSpawnNodeDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CAddSpawnNode>(&CAddSpawnNode::OnStart,
        CRC("CAddSpawnNode::OnStart"));

CAddSpawnNode::CAddSpawnNode() {
    _cEncounterName = CRC();
    _cNodeName = CRC();
}

bool CAddSpawnNode::Setup() {
    return true;
}

void CAddSpawnNode::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CAddSpawnNode::OnStart() {
    if (CSpawnEncounter *pEncounter = CSpawnManager::Get().FindEncounter(_cEncounterName))
        pEncounter->AddSpawnNode(_cNodeName);
    return false;
}

void CAddSpawnNode::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Node", sToken))
        _cNodeName = GetCRC(buf);
    else if (!str::CompareNoCase("Encounter", sToken))
        _cEncounterName = GetCRC(buf);
}

CScriptAction *CAddSpawnNode::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CAddSpawnNode::GetDebugName() const {
    return "CAddSpawnNode";
}

}  // namespace fswth
