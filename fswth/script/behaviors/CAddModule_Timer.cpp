#include "fswth/script/behaviors/CAddModule_Timer.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/gameplayobjects/CGameplayTimer.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CAddModule_Timer> g_CAddModule_Timer("[CAddModule_TimerDescriptor]");

CAddModule_Timer::CAddModule_Timer() {
    _data._fRemainingTime = 0.0f;
    _data._cEndTrigger = CRC();
    _data._fMsg1Time = 0.0f;
    _data._fMsg2Time = 0.0f;
    _data._cMsg1Key = CRC();
    _data._cMsg2Key = CRC();
    _data._cMsg1Cinema = CRC();
    _data._cMsg2Cinema = CRC();
    _data._cMsg1Trigger = CRC();
    _data._cMsg2Trigger = CRC();
    _data._bMsg1Highlight = false;
    _data._bMsg2Highlight = false;
    _data._bMsg1Activated = false;
    _data._bMsg2Activated = false;
}

bool CAddModule_Timer::Setup() {
    CScriptManager::Get()._pMPGameManager->CreateGameplayTimer()->_data = _data;
    return true;
}

void CAddModule_Timer::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Lifetime", sToken))
        _data._fRemainingTime = GetFloat(buf);
    else if (!str::CompareNoCase("Msg1Time", sToken))
        _data._fMsg1Time = GetFloat(buf);
    else if (!str::CompareNoCase("Msg2Time", sToken))
        _data._fMsg2Time = GetFloat(buf);
    else if (!str::CompareNoCase("Msg1Cinema", sToken))
        _data._cMsg1Cinema = GetCRC(buf);
    else if (!str::CompareNoCase("Msg2Cinema", sToken))
        _data._cMsg2Cinema = GetCRC(buf);
    else if (!str::CompareNoCase("Msg1Key", sToken))
        _data._cMsg1Key = GetCRC(buf);
    else if (!str::CompareNoCase("Msg2Key", sToken))
        _data._cMsg2Key = GetCRC(buf);
    else if (!str::CompareNoCase("Msg1Trigger", sToken))
        _data._cMsg1Trigger = GetCRC(buf);
    else if (!str::CompareNoCase("Msg2Trigger", sToken))
        _data._cMsg2Trigger = GetCRC(buf);
    else if (!str::CompareNoCase("EndTrigger", sToken))
        _data._cEndTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("Msg1Highlight", sToken))
        _data._bMsg1Highlight = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Msg2Highlight", sToken))
        _data._bMsg2Highlight = GetInt(buf) == 1;
}

CScriptAction *CAddModule_Timer::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CAddModule_Timer::GetDebugName() const {
    return "CAddModule_Timer";
}

}  // namespace fswth
