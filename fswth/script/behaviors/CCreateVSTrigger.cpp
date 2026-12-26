#include "fswth/script/behaviors/CCreateVSTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"

#include <algorithm>

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCreateVSTrigger> g_CCreateVSTrigger("[CCreateVSTriggerDescriptor]");
CRC CCreateVSTrigger::_cOnUpdate = RegisterScriptAction<CCreateVSTrigger>(&CCreateVSTrigger::Update,
        CRC("CCreateVSTrigger::Update"));

CCreateVSTrigger::CCreateVSTrigger() {
    _cManualTrigger = CRC();
    _cKillers = CRC();
    _cTargets = CRC();
    _bKillersIsGroup = false;
    _bTargetsIsGroup = false;
    _iTargetValue = 0;
    _iCurrentValue = 0;
    _iUpdateCounter = 0;
    _fLastTimestamp = 0.0f;
}

bool CCreateVSTrigger::Setup() {
    if (!CFactionManager::Get().GetFaction(_cKillers))
        _bKillersIsGroup = true;
    if (!CFactionManager::Get().GetFaction(_cTargets))
        _bTargetsIsGroup = true;
    return true;
}

void CCreateVSTrigger::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
    CTrigger trueTrigger = CManualTrigger::CreateTrigger(true, true, CRC());
    CreateScriptAction(this, _cOnUpdate, CCondition(trueTrigger), 0.0f);
}

bool CCreateVSTrigger::Update() {
    if (--_iUpdateCounter > 0)
        return true;
    _iUpdateCounter = 30;
    float fLatestTimestamp = _fLastTimestamp;
    for (auto *pNode = CScoreManager::Get()._scoreActionList.GetFirst(); pNode; pNode = pNode->next) {
        CScoreAction *pAction = pNode->info;
        fLatestTimestamp = std::max(fLatestTimestamp, pAction->_fTime);
        if (pAction->_fTime > _fLastTimestamp && (pAction->_type == CScoreAction::KILL || pAction->_type == CScoreAction::INCAPACITATION) &&
                CoreInKillers(pAction->GetSourceCore()) && CoreInTargets(pAction->GetDestCore()))
            ++_iCurrentValue;
    }
    _fLastTimestamp = fLatestTimestamp;
    if (_iCurrentValue >= _iTargetValue)
        CManualTrigger::SetManualTrigger(_cManualTrigger, true, CRC());
    return true;
}

bool CCreateVSTrigger::CoreInKillers(CCore *pCore) {
    if (!pCore)
        return false;
    return _bKillersIsGroup ? CGroupManager::Get().GroupDefContainsCore(pCore, _cKillers) : pCore->_cFaction == _cKillers;
}

bool CCreateVSTrigger::CoreInTargets(CCore *pCore) {
    if (!pCore)
        return false;
    return _bTargetsIsGroup ? CGroupManager::Get().GroupDefContainsCore(pCore, _cTargets) : pCore->_cFaction == _cTargets;
}

void CCreateVSTrigger::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("ManualTrigger", sToken))
        _cManualTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("Killers", sToken))
        _cKillers = GetCRC(buf);
    else if (!str::CompareNoCase("Targets", sToken))
        _cTargets = GetCRC(buf);
    else if (!str::CompareNoCase("Value", sToken))
        _iTargetValue = GetInt(buf);
}

CScriptAction *CCreateVSTrigger::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CCreateVSTrigger::GetDebugName() const {
    return "CCreateVSTrigger";
}

}  // namespace fswth
