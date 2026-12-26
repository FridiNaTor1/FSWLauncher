#include "fswth/script/behaviors/opfor_behaviors/moving/CMoveAndFire.h"

#include <cmath>

#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/strings.h"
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
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include <cmath>

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CMoveAndFire> g_CMoveAndFire("[CMoveAndFireDescriptor]");
[[maybe_unused]] static CRC crcOnSeeThreat = RegisterScriptAction<CMoveAndFire>(&CMoveAndFire::OnSeeThreat,
        CRC("CMoveAndFire::OnSeeThreat"));
[[maybe_unused]] static CRC crcOnMoving = RegisterScriptAction<CMoveAndFire>(&CMoveAndFire::OnMoving,
        CRC("CMoveAndFire::OnMoving"));
[[maybe_unused]] static CRC crcOnArrived = RegisterScriptAction<CMoveAndFire>(&CMoveAndFire::OnArrived,
        CRC("CMoveAndFire::OnArrived"));
[[maybe_unused]] static CRC crcOnChange = RegisterScriptAction<CMoveAndFire>(&CMoveAndFire::OnChange,
        CRC("CMoveAndFire::OnChange"));

CMoveAndFire::CMoveAndFire() {
    _pLocator = nullptr;
    _LocatorName = CRC();
    _cReactionScript = CRC();
    _cFinishedScript = CRC();
    _bReaction = false;
    _runType = MOVE_WLK;
    _sSideShootPosture = CRC();
    _bSideShoot = false;
    _fRunDist = 0.0f;
}

bool CMoveAndFire::Setup() {
    COpforBehavior::Setup();
    _pLocator = CScriptManager::Get().GetLocator(_LocatorName);
    if (const CScript *pScript = CScriptManager::Get().GetScript(_cReactionScript))
        _ReactionScriptID = pScript->_ID;
    if (const CScript *pScript = CScriptManager::Get().GetScript(_cFinishedScript))
        _FinishedScriptID = pScript->_ID;
    return true;
}

void CMoveAndFire::OnActivate(bool bActivated) {
    COpforBehavior::OnActivate(bActivated);
    if (!_pCore)
        return;
    CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
    CreateScriptAction(this, crcOnMoving, !tBusy, 0.0f);
    if (_pTargetCore && _pTargetCore->_pActor)
        _pCore->_pActor->_ThreatTracker.SetThreatLock(true, _pTargetCore);
    if (_bReaction) {
        const CTrigger tThreatTrigger = CThreatTrigger::CreateTrigger(_pCore);
        CreateScriptAction(this, crcOnSeeThreat, CCondition(tThreatTrigger), 0.0f);
    }
}

bool CMoveAndFire::OnMoving() {
    CHumanScript *pScript = _pCore->GetHumanScript();
    if (!pScript || pScript->_pActor->IsOut())
        return false;
    pScript->_pActor->KillActions(true, nullptr, false, false, AER_ABORTED);
    if (!_bSideShoot) {
        pScript->MoveAndPath(_pLocator, -1.0f, _runType, _runType == MOVE_RSH_SIGHT ? IDLE_STD_SIGHT : IDLE_STD, false);
    } else {
        // One turn of the side step animation after the other until the way is covered.
        const ZeroVector3 vTravel = _pLocator->_position - pScript->GetPosition();
        pScript->SetInitialOrientation(vTravel);
        const float fTotalDist = std::sqrt(vTravel.x * vTravel.x + vTravel.y * vTravel.y + vTravel.z * vTravel.z);
        _pCore->GetSoldier()->_bSideShooting = true;
        for (float i = 0.0f; fTotalDist > i; i += _fRunDist)
            _pCore->_pActor->GetSoldierPtr()->_pSoldier->QueueCustomAnim(_sSideShootPosture, nullptr, IDLE_STD, IDLE_STD,
                    false, false, nullptr);
    }
    const CTrigger tLocator = CLocatorTrigger::CreateTrigger(_pLocator, _pCore, 1.0f);
    CreateScriptAction(this, crcOnArrived, CCondition(tLocator), 0.0f);
    return false;
}

bool CMoveAndFire::OnArrived() {
    if (_runType == MOVE_RSH_SIGHT) {
        const CHumanScript *pScript = _pCore->GetHumanScript();
        if (pScript && pScript->_pActor)
            pScript->_pActor->KillActions(true, nullptr, false, false, AER_ABORTED);
    }
    KillAllScriptActions(this);
    CTrigger tBusy = CBusyTrigger::CreateTrigger(_pCore, true);
    const CTrigger tTimer = CTimerTrigger::CreateTrigger(1.0f, false, true, false);
    CreateScriptAction(this, crcOnChange, !tBusy || tTimer, 0.0f);
    return false;
}

bool CMoveAndFire::OnChange() {
    if (_pCore->_pActor && !ChangeBehavior(_FinishedScriptID) && _bSideShoot)
        CSpawnManager::Get().DespawnCore(_pCore);
    return false;
}

bool CMoveAndFire::OnSeeThreat() {
    ChangeBehavior(_ReactionScriptID);
    return false;
}

TMovePosture CMoveAndFire::EnumRunType(const char *sRunType) {
    if (!str::CompareNoCase(sRunType, "MOVE_WLK"))
        return MOVE_WLK;
    if (!str::CompareNoCase(sRunType, "MOVE_WLK_TAGGED"))
        return MOVE_WLK_TAGGED;
    if (!str::CompareNoCase(sRunType, "MOVE_RUN"))
        return MOVE_RUN;
    if (!str::CompareNoCase(sRunType, "MOVE_RSH_SIGHT"))
        return MOVE_RSH_SIGHT;
    if (!str::CompareNoCase(sRunType, "MOVE_RSH"))
        return MOVE_RSH;
    static const struct {
        const char *pszName;
        const char *pszAnim;
        float fDist;
    } kSideSteps[] = {
            {"FAST_N-GAGE_LEFT", "sld_runCoverFire_fast_W", 3.12725f},
            {"FAST_N-GAGE_RIGHT", "sld_runCoverFire_fast_E", 3.12725f},
            {"SLOW_N-GAGE_LEFT", "sld_runCoverFire_slow_W", 1.55395f},
            {"SLOW_N-GAGE_RIGHT", "sld_runCoverFire_slow_E", 1.50997f},
    };
    for (const auto &kStep : kSideSteps) {
        if (!str::CompareNoCase(sRunType, kStep.pszName)) {
            _sSideShootPosture = CRC(kStep.pszAnim);
            _bSideShoot = true;
            _fRunDist = kStep.fDist;
            break;
        }
    }
    return MOVE_WLK;
}

void CMoveAndFire::ParseLine(const char *sToken, char *buf) {
    CNPCBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Target", sToken))
        _cTargetName = GetCRC(buf);
    if (!str::CompareNoCase("Locator", sToken))
        _LocatorName = GetCRC(buf);
    if (!str::CompareNoCase("RunType", sToken))
        _runType = EnumRunType(GetString(buf));
    else if (!str::CompareNoCase("Reaction", sToken))
        _bReaction = GetInt(buf) == 1;
    if (!str::CompareNoCase("RScript", sToken))
        _cReactionScript = GetCRC(buf);
    if (!str::CompareNoCase("FinishedScript", sToken))
        _cFinishedScript = GetCRC(buf);
}

CScriptAction *CMoveAndFire::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

bool CMoveAndFire::OnFire() {
    UNPORTED_RETURN("CMoveAndFire::OnFire", bool);  // inlined
}

bool CMoveAndFire::OnFinished() {
    UNPORTED_RETURN("CMoveAndFire::OnFinished", bool);  // inlined
}

}  // namespace fswth
