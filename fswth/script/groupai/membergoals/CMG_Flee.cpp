#include "fswth/script/groupai/membergoals/CMG_Flee.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/groupai/membergoals/MemberGoalParts.h"

namespace fswth {

using namespace membergoal;

CMG_Flee::CMG_Flee() {}

CMG_Flee::~CMG_Flee() {}

void CMG_Flee::Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) {
    _pParent = pParent;
    _pMember = pMember;
    if (pMember->GetCurrentOrder()._cFlee == CRC("FromVehicleAim")) {
        CMemberGoal *pGoal = new CMG_FleeFromVehicles;
        pGoal->Initialize(pMember, pParent, order);
        _childGoals.Append(pGoal);
    }
}

CMG_FleeFromVehicles::CMG_FleeFromVehicles() {}

CMG_FleeFromVehicles::~CMG_FleeFromVehicles() {}

float CMG_FleeFromVehicles::Relevance(CMemberStatus &status) {
    if (_pMember->PositionSafeFromTank(_pMember->_pActor->GetWorldPos()))
        return 0.0f;
    if (CPath *pPath = GetOrderPath(_pMember)) {
        CLocator *pLocator = pPath->GetLocator(_pMember->FindPathPoint(pPath, 0x47));
        if (!pLocator)
            return 0.0f;
        _vCurrentDestination = pLocator->_position;
    } else {
        ZeroVector3 vSearchCenter = _pMember->GetCoverSearchCenter(false);
        CAISoldierTakeCoverActionSetup setup(_pMember->GetSoldierPtr(), _pMember->GetCoverSearchShape(false, true),
                true, &vSearchCenter, nullptr, COVER_EITHER, false, false, false, nullptr, nullptr, false, false, nullptr,
                SEARCH_ADVANCE, true, 6.0f, 0);
        setup._iCustomSearchFlags = 0xe7;
        if (!FindCover(setup, _vCurrentDestination))
            return 0.0f;
    }
    _vFinalDir = FlatDirection(_vCurrentDestination, _pMember->_pActor->GetFeetPos());
    return 1.0f;
}

void CMG_FleeFromVehicles::Execute() {
    KillActions(_pMember);
    QueuePath(_pMember, _vCurrentDestination, _vFinalDir, MOVE_RUN, IDLE_KNL);
    UpdateGoalWhenDone(_pMember, 0.0f);
    UpdateGoalOnEnemyClose(_pMember);
    ReportMovement(_pMember, _vCurrentDestination);
}

}  // namespace fswth
