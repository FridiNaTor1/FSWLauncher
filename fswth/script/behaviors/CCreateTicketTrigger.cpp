#include "fswth/script/behaviors/CCreateTicketTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCreateTicketTrigger> g_CCreateTicketTrigger("[CCreateTicketTriggerDescriptor]");
CRC CCreateTicketTrigger::_cOnUpdate = RegisterScriptAction<CCreateTicketTrigger>(&CCreateTicketTrigger::Update,
        CRC("CCreateTicketTrigger::Update"));

CCreateTicketTrigger::CCreateTicketTrigger() {
    _cManualTrigger = CRC();
    _pSlot = nullptr;
    _pFaction = nullptr;
    _cCompareType = CRC();
    _iValue = 0;
    _cSlot = CRC();
}

bool CCreateTicketTrigger::Setup() {
    _pSlot = CFactionManager::Get().GetSlot(_cSlot);
    if (!_pSlot)
        _pFaction = CFactionManager::Get().GetFaction(_cSlot);
    return true;
}

void CCreateTicketTrigger::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
    CTrigger trueTrigger = CManualTrigger::CreateTrigger(true, true, CRC());
    CreateScriptAction(this, _cOnUpdate, CCondition(trueTrigger), 0.0f);
}

bool CCreateTicketTrigger::Update() {
    if (!_pSlot && !_pFaction)
        return false;
    int iTickets = _pSlot ? _pSlot->_iSpawnTickets : _pFaction->_iReserves;
    // Without a limit: more than any value
    if (iTickets == -1 && _iValue > -1)
        iTickets = _iValue + 1;
    const bool bTrue = (_cCompareType == CRC(">=") && iTickets >= _iValue) ||
            (_cCompareType == CRC("=") && iTickets == _iValue) || (_cCompareType == CRC("<=") && iTickets <= _iValue);
    CManualTrigger::SetManualTrigger(_cManualTrigger, bTrue, CRC());
    return true;
}

void CCreateTicketTrigger::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("ManualTrigger", sToken))
        _cManualTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("Slot", sToken))
        _cSlot = GetCRC(buf);
    else if (!str::CompareNoCase("CompareType", sToken))
        _cCompareType = GetCRC(buf);
    else if (!str::CompareNoCase("Value", sToken))
        _iValue = GetInt(buf);
}

CScriptAction *CCreateTicketTrigger::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CCreateTicketTrigger::GetDebugName() const {
    return "CCreateTicketTrigger";
}

}  // namespace fswth
