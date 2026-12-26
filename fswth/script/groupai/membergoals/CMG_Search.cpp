#include "fswth/script/groupai/membergoals/CMG_Search.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/script/groupai/membergoals/MemberGoalParts.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

using namespace membergoal;

CMG_Search::CMG_Search() {}

CMG_Search::~CMG_Search() {}

void CMG_Search::Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) {
    _pMember = pMember;
    _pParent = pParent;
    if (order._cSearch != CRC("AimAtLast"))
        return;
    const auto Add = [&](CMemberGoal *pGoal) {
        pGoal->Initialize(pMember, pParent, order);
        _childGoals.Append(pGoal);
    };
    Add(new CMG_SearchFactionThreat);
    Add(new CMG_SearchAimAtLast);
}

CMG_SearchAimAtLast::CMG_SearchAimAtLast() {
    _bFiringPosition = false;
}

CMG_SearchAimAtLast::~CMG_SearchAimAtLast() {}

float CMG_SearchAimAtLast::Relevance(CMemberStatus &status) {
    if (static_cast<CAISoldier *>(_pMember->_pActor)->_pSoldier->IsOutOfAmmo())
        return 0.0f;
    CAIActor *pEnemy = GetThreatActor(_pMember);
    if (!pEnemy) {
        if (!_pMember->QG_GetGroupThreat())
            return 0.0f;
        _pMember->AddGroupThreatsToTracker();
        pEnemy = GetThreatActor(_pMember);
        if (!pEnemy)
            return 0.0f;
    }
    if (CanFireAt(_pMember, pEnemy)) {
        _bFiringPosition = true;
        return 1.0f;
    }
    if (CPath *pPath = GetOrderPath(_pMember)) {
        for (int i = 0; i < pPath->_kLocatorList.count; i++) {
            const ZeroVector3 vPos = pPath->GetLocator(i)->_position;
            if (_pMember->PositionClean(vPos) && _pMember->PositionClear(vPos) &&
                    _pMember->PositionIsFiringPos(vPos, pEnemy->GetEyePos(false, false))) {
                _vCurrentDestination = vPos;
                _vFinalDir = FlatDirection(_pMember->GetPosition(), vPos);
                _bFiringPosition = false;
                return 1.0f;
            }
        }
        return 0.0f;
    }
    ZeroVector3 vEnemyPos = pEnemy->GetEyePos(false, false);
    ZeroVector3 vCenter = _pMember->GetCoverSearchCenter(false);
    CAISoldierTakeCoverActionSetup setup(_pMember->GetSoldierPtr(), _pMember->GetCoverSearchShape(false, true), true,
            &vCenter, nullptr, COVER_EITHER, false, false, false, nullptr, nullptr, false, true, &vEnemyPos,
            SEARCH_NEUTRAL, true, 1.0f, 0);
    setup._iCustomSearchFlags = 0x82;
    if (!FindCover(setup, _vCurrentDestination))
        return 0.0f;
    _vFinalDir = FlatDirection(_pMember->_pActor->GetFeetPos(), _vCurrentDestination);
    _bFiringPosition = false;
    return 1.0f;
}

void CMG_SearchAimAtLast::Execute() {
    KillActions(_pMember);
    KillAllScriptActions(_pMember);
    if (_bFiringPosition) {
        CAISoldierUseCoverActionSetup setup(_pMember->GetSoldierPtr(), COVER_EITHER, false, false, true, nullptr, false,
                false, false, -1);
        CAIActionHandle actionH = Alloc<CAISoldierUseCoverAction>(setup);
        _pMember->_pActor->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
        UpdateGoalAfter(_pMember, 5.0f);
        return;
    }
    QueuePath(_pMember, _vCurrentDestination, _vFinalDir, MOVE_RUN, IDLE_KNL);
    UpdateGoalWhenDone(_pMember, 1.0f);
    ReportMovement(_pMember, _vCurrentDestination);
}

CMG_SearchFactionThreat::CMG_SearchFactionThreat() {
    _vFinalDir.x = 0.0f;
    _vFinalDir.y = 0.0f;
    _vFinalDir.z = 0.0f;
}

CMG_SearchFactionThreat::~CMG_SearchFactionThreat() {}

float CMG_SearchFactionThreat::Relevance(CMemberStatus &status) {
    if (_pMember->_pActor->_ThreatTracker.ForceChooseThreat())
        return 0.0f;
    for (auto *pNode = CSpawnManager::Get()._aiActorList.first; pNode; pNode = pNode->next) {
        // Looks where a man of his side within 50 m sees an enemy
        CAIActor *pFriend = pNode->info;
        if (pFriend->IsOut() || pFriend->_pCore->_cFaction != _pMember->GetCore()->_cFaction ||
                !pFriend->_ThreatTracker.ChooseThreat())
            continue;
        const ZeroVector3 vMyPos = _pMember->_pActor->GetWorldPos();
        if ((pFriend->GetWorldPos() - vMyPos).GetLength() > 50.0f)
            continue;
        CAIActor *pEnemy = pFriend->_ThreatTracker.ChooseThreat()->_pActor->_pActor;
        if (pEnemy && pEnemy->_ThreatTracker.FindThreatByActor(_pMember->_pActor)) {
            _vFinalDir = FlatDirection(vMyPos, pEnemy->GetWorldPos());
            return 1.0f;
        }
    }
    return 0.0f;
}

void CMG_SearchFactionThreat::Execute() {
    KillActions(_pMember);
    QueuePath(_pMember, _pMember->_pActor->GetFeetPos(), _vFinalDir, MOVE_RUN, IDLE_KNL);
    UpdateGoalWhenDone(_pMember, 0.5f);
}

}  // namespace fswth
