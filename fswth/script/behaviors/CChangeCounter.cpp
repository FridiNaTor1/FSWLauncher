#include "fswth/script/behaviors/CChangeCounter.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/behaviors/CCreateCounterTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CChangeCounter> g_CChangeCounter("[CChangeCounterDescriptor]");

CChangeCounter::CChangeCounter() {
    // Unset in the original
    _bSet = false;
    _iValue = 0;
}

bool CChangeCounter::Setup() {
    return true;
}

void CChangeCounter::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
    if (CScript *pScript = CScriptManager::Get().GetScript(_cTargetCounter)) {
        CCreateCounterTrigger *pCounter = static_cast<CCreateCounterTrigger *>(pScript);
        pCounter->_iCurrentValue = _bSet ? _iValue : pCounter->_iCurrentValue + _iValue;
    }
}

void CChangeCounter::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("ManualTrigger", sToken))
        _cManualTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("TargetCounter", sToken))
        _cTargetCounter = GetCRC(buf);
    else if (!str::CompareNoCase("Set", sToken))
        _bSet = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Value", sToken))
        _iValue = GetInt(buf);
}

CScriptAction *CChangeCounter::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CChangeCounter::GetDebugName() const {
    return "CChangeCounter";
}

}  // namespace fswth
