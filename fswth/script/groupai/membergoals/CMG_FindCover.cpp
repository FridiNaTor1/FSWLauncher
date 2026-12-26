#include "fswth/script/groupai/membergoals/CMG_FindCover.h"

#include "fswth/script/groupai/membergoals/MemberGoalParts.h"

namespace fswth {

using namespace membergoal;

CMG_FindCover::CMG_FindCover() {}

CMG_FindCover::~CMG_FindCover() {}

float CMG_FindCover::Relevance(CMemberStatus &status) {
    CCore *pFlanker = _pMember->_tFlanked._pExp->GetCore();
    if (!pFlanker || !pFlanker->_pActor || !pFlanker->_pActor->GetSoldierPtr() ||
            !_pMember->GetSoldierPtr()->GetFlankedBy())
        return 0.0f;
    ZeroVector3 vEnemyPos = pFlanker->_pActor->GetSoldierPtr()->GetEyePos(false, false);
    ZeroVector3 vCenter = _pMember->GetCoverSearchCenter(false);
    CAISoldierTakeCoverActionSetup setup(_pMember->GetSoldierPtr(), _pMember->GetCoverSearchShape(false, true), true,
            &vCenter, nullptr, COVER_EITHER, false, false, false, nullptr, nullptr, false, false, &vEnemyPos,
            SEARCH_NEUTRAL, true, 0.0f, 0);
    setup._iCustomSearchFlags = 0x83;
    if (!FindCover(setup, _vCurrentDestination))
        return 0.0f;
    _vFinalDir = FlatDirection(_pMember->_pActor->GetFeetPos(), _vCurrentDestination);
    return 1.0f;
}

void CMG_FindCover::Execute() {
    KillActions(_pMember);
    QueuePath(_pMember, _vCurrentDestination, _vFinalDir, MOVE_RUN, IDLE_KNL);
    ReportMovement(_pMember, _vCurrentDestination);
    UpdateGoalWhenDone(_pMember, 0.0f);
    UpdateGoalOnEnemyClose(_pMember);
}

void CMG_FindCover::Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) {
    _pMember = pMember;
    _pParent = pParent;
}

}  // namespace fswth
