#include "fswth/script/groupai/membergoals/CMG_RunFromGrenadeStrict.h"

#include "fswth/script/groupai/membergoals/MemberGoalParts.h"

namespace fswth {

using namespace membergoal;

CMG_RunFromGrenadeStrict::CMG_RunFromGrenadeStrict() {
    // Unset in the original
    _pNearestGrenade = nullptr;
}

CMG_RunFromGrenadeStrict::~CMG_RunFromGrenadeStrict() {}

float CMG_RunFromGrenadeStrict::Relevance(CMemberStatus &status) {
    status._bCanReactToGrenades = true;
    _pNearestGrenade = _pMember->FindNearestHostileGrenade();
    CPath *pPath = _pNearestGrenade ? GetOrderPath(_pMember) : nullptr;
    if (!pPath)
        return 0.0f;
    // The last free point more than 10 m away: the original means the nearest one but never keeps the distance.
    bool bFound = false;
    for (int i = 0; i < pPath->_kLocatorList.count; i++) {
        const ZeroVector3 vPos = pPath->GetLocator(i)->_position;
        const float fDistance = vPos.DistanceXZ(_pMember->_pActor->GetFeetPos());
        if ((fDistance < 1000.0f || !bFound) && fDistance > 10.0f && _pMember->PositionClean(vPos) &&
                _pMember->PositionClear(vPos)) {
            _vCurrentDestination = vPos;
            bFound = true;
            _vFinalDir = FlatDirection(vPos, _pMember->_pActor->GetFeetPos());
        }
    }
    return bFound ? 1.0f : 0.0f;
}

void CMG_RunFromGrenadeStrict::Execute() {
    KillActions(_pMember);
    QueuePath(_pMember, _vCurrentDestination, _vFinalDir, MOVE_RUN, IDLE_KNL);
    ReportMovement(_pMember, _vCurrentDestination);
    UpdateGoalWhenDone(_pMember, 0.0f);
    UpdateGoalOnEnemyClose(_pMember);
}

}  // namespace fswth
