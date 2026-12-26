#include "fswth/script/groupai/membergoals/CMG_HoldStrictAdvance.h"

#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/script/groupai/membergoals/MemberGoalParts.h"
#include "fswth/script/triggers/CMovingTrigger.h"

namespace fswth {

using namespace membergoal;

// Behind cover he fires round the corner, elsewhere he goes to the place.
static void MoveOrFire(CMemberSoldier *pMember, const ZeroVector3 &vDestination, const ZeroVector3 &vFinalDir,
        const ZeroVector3 &vAttackerPos, const ZeroVector3 &vThreatPos) {
    CCoverZone *pZone = nullptr;
    const TCoverage coverage = CRulesManager::Get().GetCoverageByPos(vDestination, vAttackerPos,
            pMember->GetSoldierPtr(), &pZone, false, false);
    const bool bLowCover = pZone && pZone->GetEdge(vDestination)->IsLowerCoverOrWindow();
    if (coverage <= COVERAGE_NONE || bLowCover) {
        QueuePath(pMember, vDestination, vFinalDir, MOVE_RUN, IDLE_KNL);
        return;
    }
    CAISoldierFireActionSetup setup(pMember->GetSoldierPtr(), vThreatPos, MODE_CORNER, vDestination, false, nullptr,
            0.0f, nullptr, true, true, false, false, nullptr, -1.5f, nullptr, BT_ANY, false, false, false, false, false,
            false, WEAPON_NONE, false, -1, FIRE_NORMAL, false, false, true, false, false, false, false, 1.0f, true, false,
            0.0f, nullptr, true, nullptr, nullptr, nullptr);
    setup._bAllowSidestepping = 0;
    CAIActionHandle actionH = Alloc<CAISoldierFireAction>(setup);
    pMember->_pActor->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    pMember->GetSoldierPtr()->_bMoving = 1;
    CTrigger tMoving = CMovingTrigger::CreateTrigger(pMember->_pActor->_pCore);
    UpdateGoalWhen(pMember, !tMoving, 2.0f);
}

CMG_HoldStrictAdvance::CMG_HoldStrictAdvance() {}

CMG_HoldStrictAdvance::~CMG_HoldStrictAdvance() {}

float CMG_HoldStrictAdvance::Relevance(CMemberStatus &status) {
    CAISoldier *pEnemy = GetCoveredThreat(_pMember);
    if (!pEnemy)
        return 0.0f;
    CPath *pPath = GetOrderPath(_pMember);
    const float fDistance = pEnemy->GetWorldPos().DistanceXZ(_pMember->GetPosition());
    int iBest = -1;
    for (int i = 0; i < pPath->_kLocatorList.count && iBest == -1; i++) {
        CLocator *pLocator = pPath->GetLocator(i);
        // On the man's side of the enemy, and nearer to him than the man is now
        const ZeroVector3 vEnemyPos = pEnemy->GetWorldPos();
        const ZeroVector3 vToEnemy = (vEnemyPos - _pMember->_pActor->GetWorldPos()).GetNormalize();
        const ZeroVector3 vFromEnemy = (pLocator->_position - vEnemyPos).GetNormalize();
        const ZeroVector3 vBack = ZeroVector3(0.0f, 0.0f, 0.0f) - vToEnemy;
        if (pLocator->_position.DistanceXZ(pEnemy->GetFeetPos()) + 1.5f < fDistance &&
                vFromEnemy.z * vBack.z + vFromEnemy.y * vBack.y + vBack.x * vFromEnemy.x >= 0.0f &&
                _pMember->CheckCoverPosition(pLocator->_position, 0x27))
            iBest = i;
    }
    if (iBest == -1) {
        if (_pMember->GetPathNodeByPosition(pPath, 0.5f) != -1)
            return 0.0f;
        iBest = _pMember->FindClosestPathPoint(pPath, _pMember->GetPosition(), 3);
        if (iBest == -1)
            return 0.0f;
    }
    _vCurrentDestination = pPath->GetLocator(iBest)->_position;
    _vFinalDir = FlatDirection(_vCurrentDestination, pEnemy->GetFeetPos());
    return 1.0f;
}

void CMG_HoldStrictAdvance::Execute() {
    KillActions(_pMember);
    const ZeroVector3 vThreatPos = _pMember->_pActor->_ThreatTracker.ForceChooseThreat()->_Pos;
    MoveOrFire(_pMember, _vCurrentDestination, _vFinalDir, vThreatPos, vThreatPos);
    ReportMovement(_pMember, _vCurrentDestination);
    UpdateGoalWhenDone(_pMember, 0.0f);
    UpdateGoalOnEnemyClose(_pMember);
}

CMG_NumericAdvance::CMG_NumericAdvance() {}

CMG_NumericAdvance::~CMG_NumericAdvance() {}

float CMG_NumericAdvance::Relevance(CMemberStatus &status) {
    CAIActor *pThreatActor = GetThreatActor(_pMember);
    if (!pThreatActor)
        return 0.0f;
    if (CAISoldier *pEnemy = pThreatActor->GetSoldierPtr()) {
        if (!GetCoveredThreat(_pMember))
            return 0.0f;
        // Looks for a place to fire from further on, but what follows only counts for a man who is off the path.
        CPath *pPath = GetOrderPath(_pMember);
        const int iNode = pPath ? _pMember->GetPathNodeByPosition(pPath, 0.5f) : -1;
        for (int i = iNode + 1; iNode != -1 && i < pPath->_kLocatorList.count; i++) {
            const ZeroVector3 vPos = pPath->GetLocator(i)->_position;
            if (_pMember->PositionClean(vPos) && _pMember->PositionClear(vPos) && _pMember->PositionNaked(vPos) &&
                    _pMember->PositionIsFiringPos(vPos, pEnemy->GetEyePos(false, false))) {
                _vCurrentDestination = vPos;
                _vFinalDir = FlatDirection(vPos, pEnemy->GetFeetPos());
            }
        }
    }
    CPath *pPath = GetOrderPath(_pMember);
    if (!pPath || _pMember->GetPathNodeByPosition(pPath, 0.5f) != -1)
        return 0.0f;
    for (int i = 0; i < pPath->_kLocatorList.count; i++) {
        const ZeroVector3 vPos = pPath->GetLocator(i)->_position;
        if (_pMember->PositionClean(vPos) && _pMember->PositionClear(vPos)) {
            _vCurrentDestination = vPos;
            _vFinalDir = FlatDirection(vPos, _pMember->_pActor->GetFeetPos());
            return 1.0f;
        }
    }
    return 0.0f;
}

void CMG_NumericAdvance::Execute() {
    KillActions(_pMember);
    const ZeroVector3 vThreatPos = _pMember->_pActor->_ThreatTracker.ForceChooseThreat()->_Pos;
    MoveOrFire(_pMember, _vCurrentDestination, _vFinalDir, vThreatPos, vThreatPos);
    ReportMovement(_pMember, _vCurrentDestination);
    UpdateGoalWhenDone(_pMember, 0.0f);
    UpdateGoalOnEnemyClose(_pMember);
}

CMG_StrictRandomAdvance::CMG_StrictRandomAdvance() {}

CMG_StrictRandomAdvance::~CMG_StrictRandomAdvance() {}

float CMG_StrictRandomAdvance::Relevance(CMemberStatus &status) {
    if (CRandomManager::Get()._aiRand.GetRandFloat() < 0.85f)
        return 0.0f;
    CAISoldier *pEnemy = GetCoveredThreat(_pMember);
    if (!pEnemy)
        return 0.0f;
    CPath *pPath = GetOrderPath(_pMember);
    const float fDistance = _pMember->GetPosition().DistanceXZ(pEnemy->GetWorldPos());
    ZeroList<int> points;
    for (int i = 0; i < pPath->_kLocatorList.count; i++) {
        const CLocator *pLocator = pPath->GetLocator(i);
        if (pLocator->_position.DistanceXZ(pEnemy->GetFeetPos()) + 1.5f < fDistance &&
                _pMember->CheckCoverPosition(pLocator->_position, 0x27))
            points.Append(i);
    }
    if (points.count <= 0)
        return 0.0f;
    auto *pNode = points.first;
    for (uint32_t n = CRandomManager::Get()._aiRand.GetRand(points.count); pNode->next && n > 0; n--)
        pNode = pNode->next;
    _vCurrentDestination = pPath->GetLocator(pNode->info)->_position;
    _vFinalDir = FlatDirection(_vCurrentDestination, pEnemy->GetFeetPos());
    return 1.0f;
}

void CMG_StrictRandomAdvance::Execute() {
    KillActions(_pMember);
    CAIThreat *pThreat = _pMember->_pActor->_ThreatTracker.ForceChooseThreat();
    MoveOrFire(_pMember, _vCurrentDestination, _vFinalDir, pThreat->_pActor->_pActor->GetEyePos(false, false),
            pThreat->_Pos);
    ReportMovement(_pMember, _vCurrentDestination);
    const float fRandomDelay = CRandomManager::Get()._aiRand.GetRandFloat() * 4.0f + 8.0f;
    UpdateGoalWhenDone(_pMember, fRandomDelay);
    UpdateGoalWhen(_pMember, !_pMember->_tBusy && _pMember->_tFlanked, 0.0f);
    UpdateGoalOnEnemyClose(_pMember);
}

}  // namespace fswth
