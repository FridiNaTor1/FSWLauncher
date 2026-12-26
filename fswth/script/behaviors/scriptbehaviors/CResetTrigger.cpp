#include "fswth/script/behaviors/scriptbehaviors/CResetTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CTimerTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CResetTrigger> g_CResetTrigger("[CResetTriggerDescriptor]");
[[maybe_unused]] static CRC crcOnReset = RegisterScriptAction<CResetTrigger>(&CResetTrigger::OnReset,
        CRC("CResetTrigger::OnReset"));
[[maybe_unused]] static CRC crcOnSetActive = RegisterScriptAction<CResetTrigger>(&CResetTrigger::OnSetActive,
        CRC("CResetTrigger::OnSetActive"));
[[maybe_unused]] static CRC crcOnAgain = RegisterScriptAction<CResetTrigger>(&CResetTrigger::OnAgain,
        CRC("CResetTrigger::OnAgain"));

void CResetTrigger::OnActivate(bool Activated) {
    _tTrigger = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    CreateScriptAction(this, crcOnAgain, !_tTrigger, 0.0f);
}

bool CResetTrigger::OnReset() {
    if (_fReactivateDelay != 0.0f)
        CreateScriptAction(this, crcOnSetActive, CTimerTrigger::CreateTrigger(_fReactivateDelay, false, true, false),
                0.0f);
    else
        OnSetActive();
    return false;
}

bool CResetTrigger::OnSetActive() {
    for (auto *node = _lResetTriggerList.GetFirst(); node; node = node->next)
        CScriptManager::Get().CreateTrigger(node->info).Reset();
    if (!_bOnce)
        CreateScriptAction(this, crcOnAgain, !_tTrigger, 0.0f);
    return false;
}

bool CResetTrigger::OnAgain() {
    CreateScriptAction(this, crcOnReset, _tTrigger, 0.0f);
    return false;
}

void CResetTrigger::ParseLine(const char *sToken, char *buf) {
    if (!str::CompareNoCase("Trigger", sToken)) {
        ParseTriggerItem(buf, _lTriggerList, _lBooleanList);
    } else if (!str::CompareNoCase("GenericString", sToken)) {
        const CRC crcName = GetCRC(buf);
        if (crcName.GetCRC() && !_lResetTriggerList.Find(crcName))
            _lResetTriggerList.Append(crcName);
    } else if (!str::CompareNoCase("Once", sToken)) {
        _bOnce = GetInt(buf) != 0;
    } else if (!str::CompareNoCase("ReactivateDelay", sToken)) {
        _fReactivateDelay = GetFloat(buf);
    }
}

CScriptAction *CResetTrigger::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

CResetTrigger::CResetTrigger() {
    _bOnce = false;
    _fReactivateDelay = 0.0f;
}

}  // namespace fswth
