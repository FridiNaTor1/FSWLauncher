#include "fswth/script/behaviors/CDeactivateSpawnNode.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CDeactivateSpawnNode> g_CDeactivateSpawnNode("[CDeactivateSpawnNodeDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CDeactivateSpawnNode>(&CDeactivateSpawnNode::OnStart,
        CRC("CDeactivateSpawnNode::OnStart"));

CDeactivateSpawnNode::CDeactivateSpawnNode() {
    _cNodeName = CRC();
}

bool CDeactivateSpawnNode::Setup() {
    return true;
}

void CDeactivateSpawnNode::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CDeactivateSpawnNode::OnStart() {
    if (CSpawnNode *pNode = CSpawnManager::Get().FindSpawnNode(_cNodeName))
        pNode->_eStatus = CSpawnNode::DESTROYED;
    return false;
}

void CDeactivateSpawnNode::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Node", sToken))
        _cNodeName = GetCRC(buf);
}

CScriptAction *CDeactivateSpawnNode::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CDeactivateSpawnNode::GetDebugName() const {
    return "CDeactivateSpawnNode";
}

}  // namespace fswth
