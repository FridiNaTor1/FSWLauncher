#include "fswth/script/behaviors/objectcreators/CCreateFaction.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCreateFaction> g_CCreateFaction("[CCreateFactionDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CCreateFaction>(&CCreateFaction::OnStart,
        CRC("CCreateFaction::OnStart"));

CCreateFaction::CCreateFaction() {
    // Unset in the original
    _bUseSquadInterface = false;
}

bool CCreateFaction::Setup() {
    return true;
}

void CCreateFaction::OnActivate(bool bActivated) {}

bool CCreateFaction::OnStart() {
    return false;
}

void CCreateFaction::PostParse() {
    for (CRC *pGroup : {&_crcAlpha, &_crcBravo, &_crcCharlie, &_crcDelta}) {
        if (*pGroup == CRC("<None>"))
            *pGroup = CRC();
    }
}

void CCreateFaction::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("GenericString", sToken))
        _slotList.Append(GetCRC(buf));
    else if (!str::CompareNoCase("SquadInterface", sToken))
        _bUseSquadInterface = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Alpha", sToken))
        _crcAlpha = GetCRC(buf);
    else if (!str::CompareNoCase("Bravo", sToken))
        _crcBravo = GetCRC(buf);
    else if (!str::CompareNoCase("Charlie", sToken))
        _crcCharlie = GetCRC(buf);
    else if (!str::CompareNoCase("Delta", sToken))
        _crcDelta = GetCRC(buf);
}

CScriptAction *CCreateFaction::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CCreateFaction::GetDebugName() const {
    return "CCreateFaction";
}

}  // namespace fswth
