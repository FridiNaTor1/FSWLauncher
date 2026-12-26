#include "fswth/script/behaviors/CSpawnCharacters.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CSpawnCharacters> g_CSpawnCharacters("[CSpawnCharactersDescriptor]");

CSpawnCharacters::CSpawnCharacters() {}

void CSpawnCharacters::OnActivate(bool bActivated) {
    for (auto *pNode = _characterList.GetFirst(); pNode; pNode = pNode->next) {
        CCore *pCore = CSpawnManager::Get().GetCore(pNode->info);
        if (pCore && pCore->_coreState == CCore::CSTATE_INACTIVE)
            CSpawnManager::Get().SpawnCore(pCore);
    }
}

void CSpawnCharacters::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("GenericString", sToken))
        _characterList.Append(GetCRC(buf));
}

CScriptAction *CSpawnCharacters::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CSpawnCharacters::GetDebugName() const {
    return "CSpawnCharacters";
}

}  // namespace fswth
