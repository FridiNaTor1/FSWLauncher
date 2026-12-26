#include "fswth/script/behaviors/CCreateHill.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/gameplayobjects/CKOH_Hill.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCreateHill> g_CCreateHill("[CCreateHillDescriptor]");

CCreateHill::CCreateHill() {
    _data._cHillArea = CRC();
    _data._cHillCenter = CRC();
    _data._fHillRadius = 0.0f;
    _data._cFactionControlMessage = CRC();
    _data._cGlobalControlMessage = CRC();
    _data._cCapturedTrigger = CRC();
    _data._controlCondition = CKOH_HillData::CC_EXCLUDE;
}

bool CCreateHill::Setup() {
    CKOH_Hill *pHill = CScriptManager::Get()._pMPGameManager->CreateKOH_Hill();
    pHill->_cName = id;
    pHill->SetData(_data);
    return false;
}

void CCreateHill::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("CapturedTrigger", sToken)) {
        _data._cCapturedTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase("ControlGroup", sToken)) {
        _data._cControlGroup = GetCRC(buf);
    } else if (!str::CompareNoCase("FactionControlMessage", sToken)) {
        _data._cFactionControlMessage = GetCRC(buf);
    } else if (!str::CompareNoCase("GlobalControlMessage", sToken)) {
        _data._cGlobalControlMessage = GetCRC(buf);
    } else if (!str::CompareNoCase("HillArea", sToken)) {
        _data._cHillArea = GetCRC(buf);
    } else if (!str::CompareNoCase("HillCenter", sToken)) {
        _data._cHillCenter = GetCRC(buf);
    } else if (!str::CompareNoCase("ControlCondition", sToken)) {
        const CRC crcValue = GetCRC(buf);
        if (crcValue == CRC("EXCLUDE"))
            _data._controlCondition = CKOH_HillData::CC_EXCLUDE;
        else if (crcValue == CRC(int(0x6482df28)))
            _data._controlCondition = CKOH_HillData::CC_OUTNUMBER;
        else if (crcValue == CRC(int(0xc48c98d0)))
            _data._controlCondition = CKOH_HillData::CC_NOTHREATS;
    } else if (!str::CompareNoCase("HillRadius", sToken)) {
        _data._fHillRadius = GetFloat(buf);
    }
}

CScriptAction *CCreateHill::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CCreateHill::GetDebugName() const {
    return "CCreateHill";
}

}  // namespace fswth
