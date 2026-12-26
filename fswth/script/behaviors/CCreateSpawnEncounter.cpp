#include "fswth/script/behaviors/CCreateSpawnEncounter.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCreateSpawnEncounter> g_CCreateSpawnEncounter("[CCreateSpawnEncounterDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CCreateSpawnEncounter>(&CCreateSpawnEncounter::OnStart, CRC("CCreateSpawnEncounter::OnStart"));

CCreateSpawnEncounter::CCreateSpawnEncounter() {
    _cGroupName = CRC();
    _bInfinite = false;
    _iPriority = 0;
    _iMaxValue = 0;
    _iMinValue = 0;
    _bAutoSpawnOff = false;
    _fDelay = 0.0f;
    _cOnOffTrigger = CRC();
    _iPoolSize = -1;
    _cPoolAtZeroTrig = CRC();
}

bool CCreateSpawnEncounter::Setup() {
    return true;
}

void CCreateSpawnEncounter::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CCreateSpawnEncounter::OnStart() {
    const TDifficulty difficulty = CRulesManager::Get()._Difficulty;
    if (!_bEasy && difficulty == DIFFICULTY_EASY)
        return false;
    if (!_bHard && (difficulty == DIFFICULTY_HARD || difficulty == DIFFICULTY_IRON))
        return false;
    CSpawnManager::Get().ActivateEncounter(id);
    return false;
}

void CCreateSpawnEncounter::PostParse() {
    CSpawnManager &spawns = CSpawnManager::Get();
    spawns.AddEncounter(id, _cGroupName, _bInfinite, _nodeList, _iPriority, _iMaxValue, _iMinValue, _fDelay,
            _bAutoSpawnOff, _cOnOffTrigger, _iPoolSize, _cPoolAtZeroTrig);
    if (_ActivateOnStartup && !_bUseTrigger)
        spawns._preactivateList.Append(id);
}

void CCreateSpawnEncounter::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Group", sToken))
        _cGroupName = GetCRC(buf);
    else if (!str::CompareNoCase("GenericString", sToken))
        _nodeList.Append(GetCRC(buf));
    else if (!str::CompareNoCase("Priority", sToken))
        _iPriority = GetInt(buf);
    else if (!str::CompareNoCase("MaxValue", sToken))
        _iMaxValue = GetInt(buf);
    else if (!str::CompareNoCase("MinValue", sToken))
        _iMinValue = GetInt(buf);
    else if (!str::CompareNoCase("Delay", sToken))
        _fDelay = GetFloat(buf);
    else if (!str::CompareNoCase("Infinite", sToken))
        _bInfinite = GetInt(buf) == 1;
    else if (!str::CompareNoCase("AutoSpawnOff", sToken))
        _bAutoSpawnOff = GetInt(buf) == 1;
    else if (!str::CompareNoCase("AreaActivator", sToken))
        _cOnOffTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("PoolSize", sToken))
        _iPoolSize = GetInt(buf);
    else if (!str::CompareNoCase("PoolAtZeroTrigger", sToken))
        _cPoolAtZeroTrig = GetCRC(buf);
}

CScriptAction *CCreateSpawnEncounter::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

CRC CCreateSpawnEncounter::GetGroupName() {
    return _cGroupName;  // inlined
}

const ZeroList<CRC> &CCreateSpawnEncounter::GetNodeList() {
    return _nodeList;  // inlined
}

const char *CCreateSpawnEncounter::GetDebugName() const {
    return "CCreateSpawnEncounter";
}

}  // namespace fswth
