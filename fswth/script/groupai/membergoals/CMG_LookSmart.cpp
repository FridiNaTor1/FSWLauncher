#include "fswth/script/groupai/membergoals/CMG_LookSmart.h"

#include "fswth/script/groupai/membergoals/MemberGoalParts.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

using namespace membergoal;

CMG_LookSmart::CMG_LookSmart() {}

CMG_LookSmart::~CMG_LookSmart() {}

void CMG_LookSmart::Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) {
    _pParent = pParent;
    _pMember = pMember;
    const auto Add = [&](CMemberGoal *pGoal) {
        pGoal->Initialize(pMember, pParent, order);
        _childGoals.Append(pGoal);
    };
    Add(new CMG_LookSmart_Crowding);
    Add(new CMG_LookSmart_LDR);
}

CMG_LookSmart_LDR::CMG_LookSmart_LDR() {
    // Unset in the original
    _pTarget = nullptr;
}

CMG_LookSmart_LDR::~CMG_LookSmart_LDR() {}

float CMG_LookSmart_LDR::Relevance(CMemberStatus &status) {
    const ZeroVector3 vMyPos = _pMember->_pActor->GetFeetPos();
    for (auto *pNode = CSpawnManager::Get()._aiActorList.first; pNode; pNode = pNode->next) {
        CAIActor *pActor = pNode->info;
        if (!pActor->IsOut() && pActor->IsHostileTo(*_pMember->_pActor) &&
                CRulesManager::Get().WithinShortRange(pActor->GetFeetPos(), vMyPos)) {
            _pTarget = pActor->_pCore;
            return 1.0f;
        }
    }
    return 0.0f;
}

void CMG_LookSmart_LDR::Execute() {
    KillActions(_pMember);
    ZeroVector3 vTargetPos = _pTarget->_pActor->GetWorldPos();
    ZeroVector3 vMyPos = _pMember->GetSoldierPtr()->GetFeetPos();
    CAISoldierTakeCoverActionSetup setup(_pMember->GetSoldierPtr(), CAITakeCoverSearchShape(20.0f), false, &vMyPos,
            nullptr, COVER_EITHER, false, false, false, nullptr, nullptr, false, false, &vTargetPos, SEARCH_RETREAT, true,
            5.0f, 2);
    CAIActionHandle coverActionH = Alloc<CAISoldierTakeCoverAction>(setup);
    if (CAIResourceManager::Get().GetActionPtrFromHandle(coverActionH)) {
        _pMember->GetSoldierPtr()->QueueAction(coverActionH, AQT_DEFAULT, nullptr, false);
    } else {
        KillActions(_pMember);
        _pMember->SeekCoverFromPosition(vTargetPos, SEARCH_NEUTRAL, false, false, false, false);
    }
    UpdateGoalWhenDone(_pMember, 1.0f);
}

CMG_LookSmart_Crowding::CMG_LookSmart_Crowding() {}

CMG_LookSmart_Crowding::~CMG_LookSmart_Crowding() {}

float CMG_LookSmart_Crowding::Relevance(CMemberStatus &status) {
    if (!_pMember->GetGroup())
        return 0.0f;
    for (auto *pNode = CSpawnManager::Get()._aiActorList.first; pNode; pNode = pNode->next) {
        // Of two men on one spot the one with the lower name goes away
        CAISoldier *pOther = pNode->info->GetSoldierPtr();
        if (!pOther || pOther->IsOut() || pOther->_Label <= _pMember->_pActor->GetSoldierPtr()->_Label ||
                pOther->_bMoving || _pMember->_pActor->GetFeetPos().DistanceXZ(pOther->GetFeetPos()) >= 0.5f)
            continue;
        if (CPath *pPath = GetOrderPath(_pMember)) {
            const CLocator *pBest = nullptr;
            float fBest = 1000.0f;
            for (int i = 0; i < pPath->_kLocatorList.count; i++) {
                const CLocator *pLocator = pPath->GetLocator(i);
                const float fDistance = pLocator->_position.DistanceXZ(_pMember->GetPosition());
                if (_pMember->PositionClean(pLocator->_position) && _pMember->PositionClear(pLocator->_position) &&
                        (fDistance < fBest || !pBest) && fDistance > 1.0f) {
                    pBest = pLocator;
                    fBest = fDistance;
                }
            }
            if (!pBest)
                continue;
            _vCurrentDestination = pBest->_position;
            _vFinalDir = FlatDirection(_pMember->GetPosition(), _vCurrentDestination);
            return 1.0f;
        }
        ZeroVector3 vAhead = _pMember->_pActor->GetEyePos(false, false), vFacing;
        _pMember->GetSoldierPtr()->GetCurrFacing(&vFacing);
        vAhead = vFacing * 5.0f + vAhead;
        CAISoldierTakeCoverActionSetup setup(_pMember->GetSoldierPtr(), _pMember->GetCoverSearchShape(false, false),
                true, nullptr, nullptr, COVER_EITHER, false, false, false, nullptr, nullptr, false, false, &vAhead,
                SEARCH_NEUTRAL, true, 0.0f, 0);
        setup._MinRadius = 1.0f;
        setup._iCustomSearchFlags = 3;
        if (FindCover(setup, _vCurrentDestination)) {
            _vFinalDir = FlatDirection(_vCurrentDestination, _pMember->_pActor->GetFeetPos());
            return 1.0f;
        }
    }
    return 0.0f;
}

void CMG_LookSmart_Crowding::Execute() {
    KillActions(_pMember);
    QueuePath(_pMember, _vCurrentDestination, _vFinalDir, MOVE_RUN, IDLE_KNL);
    ReportMovement(_pMember, _vCurrentDestination);
    UpdateGoalWhenDone(_pMember, 0.0f);
}

float CMG_LookSmart_AirStrike::Relevance(CMemberStatus &status) {
    // (nothing in the original creates this goal)
    CPath *pPath = _pMember->PositionInAirStrike(_pMember->_pActor->GetFeetPos()) ? GetOrderPath(_pMember) : nullptr;
    if (!pPath)
        return 0.0f;
    bool bFound = false;
    float fFarthest = 0.0f;
    for (int i = 0; i < pPath->_kLocatorList.count; i++) {
        const ZeroVector3 vPos = pPath->GetLocator(i)->_position;
        const float fDistance = vPos.DistanceXZ(_pMember->_pActor->GetFeetPos());
        if (!_pMember->PositionInAirStrike(vPos) && _pMember->PositionClear(vPos) &&
                (fDistance > fFarthest || !bFound)) {
            _vCurrentDestination = vPos;
            fFarthest = fDistance;
            bFound = true;
            _vFinalDir = FlatDirection(vPos, _pMember->_pActor->GetFeetPos());
        }
    }
    return bFound ? 1.0f : 0.0f;
}

void CMG_LookSmart_AirStrike::Execute() {
    KillActions(_pMember);
    QueuePath(_pMember, _vCurrentDestination, _vFinalDir, MOVE_RUN, IDLE_KNL);
    UpdateGoalWhenDone(_pMember, 0.0f);
    UpdateGoalOnEnemyClose(_pMember);
    ReportMovement(_pMember, _vCurrentDestination);
}

CMG_LookSmart_AirStrike::CMG_LookSmart_AirStrike() {

}

}  // namespace fswth
