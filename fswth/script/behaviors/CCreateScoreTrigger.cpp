#include "fswth/script/behaviors/CCreateScoreTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCreateScoreTrigger> g_CCreateScoreTrigger("[CCreateScoreTriggerDescriptor]");
CRC CCreateScoreTrigger::_cOnUpdate = RegisterScriptAction<CCreateScoreTrigger>(&CCreateScoreTrigger::Update,
        CRC("CCreateScoreTrigger::Update"));

CCreateScoreTrigger::CCreateScoreTrigger() {
    _cManualTrigger = CRC();
    _cFaction = CRC();
    _cScoreEvent = CRC();
    _iValue = 0;
}

bool CCreateScoreTrigger::Setup() {
    return true;
}

void CCreateScoreTrigger::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
    CTrigger trueTrigger = CManualTrigger::CreateTrigger(true, true, CRC());
    CreateScriptAction(this, _cOnUpdate, CCondition(trueTrigger), 0.0f);
}

bool CCreateScoreTrigger::Update() {
    CScoreTarget targetFaction(_cFaction);
    int iScore;
    // The names of the events are not known, only their numbers.
    switch (_cScoreEvent.crc) {
    case 0xe1cd92d0:
        iScore = CScoreManager::Get().GetKills(&targetFaction);
        break;
    case 0x2bbb527a:
        iScore = CScoreManager::Get().GetCivilianKills(&targetFaction);
        break;
    case 0x91389086:
        iScore = CScoreManager::Get().GetSpawns(&targetFaction);
        break;
    case 0xe6b145a8:
        iScore = CScoreManager::Get().GetCASEVACs(&targetFaction);
        break;
    default:
        return true;
    }
    if (iScore < _iValue)
        return true;
    CManualTrigger::SetManualTrigger(_cManualTrigger, true, CRC());
    return false;
}

void CCreateScoreTrigger::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("ManualTrigger", sToken))
        _cManualTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("Faction", sToken))
        _cFaction = GetCRC(buf);
    else if (!str::CompareNoCase("ScoreEvent", sToken))
        _cScoreEvent = GetCRC(buf);
    else if (!str::CompareNoCase("Value", sToken))
        _iValue = GetInt(buf);
}

CScriptAction *CCreateScoreTrigger::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CCreateScoreTrigger::GetDebugName() const {
    return "CCreateScoreTrigger";
}

}  // namespace fswth
