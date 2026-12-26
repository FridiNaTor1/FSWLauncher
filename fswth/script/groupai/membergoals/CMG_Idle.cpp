#include "fswth/script/groupai/membergoals/CMG_Idle.h"

#include "fswth/ai/actors/CAISquad.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/groupai/membergoals/CMG_IdleDespawn.h"
#include "fswth/script/groupai/membergoals/CMG_IdleWander.h"
#include "fswth/script/groupai/membergoals/MemberGoalParts.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

using namespace membergoal;

// From where he stands he can fire at the place he is to watch: he stays.
static bool WatchLocator(CMemberSoldier *pMember, const CLocator *pLocator) {
    if (!pMember->PositionIsFiringPos(pMember->_pActor->GetEyePos(false, false), pLocator->_position))
        return false;
    CTrigger wait = CTimerTrigger::CreateTrigger(3.0f, false, true, false);
    UpdateGoalOnNewThreat(pMember);
    UpdateGoalWhen(pMember, wait, 0.0f);
    UpdateGoalOnEnemyClose(pMember);
    UpdateGoalOnGrenade(pMember);
    return true;
}

CMG_Idle::CMG_Idle() {}

CMG_Idle::~CMG_Idle() {}

void CMG_Idle::Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) {
    _pMember = pMember;
    _pParent = pParent;
    CMemberGoal *pGoal;
    if (order._cIdle == CRC("HostileLoc_Rand"))
        pGoal = new CMG_IdleHostileLoc_Rand;
    else if (order._cIdle == CRC("HostileLoc"))
        pGoal = new CMG_IdleHostileLoc;
    else if (order._cIdle == CRC("Follow"))
        pGoal = new CMG_IdleFollow;
    else if (order._cIdle == CRC("Wander") || order._cIdle == CRC("Wander_Run"))
        pGoal = new CMG_IdleWander;
    else if (order._cIdle == CRC("Patrol") || order._cIdle == CRC("Patrol_Run"))
        pGoal = new CMG_IdlePatrol;
    else if (order._cIdle == CRC("Despawn"))
        pGoal = new CMG_IdleDespawn;
    else
        pGoal = new CMG_IdleNone;
    pGoal->Initialize(pMember, pParent, order);
    _childGoals.Append(pGoal);
}

CMG_IdleHostileLoc::CMG_IdleHostileLoc() {}

CMG_IdleHostileLoc::~CMG_IdleHostileLoc() {}

float CMG_IdleHostileLoc::Relevance(CMemberStatus &status) {
    return 1.0f;
}

void CMG_IdleHostileLoc::Execute() {
    KillActions(_pMember);
    CPath *pPath = GetOrderPath(_pMember);
    CLocator *pLocator = CScriptManager::Get().GetLocator(_pMember->GetCurrentOrder()._hostileLocator);
    if (!pLocator || WatchLocator(_pMember, pLocator))
        return;
    if (!pPath) {
        _pMember->SeekCoverFromPosition(pLocator->_position, SEARCH_NEUTRAL, true, true, false, false);
    } else {
        CLocator *pPoint = _pMember->GetClosestFiringPosition(pPath, pLocator->_position);
        const ZeroVector3 vPos = pPoint ? ZeroVector3(pPoint->_position) : _pMember->_pActor->GetFeetPos();
        QueuePath(_pMember, vPos, FlatDirection(vPos, pLocator->_position), MOVE_RUN, IDLE_KNL);
        ReportMovement(_pMember, vPos);
    }
    UpdateGoalWhenDone(_pMember, 1.0f);
    UpdateGoalOnNewThreat(_pMember);
    UpdateGoalOnGrenade(_pMember);
    UpdateGoalOnEnemyClose(_pMember);
}

CMG_IdleHostileLoc_Rand::CMG_IdleHostileLoc_Rand() {}

CMG_IdleHostileLoc_Rand::~CMG_IdleHostileLoc_Rand() {}

float CMG_IdleHostileLoc_Rand::Relevance(CMemberStatus &status) {
    return 1.0f;
}

void CMG_IdleHostileLoc_Rand::Execute() {
    KillActions(_pMember);
    CPath *pPath = GetOrderPath(_pMember);
    CLocator *pLocator = CScriptManager::Get().GetLocator(_pMember->GetCurrentOrder()._hostileLocator);
    if (!pLocator || WatchLocator(_pMember, pLocator))
        return;
    if (!pPath) {
        _pMember->SeekCoverFromPosition(pLocator->_position, SEARCH_NEUTRAL, true, true, false, false);
    } else {
        CLocator *pPoint = _pMember->GetRandomFiringPosition(pPath, pLocator->_position);
        for (int i = 0; i < pPath->_kLocatorList.count && !pPoint; i++)
            if (_pMember->PositionClear(pPath->GetLocator(i)->_position))
                pPoint = pPath->GetLocator(i);
        const ZeroVector3 vPos = pPoint ? ZeroVector3(pPoint->_position) : _pMember->_pActor->GetFeetPos();
        QueuePath(_pMember, vPos, FlatDirection(vPos, pLocator->_position), MOVE_RUN, IDLE_KNL);
        ReportMovement(_pMember, vPos);
    }
    UpdateGoalWhenDone(_pMember, 1.0f);
    UpdateGoalOnNewThreat(_pMember);
    UpdateGoalOnGrenade(_pMember);
    UpdateGoalOnEnemyClose(_pMember);
}

CMG_IdlePatrol::CMG_IdlePatrol() {
    _bRun = false;
}

CMG_IdlePatrol::~CMG_IdlePatrol() {}

float CMG_IdlePatrol::Relevance(CMemberStatus &status) {
    return 1.0f;
}

void CMG_IdlePatrol::Execute() {
    CPath *pPath = CScriptManager::Get().GetPath(_pMember->GetCurrentOrder()._cIdlePath);
    if (!pPath)
        return;
    int iNode = _pMember->GetPathNodeByPosition(pPath, 20.0f);
    if (iNode == -1) {
        iNode = _pMember->FindClosestPathPoint(pPath, _pMember->GetPosition(), 2);
        if (iNode == -1)
            iNode = 0;
    }
    iNode++;
    if (iNode >= pPath->_kLocatorList.count)
        iNode = 0;
    const CLocator *pLocator = pPath->GetLocator(iNode);
    if (!pLocator)
        return;
    if (!_pMember->PositionClear(pLocator->_position)) {
        UpdateGoalAfter(_pMember, 2.0f);
        return;
    }
    KillActions(_pMember);
    QueuePath(_pMember, pLocator->_position, pLocator->_direction, _bRun ? MOVE_RUN : MOVE_WLK, IDLE_STD);
    UpdateGoalWhenDone(_pMember, 1.0f);
    UpdateGoalOnNewThreat(_pMember);
    UpdateGoalOnGrenade(_pMember);
    UpdateGoalOnEnemyClose(_pMember);
    ReportMovement(_pMember, pLocator->_position);
}

void CMG_IdlePatrol::Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) {
    _pMember = pMember;
    _pParent = pParent;
    if (order._cIdle == CRC("Patrol_Run"))
        _bRun = true;
}

CMG_IdleNone::CMG_IdleNone() {}

CMG_IdleNone::~CMG_IdleNone() {}

float CMG_IdleNone::Relevance(CMemberStatus &status) {
    return 1.0f;
}

void CMG_IdleNone::Execute() {
    KillActions(_pMember);
    UpdateGoalOnNewThreat(_pMember);
    UpdateGoalOnFlanked(_pMember);
    UpdateGoalOnGrenade(_pMember);
    UpdateGoalOnEnemyClose(_pMember);
    UpdateGoalAfter(_pMember, 4.0f);
}

CMG_IdleFollow::CMG_IdleFollow() {}

CMG_IdleFollow::~CMG_IdleFollow() {}

float CMG_IdleFollow::Relevance(CMemberStatus &status) {
    return 1.0f;
}

void CMG_IdleFollow::Execute() {
    CCore *pTarget = CSpawnManager::Get().GetCore(_pMember->GetCurrentOrder()._cTargetSoldier);
    CCore *pCore = _pMember->GetCore();
    if (!pCore || !pCore->_pActor || !pCore->_pActor->GetSoldierPtr() || !pTarget || !pTarget->_pActor ||
            !pTarget->_pActor->GetSoldierPtr())
        return;
    KillActions(_pMember);
    CAISoldier *pSoldier = pCore->_pActor->GetSoldierPtr();
    if (pTarget->_pActor->GetSoldierPtr()->GetFeetPos().DistanceXZ(pSoldier->GetFeetPos()) > 10.0f) {
        ZeroVector3 vThreatPos = pSoldier->GetEyePos(false, false);
        CAIThreatTracker &tracker = pSoldier->_ThreatTracker;
        if (tracker.ChooseThreat() && !tracker.ChooseThreat()->_pActor->_pActor) {
            // An enemy without a body has no position to look up: the original follows the empty pointer
            vThreatPos = tracker.ChooseThreat()->_Pos;
        } else if (CAIThreat *pThreat = tracker.ForceChooseThreat()) {
            vThreatPos = pThreat->_pActor->_pActor->GetEyePos(false, false);
        } else {
            // The last man on the map, friend or enemy; the distance is never compared with the one before
            for (auto *pNode = CSpawnManager::Get()._aiActorList.first; pNode; pNode = pNode->next) {
                CAIActor *pActor = pNode->info;
                if (!pActor->IsOut() && Distance(pSoldier->GetWorldPos(), pActor->GetWorldPos()) < 9999.0f)
                    vThreatPos = pActor->GetEyePos(false, false);
            }
        }
        ZeroVector3 vTargetPos = pTarget->_pActor->GetSoldierPtr()->GetFeetPos();
        CAISoldierTakeCoverActionSetup setup(pSoldier, CAITakeCoverSearchShape(10.0f), false, &vTargetPos, nullptr,
                COVER_EITHER, false, false, true, nullptr, nullptr, false, false, &vThreatPos, SEARCH_NEUTRAL, false,
                0.0f, 0);
        setup._SearchType = SEARCH_CLOSEST;
        setup._iCustomSearchFlags = 2;
        CAIActionHandle coverActionH = Alloc<CAISoldierTakeCoverAction>(setup);
        pSoldier->QueueAction(coverActionH, AQT_DEFAULT, nullptr, false);
        if (CAIAction *pAction = CAIResourceManager::Get().GetActionPtrFromHandle(coverActionH)) {
            const ZeroVector3 &vCoverPos = static_cast<CAISoldierTakeCoverAction *>(pAction)->_CoverPos;
            if (CAISquad *pSquad = pSoldier->GetSquad()) {
                pSquad->RemoveDestination(pSoldier);
                pSquad->AddDestination(pSoldier, vCoverPos);
                pSoldier->_bMoving = 1;
            }
            if (CGroup *pGroup = pSoldier->_pCore->_pCurrentGroup)
                pGroup->_Blackboard.ReportMovement(pSoldier->_pCore, vCoverPos);
            UpdateGoalWhenDone(_pMember, 1.0f);
        } else {
            UpdateGoalAfter(_pMember, 3.0f);
        }
    } else {
        UpdateGoalAfter(_pMember, 3.0f);
    }
    UpdateGoalOnNewThreat(_pMember);
    UpdateGoalOnFlanked(_pMember);
    UpdateGoalOnGrenade(_pMember);
    UpdateGoalOnEnemyClose(_pMember);
}

}  // namespace fswth
