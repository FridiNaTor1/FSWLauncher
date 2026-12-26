#include "fswth/script/behaviors/CSetLevelGlobals.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CSetLevelGlobals> g_CSetLevelGlobals("[CSetLevelGlobalsDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CSetLevelGlobals>(&CSetLevelGlobals::OnStart,
        CRC("CSetLevelGlobals::OnStart"));

CSetLevelGlobals::CSetLevelGlobals() {}

bool CSetLevelGlobals::Setup() {
    return true;
}

void CSetLevelGlobals::OnActivate(bool bActivated) {}

bool CSetLevelGlobals::OnStart() {
    return false;
}

void CSetLevelGlobals::PostParse() {
    CFactionManager::Get()._crcSinglePlayerFaction = _crcSinglePlayerFaction;
}

void CSetLevelGlobals::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("SinglePlayerFaction", sToken))
        _crcSinglePlayerFaction = GetCRC(buf);
}

CScriptAction *CSetLevelGlobals::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CSetLevelGlobals::GetDebugName() const {
    return "CSetLevelGlobals";
}

}  // namespace fswth
