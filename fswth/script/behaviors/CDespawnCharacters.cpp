#include "fswth/script/behaviors/CDespawnCharacters.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CDespawnCharacters> g_CDespawnCharacters("[CDespawnCharactersDescriptor]");

CDespawnCharacters::CDespawnCharacters() {
    // Unset in the original
    _bUseNodes = false;
}

bool CDespawnCharacters::Setup() {
    for (auto *pNode = _characterList.GetFirst(); pNode; pNode = pNode->next) {
        CCore *pCore = CSpawnManager::Get().GetCore(pNode->info);
        if (!pCore || pCore->_coreState != CCore::CSTATE_ACTIVE)
            continue;
        if (_bUseNodes)
            pCore->GetGroupMemberScript()->BeginDespawn();
        else
            CSpawnManager::Get().DespawnCore(pCore);
    }
    return true;
}

void CDespawnCharacters::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("GenericString", sToken))
        _characterList.Append(GetCRC(buf));
    else if (!str::CompareNoCase("UseNodes", sToken))
        _bUseNodes = GetInt(buf) == 1;
}

CScriptAction *CDespawnCharacters::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CDespawnCharacters::GetDebugName() const {
    return "CDespawnCharacters";
}

}  // namespace fswth
