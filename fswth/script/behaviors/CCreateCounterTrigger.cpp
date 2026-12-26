#include "fswth/script/behaviors/CCreateCounterTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CManualTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCreateCounterTrigger> g_CCreateCounterTrigger("[CCreateCounterTriggerDescriptor]");
CRC CCreateCounterTrigger::_cOnUpdate = RegisterScriptAction<CCreateCounterTrigger>(&CCreateCounterTrigger::Update,
        CRC("CCreateCounterTrigger::Update"));

CCreateCounterTrigger::CCreateCounterTrigger() {
    _cManualTrigger = CRC();
    _cCounterType = CRC();
    _cTicketOwner = CRC();
    _cTimerTriggerName = CRC();
    _pSlot = nullptr;
    _pFaction = nullptr;
    _cCompareType = CRC();
    _iTargetValue = 0;
    _iCurrentValue = 0;
    _iCounterInitialValue = 0;
}

bool CCreateCounterTrigger::Setup() {
    return true;
}

void CCreateCounterTrigger::SetValue(int iNewValue) {
    _iCurrentValue = iNewValue;
}

void CCreateCounterTrigger::ChangeValue(int iDelta) {
    _iCurrentValue = _iCurrentValue + iDelta;
}

void CCreateCounterTrigger::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
    if (_cCounterType == CRC("faction_reserves"))
        _pFaction = CFactionManager::Get().GetFaction(_cTicketOwner);
    else if (_cCounterType == CRC("slot_tickets"))
        _pSlot = CFactionManager::Get().GetSlot(_cTicketOwner);
    else if (_cCounterType == CRC("timer"))
        _tTimerTrigger = CScriptManager::Get().CreateTrigger(_cTimerTriggerName);
    else if (_cCounterType != CRC("counter"))
        return;
    CTrigger trueTrigger = CManualTrigger::CreateTrigger(true, true, CRC());
    CreateScriptAction(this, _cOnUpdate, CCondition(trueTrigger), 0.0f);
}

bool CCreateCounterTrigger::Update() {
    if (_cCounterType == CRC("faction_reserves")) {
        _iCurrentValue = _pFaction->_iReserves;
    } else if (_cCounterType == CRC("slot_tickets")) {
        _iCurrentValue = _pSlot->_iSpawnTickets;
    } else if (_cCounterType == CRC("timer")) {
        const CExpression *pTimer = _tTimerTrigger.GetExpression();
        const float fMaxTime = static_cast<float>(pTimer->GetInteger());
        _iCurrentValue = static_cast<int>(pTimer->GetFloat() * fMaxTime);
    } else if (_cCounterType != CRC("counter")) {
        return false;
    }
    bool bTrue;
    if (_cCompareType == CRC(">="))
        bTrue = _iCurrentValue >= _iTargetValue;
    else if (_cCompareType == CRC("="))
        bTrue = _iCurrentValue == _iTargetValue;
    else if (_cCompareType == CRC("<="))
        bTrue = _iCurrentValue <= _iTargetValue;
    else
        return false;
    CManualTrigger::SetManualTrigger(_cManualTrigger, bTrue, CRC());
    return true;
}

void CCreateCounterTrigger::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("ManualTrigger", sToken))
        _cManualTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("CounterType", sToken))
        _cCounterType = GetCRC(buf);
    else if (!str::CompareNoCase("TicketOwner", sToken))
        _cTicketOwner = GetCRC(buf);
    else if (!str::CompareNoCase("CounterInitialValue", sToken))
        _iCounterInitialValue = GetInt(buf);
    else if (!str::CompareNoCase("TimerTrigger", sToken))
        _cTimerTriggerName = GetCRC(buf);
    else if (!str::CompareNoCase("CompareType", sToken))
        _cCompareType = GetCRC(buf);
    else if (!str::CompareNoCase("Value", sToken))
        _iTargetValue = GetInt(buf);
}

CScriptAction *CCreateCounterTrigger::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CCreateCounterTrigger::GetDebugName() const {
    return "CCreateCounterTrigger";
}

}  // namespace fswth
