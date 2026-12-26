#include "fswth/script/behaviors/scriptbehaviors/CReactivate.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CTimerTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CReactivate> g_CReactivate("[CReactivateDescriptor]");
[[maybe_unused]] static CRC crcOnReactivate = RegisterScriptAction<CReactivate>(&CReactivate::OnReactivate,
        CRC("CReactivate::OnReactivate"));
[[maybe_unused]] static CRC crcOnSetActive = RegisterScriptAction<CReactivate>(&CReactivate::OnSetActive,
        CRC("CReactivate::OnSetActive"));
[[maybe_unused]] static CRC crcOnAgain = RegisterScriptAction<CReactivate>(&CReactivate::OnAgain,
        CRC("CReactivate::OnAgain"));

void CReactivate::OnActivate(bool Activated) {
    _tTrigger = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    CreateScriptAction(this, crcOnAgain, !_tTrigger, 0.0f);
}

bool CReactivate::OnReactivate() {
    if (_fReactivateDelay != 0.0f)
        CreateScriptAction(this, crcOnSetActive, CTimerTrigger::CreateTrigger(_fReactivateDelay, false, true, false),
                0.0f);
    else
        OnSetActive();
    return false;
}

bool CReactivate::OnSetActive() {
    for (auto *node = _lBehaviorList.GetFirst(); node; node = node->next)
        if (CScript *pScript = CScriptManager::Get().GetScript(node->info))
            pScript->Reset();
    if (!_bOnce)
        CreateScriptAction(this, crcOnAgain, !_tTrigger, 0.0f);
    return false;
}

bool CReactivate::OnAgain() {
    CreateScriptAction(this, crcOnReactivate, _tTrigger, 0.0f);
    return false;
}

void CReactivate::ParseLine(const char *sToken, char *buf) {
    if (!str::CompareNoCase("Trigger", sToken)) {
        ParseTriggerItem(buf, _lTriggerList, _lBooleanList);
    } else if (!str::CompareNoCase("GenericString", sToken)) {
        const CRC crcName = GetCRC(buf);
        if (crcName.GetCRC() && !_lBehaviorList.Find(crcName))
            _lBehaviorList.Append(crcName);
    } else if (!str::CompareNoCase("Once", sToken)) {
        _bOnce = GetInt(buf) != 0;
    } else if (!str::CompareNoCase("ReactivateDelay", sToken)) {
        _fReactivateDelay = GetFloat(buf);
    }
}

CScriptAction *CReactivate::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

CReactivate::CReactivate() {
    _bOnce = false;
    _fReactivateDelay = 0.0f;
}

}  // namespace fswth
