#include "fswth/script/behaviors/CReplacements.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/runtime/strings.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CReplacements> g_CReplacements("[CReplacementsDescriptor]");
ZeroList<CReplacements *> CReplacements::s_ReplacementsList;

CReplacements::CReplacements() {
    _cGroup = CRC();
    _cFaction = CRC();
    s_ReplacementsList.Append(this);
}

CReplacements::~CReplacements() {
    s_ReplacementsList.Remove(this);
}

void CReplacements::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Faction", sToken))
        _cFaction = GetCRC(buf);
    else if (!str::CompareNoCase("Group", sToken))
        _cGroup = GetCRC(buf);
}

CReplacements *CReplacements::FindReplacements(CRC cFaction) {
    for (auto *pNode = s_ReplacementsList.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info->_cFaction == cFaction)
            return pNode->info;
    }
    return nullptr;
}

CScriptAction *CReplacements::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

CRC CReplacements::GetFactionName() {
    return _cFaction;  // inlined
}

CRC CReplacements::GetGroupName() {
    return _cGroup;  // inlined
}

bool CReplacements::CanReplace() {
    UNPORTED_RETURN("CReplacements::CanReplace", bool);  // inlined
}

}  // namespace fswth
