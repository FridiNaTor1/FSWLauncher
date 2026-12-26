#include "fswth/script/behaviors/scriptbehaviors/CAddAirstrikes.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/objects/special_assets/CAirstrikeChopper.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CAddAirstrikes> g_CAddAirstrikes("[CAddAirstrikesDescriptor]");

CAddAirstrikes::CAddAirstrikes() {
    // Unset in the original
    _nAirstrikes = 0;
    _bSetTotal = false;
}

void CAddAirstrikes::OnActivate(bool) {
    CAirstrikeChopper::Get().AddAirstrikes(_cFaction, _nAirstrikes, _bSetTotal);
}

void CAddAirstrikes::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Faction", sToken))
        _cFaction = GetCRC(buf);
    else if (!str::CompareNoCase("Airstrikes", sToken))
        _nAirstrikes = GetInt(buf);
    else if (!str::CompareNoCase("SetValue", sToken))
        _bSetTotal = GetInt(buf) == 1;
}

CScriptAction *CAddAirstrikes::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
