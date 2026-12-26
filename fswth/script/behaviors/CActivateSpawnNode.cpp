#include "fswth/script/behaviors/CActivateSpawnNode.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CActivateSpawnNode> g_CActivateSpawnNode("[CActivateSpawnNodeDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CActivateSpawnNode>(&CActivateSpawnNode::OnStart,
        CRC("CActivateSpawnNode::OnStart"));

CActivateSpawnNode::CActivateSpawnNode() {
    _cNodeName = CRC();
}

bool CActivateSpawnNode::Setup() {
    return true;
}

void CActivateSpawnNode::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CActivateSpawnNode::OnStart() {
    if (CSpawnNode *pNode = CSpawnManager::Get().FindSpawnNode(_cNodeName))
        pNode->_eStatus = CSpawnNode::ACTIVE;
    return false;
}

void CActivateSpawnNode::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Node", sToken))
        _cNodeName = GetCRC(buf);
}

CScriptAction *CActivateSpawnNode::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CActivateSpawnNode::GetDebugName() const {
    return "CActivateSpawnNode";
}

}  // namespace fswth
