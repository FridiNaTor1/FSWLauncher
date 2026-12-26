#pragma once
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actions/CAISoldierUseCoverAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/ai/threat/CAIThreatTracker.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/script/CGroupBlackboard.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/groupmembers/CMemberSoldier.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/spawning/cores/CCore.h"

// What the goals of a group member have in common; the original has these steps written out in every goal.
namespace fswth::membergoal {

template <class Action, class Setup>
CAIActionHandle Alloc(Setup &setup) {
    return CAIResourceManager::Get().AllocAction(static_cast<Action *>(nullptr), &setup);
}

inline void KillActions(CMemberSoldier *pMember) {
    if (pMember->_pActor)
        pMember->_pActor->KillActions(true, nullptr, false, false, AER_ABORTED);
}

// The goals are weighed again when the condition comes true.
inline void UpdateGoalWhen(CMemberSoldier *pMember, const CCondition &condition, float fDelay) {
    CreateScriptAction(pMember, CMemberSoldier::crcUpdateGoal, condition, fDelay);
}

inline void UpdateGoalWhenDone(CMemberSoldier *pMember, float fDelay) {
    UpdateGoalWhen(pMember, !pMember->_tBusy, fDelay);
}

inline void UpdateGoalAfter(CMemberSoldier *pMember, float fTime) {
    CTrigger wait = CTimerTrigger::CreateTrigger(fTime, false, true, false);
    UpdateGoalWhen(pMember, wait, 0.0f);
}

inline void UpdateGoalOnNewThreat(CMemberSoldier *pMember) {
    if (!pMember->_pActor->_ThreatTracker.ForceChooseThreat())
        UpdateGoalWhen(pMember, pMember->_tThreat, 0.0f);
}

inline void UpdateGoalOnFlanked(CMemberSoldier *pMember) {
    UpdateGoalWhen(pMember, pMember->_tFlanked, pMember->_fFlankedReactionDelay);
}

inline void UpdateGoalOnGrenade(CMemberSoldier *pMember) {
    if (pMember->_memberStatus._bCanReactToGrenades)
        UpdateGoalWhen(pMember, pMember->_tGrenadeDetected, pMember->_fGrenadeReactionDelay);
}

inline void UpdateGoalOnEnemyClose(CMemberSoldier *pMember) {
    UpdateGoalWhen(pMember, pMember->_tEnemyProximity, 0.0f);
}

inline void QueuePath(CMemberSoldier *pMember, const ZeroVector3 &vTarget, const ZeroVector3 &vFinalDir,
        TMovePosture posture, TIdlePosture finalPosture) {
    CAISoldierPathActionSetup setup(static_cast<CAISoldier &>(*pMember->_pActor), vTarget, vFinalDir, posture,
            finalPosture, false, nullptr, nullptr, false, false, false, false, false, false, nullptr, 0.0f);
    CAIActionHandle actionH = Alloc<CAISoldierPathAction>(setup);
    pMember->_pActor->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
}

// Tells the group where the man goes, so that nobody else picks the place.
inline void ReportMovement(CMemberSoldier *pMember, const ZeroVector3 &vDestination) {
    if (CGroup *pGroup = pMember->GetGroup())
        pGroup->_Blackboard.ReportMovement(pMember->GetCore(), vDestination);
}

// The cover position a take cover action finds; the action itself is never queued.
inline bool FindCover(CAISoldierTakeCoverActionSetup &setup, ZeroVector3 &vCoverPosOut) {
    CAIActionHandle coverActionH = Alloc<CAISoldierTakeCoverAction>(setup);
    const CAIAction *pAction = CAIResourceManager::Get().GetActionPtrFromHandle(coverActionH);
    if (!pAction)
        return false;
    vCoverPosOut = static_cast<const CAISoldierTakeCoverAction *>(pAction)->_CoverPos;
    return true;
}

inline CPath *GetOrderPath(CMemberSoldier *pMember) {
    return CScriptManager::Get().GetPath(pMember->GetCurrentOrder()._crcPath);
}

inline ZeroVector3 FlatDirection(const ZeroVector3 &vFrom, const ZeroVector3 &vTo) {
    ZeroVector3 vDir = vTo - vFrom;
    vDir.y = 0.0f;
    vDir.Normalize();
    return vDir;
}

// The enemy the man knows of, nullptr when it is gone.
inline CAIActor *GetThreatActor(CMemberSoldier *pMember) {
    CAIThreat *pThreat = pMember->_pActor->_ThreatTracker.ForceChooseThreat();
    return pThreat ? pThreat->_pActor->_pActor : nullptr;
}

// The enemy is worth going round: a soldier who has full cover against the man.
inline CAISoldier *GetCoveredThreat(CMemberSoldier *pMember) {
    CAIActor *pThreatActor = GetThreatActor(pMember);
    CAISoldier *pEnemy = pThreatActor ? pThreatActor->GetSoldierPtr() : nullptr;
    if (!pEnemy)
        return nullptr;
    const TCoverage coverage = CRulesManager::Get().GetCoverageByPos(pEnemy->GetWorldPos(),
            pMember->_pActor->GetEyePos(false, false), pEnemy, nullptr, false, false);
    return coverage == COVERAGE_FULL ? pEnemy : nullptr;
}

inline bool CanFireAt(CMemberSoldier *pMember, CAIActor *pTarget) {
    return pMember->PositionIsFiringPos(pMember->_pActor->GetEyePos(false, false), pTarget->GetEyePos(false, false));
}

}  // namespace fswth::membergoal
