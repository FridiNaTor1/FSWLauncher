#include "fswth/script/behaviors/CCreateRibbon.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCreateRibbon> g_CCreateRibbon("[CCreateRibbonDescriptor]");

CCreateRibbon::CCreateRibbon() {
    _cRibbonDesc = CRC();
    _iRibbonIndex = 0;
}

bool CCreateRibbon::Setup() {
    CRC &cRibbon = CScoreManager::Get()._cRibbonTable[_iRibbonIndex];
    if (cRibbon == CRC())
        cRibbon = _cRibbonDesc;
    return true;
}

void CCreateRibbon::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("RibbonDesc", sToken))
        _cRibbonDesc = GetCRC(buf);
    else if (!str::CompareNoCase("RibbonID", sToken))
        _iRibbonIndex = GetInt(buf);
}

CScriptAction *CCreateRibbon::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CCreateRibbon::GetDebugName() const {
    return "CCreateRibbon";
}

}  // namespace fswth
