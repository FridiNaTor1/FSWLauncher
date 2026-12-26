#include "fswth/script/behaviors/CSetHUD.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CSetHUD> g_CSetHUD("[CSetHUDDescriptor]");
[[maybe_unused]] static CRC NO_CHANGE("NO_CHANGE");

CSetHUD::CSetHUD() {
    _cAlpha = NO_CHANGE;
    _cBravo = NO_CHANGE;
    _cCharlie = NO_CHANGE;
    _cDelta = NO_CHANGE;
    _cFaction = CRC();
}

bool CSetHUD::Setup() {
    CFaction *pFaction = CFactionManager::Get().GetFaction(_cFaction);
    if (!pFaction)
        return false;
    if (_cAlpha != NO_CHANGE)
        pFaction->_alphaGroup = _cAlpha;
    if (_cBravo != NO_CHANGE)
        pFaction->_bravoGroup = _cBravo;
    if (_cCharlie != NO_CHANGE)
        pFaction->_charlieGroup = _cCharlie;
    if (_cDelta != NO_CHANGE)
        pFaction->_deltaGroup = _cDelta;
    return false;
}

void CSetHUD::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Alpha", sToken))
        _cAlpha = GetCRC(buf);
    else if (!str::CompareNoCase("Bravo", sToken))
        _cBravo = GetCRC(buf);
    else if (!str::CompareNoCase("Charlie", sToken))
        _cCharlie = GetCRC(buf);
    else if (!str::CompareNoCase("Delta", sToken))
        _cDelta = GetCRC(buf);
    else if (!str::CompareNoCase("Faction", sToken))
        _cFaction = GetCRC(buf);
}

CScriptAction *CSetHUD::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CSetHUD::GetDebugName() const {
    return "CSetHUD";
}

}  // namespace fswth
