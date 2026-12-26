#include "fswth/script/groupai/membergoals/CMG_IdleDespawn.h"

#include "fswth/managers/CRandomManager.h"
#include "fswth/script/groupai/membergoals/MemberGoalParts.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

using namespace membergoal;

CMG_IdleDespawn::CMG_IdleDespawn() {}

CMG_IdleDespawn::~CMG_IdleDespawn() {}

float CMG_IdleDespawn::Relevance(CMemberStatus &status) {
    return 1.0f;
}

void CMG_IdleDespawn::Execute() {
    KillActions(_pMember);
    CPath *pPath = CScriptManager::Get().GetPath(_pMember->GetCurrentOrder()._cIdlePath);
    if (_pMember->GetPathNodeByPosition(pPath, 1.5f) != -1) {
        CSpawnManager::Get().DespawnCore(_pMember->_pActor->_pCore);
        return;
    }
    const CLocator *pLocator = pPath->GetLocator(CRandomManager::Get()._aiRand.GetRand(pPath->_kLocatorList.count));
    const ZeroVector3 vDir = FlatDirection(_pMember->GetPosition(), pLocator->_position);
    if (!_pMember->_pActor->_ThreatTracker.ForceChooseThreat() &&
            _pMember->GetCurrentOrder()._eMovementSpeed != CGroupOrder::MOVEMENT_SPRINT) {
        QueuePath(_pMember, pLocator->_position, vDir, MOVE_WLK, IDLE_STD);
        UpdateGoalWhen(_pMember, _pMember->_tThreat, 0.0f);
    } else {
        QueuePath(_pMember, pLocator->_position, vDir, MOVE_RUN, IDLE_STD);
    }
    UpdateGoalWhenDone(_pMember, 0.0f);
}

}  // namespace fswth
