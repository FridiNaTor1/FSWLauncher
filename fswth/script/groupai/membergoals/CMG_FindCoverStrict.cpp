#include "fswth/script/groupai/membergoals/CMG_FindCoverStrict.h"

#include "fswth/script/groupai/membergoals/MemberGoalParts.h"

namespace fswth {

using namespace membergoal;

CMG_FindCoverStrict::CMG_FindCoverStrict() {}

CMG_FindCoverStrict::~CMG_FindCoverStrict() {}

float CMG_FindCoverStrict::Relevance(CMemberStatus &status) {
    if (!_pMember->GetSoldierPtr()->GetFlankedBy())
        return 0.0f;
    CCore *pFlanker = _pMember->_tFlanked._pExp->GetCore();
    if (!pFlanker || !pFlanker->_pActor || !pFlanker->_pActor->GetSoldierPtr())
        return 0.0f;
    CPath *pPath = GetOrderPath(_pMember);
    CLocator *pLocator = pPath->GetLocator(_pMember->FindClosestPathPoint(pPath, _pMember->GetPosition(), 3));
    if (!pLocator)
        return 0.0f;
    _vCurrentDestination = pLocator->_position;
    _vFinalDir = FlatDirection(_vCurrentDestination, _pMember->_pActor->GetFeetPos());
    return 1.0f;
}

void CMG_FindCoverStrict::Execute() {
    KillActions(_pMember);
    QueuePath(_pMember, _vCurrentDestination, _vFinalDir, MOVE_RUN, IDLE_KNL);
    ReportMovement(_pMember, _vCurrentDestination);
    UpdateGoalWhenDone(_pMember, 0.0f);
    UpdateGoalOnEnemyClose(_pMember);
}

}  // namespace fswth
