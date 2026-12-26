#include "fswth/script/behaviors/opfor_behaviors/pathing/CMoveAlongPath.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/threat/CAIThreatTracker.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CBusyTrigger.h"
#include "fswth/script/triggers/CLocatorTrigger.h"
#include "fswth/script/triggers/CThreatTrigger.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

#include <cstdio>
#include <cstring>

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CMoveAlongPath> g_CMoveAlongPath("[CMoveAlongPathDescriptor]");
[[maybe_unused]] static CRC crcOnSeeThreat = RegisterScriptAction<CMoveAlongPath>(&CMoveAlongPath::OnSeeThreat,
        CRC("CMoveAlongPath::OnSeeThreat"));
[[maybe_unused]] static CRC crcOnNextPoint = RegisterScriptAction<CMoveAlongPath>(&CMoveAlongPath::OnNextPoint,
        CRC("CMoveAlongPath::OnNextPoint"));
[[maybe_unused]] static CRC crcOnFinished = RegisterScriptAction<CMoveAlongPath>(&CMoveAlongPath::OnFinished,
        CRC("CMoveAlongPath::OnFinished"));
[[maybe_unused]] static CRC crcOnArrived = RegisterScriptAction<CMoveAlongPath>(&CMoveAlongPath::OnArrived,
        CRC("CMoveAlongPath::OnArrived"));
[[maybe_unused]] static CRC crcOnChange = RegisterScriptAction<CMoveAlongPath>(&CMoveAlongPath::OnChange,
        CRC("CMoveAlongPath::OnChange"));

CMoveAlongPath::CMoveAlongPath() {
    _index = 0;
    _max = 0;
    _pPath = nullptr;
    _pathName = CRC();
    _cReactionScript = CRC();
    _cFinishedScript = CRC();
    _cShootingType = CRC();
    _FinishedScriptID = ScriptID();
    _ReactionScriptID = ScriptID();
    _bWaitAndSee = false;
    _bLoop = false;
    _bReaction = false;
    _delay = 0.0f;
    _fireMode = 0;
    _runType = MOVE_WLK;
    std::strcpy(_sAnimation, "none");
    _bAnimated = false;
}

bool CMoveAlongPath::Setup() {
    COpforBehavior::Setup();
    _pPath = CScriptManager::Get().GetPath(_pathName);
    _index = -1;
    _max = _pPath->_kLocatorList.GetCount();
    if (const CScript *pScript = CScriptManager::Get().GetScript(_cReactionScript))
        _ReactionScriptID = pScript->_ID;
    if (const CScript *pScript = CScriptManager::Get().GetScript(_cFinishedScript))
        _FinishedScriptID = pScript->_ID;
    return true;
}

void CMoveAlongPath::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (!pStream)
        return;
    CNPCBehavior::LoadSave(pStream, pass);
    // A walk that has not started yet (-1) comes back as 255, as in the original.
    if (pass == LSP_SAVE)
        pStream->WriteBits(static_cast<uint8_t>(_index), 8);
    else if (pass == LSP_LOAD)
        _index = static_cast<int>(pStream->ReadBits(8));
}

void CMoveAlongPath::OnActivate(bool bActivated) {
    COpforBehavior::OnActivate(bActivated);
    if (!_pCore || !_pCore->GetHumanScript() || !_pCore->_pActor)
        return;
    _pCore->GetHumanScript()->KillAIActions();
    if (_pTargetCore && _pTargetCore->_pActor)
        _pCore->_pActor->_ThreatTracker.SetThreatLock(true, _pTargetCore);
    CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
    CreateScriptAction(this, crcOnNextPoint, !tBusy, 0.0f);
}

int CMoveAlongPath::increment() {
    if (++_index >= _max)
        _index = _bLoop ? 0 : -1;
    return _index;
}

bool CMoveAlongPath::OnNextPoint() {
    CHumanScript *pScript = _pCore->GetHumanScript();
    if (!pScript || !_pCore->_pActor || _pCore->_pActor->IsOut())
        return false;
    pScript->KillAIActions();
    KillScriptAction(this, crcOnSeeThreat, true);
    increment();
    if (_index < 0) {
        OnFinished();
        return false;
    }
    if (_delay > 0.0f)
        pScript->MoveAndPath(_pPath->GetLocator(_index), -1.0f, _runType,
                _runType == MOVE_RSH_SIGHT ? IDLE_STD_SIGHT : IDLE_STD, false);
    else
        pScript->MoveAndPath(_pPath, -1.0f, _runType, IDLE_STD_SIGHT, false, 0);
    CTrigger tLocator = CLocatorTrigger::CreateTrigger(_pPath->GetLocator(_delay > 0.0f ? _index : _max - 1), _pCore, 1.0f);
    if (_bReaction) {
        CTrigger tThreatTrigger = CThreatTrigger::CreateTrigger(_pCore);
        CreateScriptAction(this, crcOnSeeThreat, CCondition(tThreatTrigger), 0.0f);
    }
    CreateScriptAction(this, _delay > 0.0f ? crcOnArrived : crcOnFinished, CCondition(tLocator), 0.0f);
    return false;
}

bool CMoveAlongPath::OnArrived() {
    if (_index == _max)
        OnFinished();
    if (_bAnimated) {
        if (CAnimProp *pProp = CPropManager::Get().FindAnimProp(CRC(_sAnimation)))
            pProp->Activate(true);
        CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
        CreateScriptAction(this, crcOnNextPoint, !tBusy, 0.0f);
    }
    if (!_bWaitAndSee) {
        CTrigger tTimer = CTimerTrigger::CreateTrigger(_delay, false, true, false);
        CreateScriptAction(this, crcOnNextPoint, CCondition(tTimer), 0.0f);
    }
    if (!_bReaction) {
        CTrigger tThreatTrigger = CThreatTrigger::CreateTrigger(_pCore);
        CreateScriptAction(this, crcOnSeeThreat, CCondition(tThreatTrigger), 0.0f);
    }
    return false;
}

bool CMoveAlongPath::OnFinished() {
    if (_runType == MOVE_RSH_SIGHT && _pCore->GetHumanScript())
        _pCore->GetHumanScript()->KillAIActions();
    KillAllScriptActions(this);
    CTrigger tTimer = CTimerTrigger::CreateTrigger(1.0f, false, true, false);
    CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
    CreateScriptAction(this, crcOnChange, !tBusy || tTimer, 0.0f);
    return false;
}

bool CMoveAlongPath::OnChange() {
    if (_pCore->GetHumanScript())
        _pCore->GetHumanScript()->KillAIActions();
    ChangeBehavior(_FinishedScriptID);
    return false;
}

bool CMoveAlongPath::OnSeeThreat() {
    CHumanScript *pScript = _pCore->GetHumanScript();
    if (!pScript)
        return false;
    pScript->KillAIActions();
    if (_bReaction) {
        ChangeBehavior(_ReactionScriptID);
        return false;
    }
    if (_bWaitAndSee) {
        CTrigger tTimer = CTimerTrigger::CreateTrigger(_delay, false, true, false);
        CreateScriptAction(this, crcOnNextPoint, CCondition(tTimer), 0.0f);
    }
    const ZeroVector3 pos = CScriptManager::Get()._pLastExpression->GetCore()->_pActor->GetWorldPos();
    switch (_fireMode) {
    case 0:
        pScript->CoverFire(pos, false);
        break;
    case 1:
        pScript->CornerFire(pos, 0.0f, false, false, -1);
        break;
    case 2:
        pScript->LowCoverFire(pos, 0.0f, false, -1, false, false);
        break;
    case 3:
        pScript->SuppressiveFire(pos, true, 0.0f, -1, false, 0.0f, false);
        break;
    case 4:
        pScript->PointFire(pos, false, false, 0.0f, nullptr, -1, false, false);
        break;
    }
    return false;
}

int CMoveAlongPath::EnumFireType(const char *sFireType) {
    static const char *const s_Names[] = {"FINDCOVER", "CORNERFIRE", "LOWCOVER", "SUPPRESS", "POINTFIRE"};
    for (int i = 0; i < 5; ++i) {
        if (!str::CompareNoCase(sFireType, s_Names[i]))
            return i;
    }
    return 0;
}

TMovePosture CMoveAlongPath::EnumRunType(const char *sRunType) {
    if (!str::CompareNoCase(sRunType, "MOVE_WLK"))
        return MOVE_WLK;
    if (!str::CompareNoCase(sRunType, "MOVE_RUN"))
        return MOVE_RUN;
    if (!str::CompareNoCase(sRunType, "MOVE_RSH_SIGHT"))
        return MOVE_RSH_SIGHT;
    return !str::CompareNoCase(sRunType, "MOVE_RSH") ? MOVE_RSH : MOVE_WLK;
}

void CMoveAlongPath::ParseLine(const char *sToken, char *buf) {
    CNPCBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Target", sToken))
        _cTargetName = GetCRC(buf);
    if (!str::CompareNoCase("Path", sToken))
        _pathName = GetCRC(buf);
    else if (!str::CompareNoCase("TimeDelay", sToken))
        _delay = GetFloat(buf);
    else if (!str::CompareNoCase("WaitAndSee", sToken))
        _bWaitAndSee = GetInt(buf) != 0;
    else if (!str::CompareNoCase("Loop", sToken))
        _bLoop = GetInt(buf) != 0;
    if (!str::CompareNoCase("FireMode", sToken))
        _fireMode = EnumFireType(GetString(buf));
    if (!str::CompareNoCase("RunType", sToken))
        _runType = EnumRunType(GetString(buf));
    else if (!str::CompareNoCase("Reaction", sToken))
        _bReaction = GetInt(buf) != 0;
    else if (!str::CompareNoCase("IsAnimated", sToken))
        _bAnimated = GetInt(buf) != 0;
    if (!str::CompareNoCase("NewScript", sToken))
        _cReactionScript = GetCRC(buf);
    if (!str::CompareNoCase("FinishedScript", sToken))
        _cFinishedScript = GetCRC(buf);
    else if (!str::CompareNoCase("Animation", sToken))
        std::snprintf(_sAnimation, sizeof(_sAnimation), "%s", GetString(buf));
}

CScriptAction *CMoveAlongPath::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

bool CMoveAlongPath::OnFire() {
    UNPORTED_RETURN("CMoveAlongPath::OnFire", bool);  // inlined
}

const char *CMoveAlongPath::GetDebugName() const {
    return "CMoveAlongPath";
}

}  // namespace fswth
