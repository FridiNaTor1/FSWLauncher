#include "fswth/script/groupai/membergoals/CMG_Advance.h"

#include "fswth/managers/CRandomManager.h"
#include "fswth/script/groupai/membergoals/MemberGoalParts.h"

namespace fswth {

using namespace membergoal;

CMG_Advance::CMG_Advance() {}

CMG_Advance::~CMG_Advance() {}

float CMG_Advance::Relevance(CMemberStatus &status) {
    CAISoldier *pEnemy = GetCoveredThreat(_pMember);
    if (!pEnemy)
        return 0.0f;
    ZeroVector3 vEnemyPos = pEnemy->GetEyePos(false, false);
    ZeroVector3 vCenter = _pMember->GetCoverSearchCenter(false);
    CAISoldierTakeCoverActionSetup setup(_pMember->GetSoldierPtr(), _pMember->GetCoverSearchShape(false, true), true,
            &vCenter, nullptr, COVER_EITHER, false, false, false, nullptr, nullptr, false, true, &vEnemyPos,
            SEARCH_ADVANCE, true, 6.0f, 0);
    setup._iCustomSearchFlags = 0x87;
    bool bFound = FindCover(setup, _vCurrentDestination);
    if (!bFound && !CanFireAt(_pMember, pEnemy)) {
        CAISoldierTakeCoverActionSetup closeSetup(_pMember->GetSoldierPtr(),
                _pMember->GetCoverSearchShape(false, true), true, &vCenter, nullptr, COVER_EITHER, false, false, false,
                nullptr, nullptr, false, true, &vEnemyPos, SEARCH_NEUTRAL, true, 1.0f, 0);
        closeSetup._iCustomSearchFlags = 0x87;
        bFound = FindCover(closeSetup, _vCurrentDestination);
    }
    if (!bFound)
        return 0.0f;
    _vFinalDir = FlatDirection(_pMember->_pActor->GetFeetPos(), _vCurrentDestination);
    return 1.0f;
}

void CMG_Advance::Execute() {
    KillActions(_pMember);
    QueuePath(_pMember, _vCurrentDestination, _vFinalDir, MOVE_RUN, IDLE_KNL);
    ReportMovement(_pMember, _vCurrentDestination);
    UpdateGoalWhenDone(_pMember, 0.0f);
    UpdateGoalOnEnemyClose(_pMember);
}

CMG_AdvanceToOrderArea::CMG_AdvanceToOrderArea() {}

CMG_AdvanceToOrderArea::~CMG_AdvanceToOrderArea() {}

float CMG_AdvanceToOrderArea::Relevance(CMemberStatus &status) {
    if (status._bIsInHoldArea)
        return 0.0f;
    const CGroupOrder::MovementSpeed speed = _pMember->GetCurrentOrder()._eMovementSpeed;
    const CAIThreat *pThreat = _pMember->_pActor->_ThreatTracker.ForceChooseThreat();
    const CAIActor *pGroupThreat = _pMember->QG_GetGroupThreat();
    return (!pThreat && !pGroupThreat) || speed == CGroupOrder::MOVEMENT_SPRINT ? 1.0f : 0.0f;
}

void CMG_AdvanceToOrderArea::Execute() {
    KillActions(_pMember);
    float fDelay = 2.5f;
    ZeroVector3 vHostilePos = _pMember->_pActor->GetEyePos(false, false);
    if (CLocator *pLocator = CScriptManager::Get().GetLocator(_pMember->GetCurrentOrder()._hostileLocator))
        vHostilePos = pLocator->_position;
    if (_pMember->GetCurrentOrder()._eMovementSpeed == CGroupOrder::MOVEMENT_SPRINT) {
        if (!_pMember->SeekCoverFromPosition(vHostilePos, SEARCH_NEUTRAL, false, true, false, false) &&
                !_pMember->SeekCoverAtLocation(_pMember->GetCoverSearchCenter(false), vHostilePos, 20.0f))
            fDelay = 5.0f;
    } else {
        const ZeroOBB searchArea = _pMember->GetCurrentOrder()._searchArea;
        ZeroVector3 vAreaCenter = searchArea.posit___;
        CAISoldierTakeCoverActionSetup setup(_pMember->GetSoldierPtr(), CAITakeCoverSearchShape(searchArea), false,
                &vAreaCenter, nullptr, COVER_EITHER, false, true, false, nullptr, nullptr, false, false, &vHostilePos,
                SEARCH_NEUTRAL, false, 0.0f, 0);
        ZeroVector3 vCoverPos;
        if (FindCover(setup, vCoverPos)) {
            KillActions(_pMember);
            if (!_pMember->LongDistanceMove(vCoverPos)) {
                if (CLocator *pLocator = CScriptManager::Get().GetLocator(_pMember->GetCurrentOrder()._hostileLocator))
                    vHostilePos = pLocator->_position;
                if (!_pMember->SeekCoverFromPosition(vHostilePos, SEARCH_NEUTRAL, true, true, false, false) &&
                        !_pMember->SeekCoverFromPosition(vHostilePos, SEARCH_NEUTRAL, false, true, false, false))
                    return;
            }
        }
        UpdateGoalWhen(_pMember, _pMember->_tFlanked, 0.0f);
    }
    UpdateGoalWhen(_pMember, _pMember->_tEnemyProximity, 1.0f);
    UpdateGoalWhenDone(_pMember, fDelay);
}

CMG_RandomAdvance::CMG_RandomAdvance() {}

CMG_RandomAdvance::~CMG_RandomAdvance() {}

float CMG_RandomAdvance::Relevance(CMemberStatus &status) {
    if (CRandomManager::Get()._aiRand.GetRandFloat() < 0.85f)
        return 0.0f;
    CAISoldier *pEnemy = GetCoveredThreat(_pMember);
    if (!pEnemy)
        return 0.0f;
    ZeroVector3 vEnemyPos = pEnemy->GetEyePos(false, false);
    ZeroVector3 vCenter = _pMember->GetCoverSearchCenter(false);
    CAISoldierTakeCoverActionSetup setup(_pMember->GetSoldierPtr(), _pMember->GetCoverSearchShape(false, true), true,
            &vCenter, nullptr, COVER_EITHER, false, false, false, nullptr, nullptr, false, true, &vEnemyPos,
            SEARCH_NEUTRAL, true, 6.0f, 0);
    setup._iCustomSearchFlags = 0x87;
    if (!FindCover(setup, _vCurrentDestination))
        return 0.0f;
    _vFinalDir = FlatDirection(_pMember->_pActor->GetFeetPos(), _vCurrentDestination);
    return 1.0f;
}

void CMG_RandomAdvance::Execute() {
    KillActions(_pMember);
    QueuePath(_pMember, _vCurrentDestination, _vFinalDir, MOVE_RUN, IDLE_KNL);
    ReportMovement(_pMember, _vCurrentDestination);
    const float fRandomDelay = CRandomManager::Get()._aiRand.GetRandFloat() * 4.0f + 8.0f;
    UpdateGoalWhenDone(_pMember, fRandomDelay);
    UpdateGoalWhen(_pMember, !_pMember->_tBusy && _pMember->_tFlanked, 0.0f);
    UpdateGoalOnEnemyClose(_pMember);
}

}  // namespace fswth
