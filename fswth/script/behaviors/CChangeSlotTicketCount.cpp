#include "fswth/script/behaviors/CChangeSlotTicketCount.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CChangeSlotTicketCount> g_CChangeSlotTicketCount("[CChangeSlotTicketCountDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CChangeSlotTicketCount>(&CChangeSlotTicketCount::OnStart, CRC("CChangeSlotTicketCount::OnStart"));

CChangeSlotTicketCount::CChangeSlotTicketCount() {
    // Unset in the original
    _bSet = false;
    _iValue = 0;
}

bool CChangeSlotTicketCount::Setup() {
    return true;
}

void CChangeSlotTicketCount::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CChangeSlotTicketCount::OnStart() {
    CSlot *pSlot = CFactionManager::Get().GetSlot(_crcSlotName);
    if (!pSlot)
        return false;
    if (_bSet)
        pSlot->_iSpawnTickets = _iValue < 0 ? -1 : _iValue;
    else if (pSlot->_iSpawnTickets >= 0)
        pSlot->_iSpawnTickets = std::max(pSlot->_iSpawnTickets + _iValue, 0);
    return false;
}

void CChangeSlotTicketCount::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Slot", sToken))
        _crcSlotName = GetCRC(buf);
    else if (!str::CompareNoCase("Set", sToken))
        _bSet = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Value", sToken))
        _iValue = GetInt(buf);
}

CScriptAction *CChangeSlotTicketCount::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CChangeSlotTicketCount::GetDebugName() const {
    return "CChangeSlotTicketCount";
}

}  // namespace fswth
