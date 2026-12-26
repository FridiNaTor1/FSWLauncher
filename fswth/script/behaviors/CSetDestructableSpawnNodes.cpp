#include "fswth/script/behaviors/CSetDestructableSpawnNodes.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CSetDestructableSpawnNodes> g_CSetDestructableSpawnNodes("[CSetDestructableSpawnNodesDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CSetDestructableSpawnNodes>(&CSetDestructableSpawnNodes::OnStart, CRC("CSetDestructableSpawnNodes::OnStart"));

CSetDestructableSpawnNodes::CSetDestructableSpawnNodes() {}

bool CSetDestructableSpawnNodes::Setup() {
    return true;
}

void CSetDestructableSpawnNodes::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CSetDestructableSpawnNodes::OnStart() {
    for (auto *pNode = _nodeList.GetFirst(); pNode; pNode = pNode->next)
        CSpawnManager::Get().FindSpawnNode(pNode->info)->SetDestructible(true);
    return false;
}

void CSetDestructableSpawnNodes::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("GenericString", sToken))
        _nodeList.Append(GetCRC(buf));
}

CScriptAction *CSetDestructableSpawnNodes::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CSetDestructableSpawnNodes::GetDebugName() const {
    return "CSetDestructableSpawnNodes";
}

}  // namespace fswth
