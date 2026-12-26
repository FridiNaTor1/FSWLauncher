#include "fswth/script/behaviors/CTriggerDuration.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CTriggerDuration> g_CTriggerDuration("[CTriggerDurationDescriptor]");
[[maybe_unused]] static CRC crcOnIncrement = RegisterScriptAction<CTriggerDuration>(&CTriggerDuration::OnIncrement,
        CRC("CTriggerDuration::OnIncrement"));
[[maybe_unused]] static CRC crcOnReset = RegisterScriptAction<CTriggerDuration>(&CTriggerDuration::OnReset,
        CRC("CTriggerDuration::OnReset"));

CTriggerDuration::CTriggerDuration() {
    // Unset in the original
    _bIsTrue = false;
    _fDuration = 0.0f;
    _fStartTime = 0.0f;
    _bCurr = false;
    _bUpdate = false;
}

bool CTriggerDuration::Setup() {
    _bCurr = false;
    _fStartTime = -1.0f;
    return true;
}

void CTriggerDuration::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
    _tWatchTrigger = CScriptManager::Get().CreateTrigger(_cWatchTrigger);
    if (!bActivated)
        return;
    if (_bIsTrue) {
        CreateScriptAction(this, crcOnIncrement, CCondition(_tWatchTrigger), 0.0f);
        CreateScriptAction(this, crcOnReset, !_tWatchTrigger, 0.0f);
    } else {
        CreateScriptAction(this, crcOnIncrement, !_tWatchTrigger, 0.0f);
        CreateScriptAction(this, crcOnReset, CCondition(_tWatchTrigger), 0.0f);
    }
}

bool CTriggerDuration::OnIncrement() {
    if (ZeroTime::GetSimTime()._fCurrentTime - _fStartTime > _fDuration) {
        CManualTrigger::SetManualTrigger(_cSetTrigger, true, CRC());
        if (!_bUpdate) {
            KillAllScriptActions(this);
            return false;
        }
    }
    return true;
}

bool CTriggerDuration::OnReset() {
    if (_bUpdate)
        CManualTrigger::SetManualTrigger(_cSetTrigger, false, CRC());
    _fStartTime = ZeroTime::GetSimTime()._fCurrentTime;
    return true;
}

void CTriggerDuration::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("WatchTrigger", sToken))
        _cWatchTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("SetTrigger", sToken))
        _cSetTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("Duration", sToken))
        _fDuration = GetFloat(buf);
    else if (!str::CompareNoCase("IsTrue", sToken))
        _bIsTrue = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Update", sToken))
        _bUpdate = GetInt(buf) == 1;
}

CScriptAction *CTriggerDuration::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CTriggerDuration::GetDebugName() const {
    return "CTriggerDuration";
}

}  // namespace fswth
