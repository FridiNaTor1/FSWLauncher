#include "fswth/script/groupai/membergoals/CMG_IdleWander.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/script/groupai/membergoals/MemberGoalParts.h"

namespace fswth {

using namespace membergoal;

CMG_IdleWander::CMG_IdleWander() {
    _bRun = false;
}

CMG_IdleWander::~CMG_IdleWander() {}

float CMG_IdleWander::Relevance(CMemberStatus &status) {
    return 1.0f;
}

void CMG_IdleWander::Execute() {
    KillActions(_pMember);
    CPath *pPath = CScriptManager::Get().GetPath(_pMember->GetCurrentOrder()._cIdlePath);
    if (!pPath)
        return;
    const int iCurrent = _pMember->GetPathNodeByPosition(pPath, 0.5f);
    int iNode = -1;
    while (iNode == -1 || iNode == iCurrent)
        iNode = CRandomManager::Get()._aiRand.GetRand(pPath->_kLocatorList.count);
    const CLocator *pLocator = pPath->GetLocator(iNode);
    if (!pLocator)
        return;
    if (!_pMember->PositionClear(pLocator->_position)) {
        UpdateGoalAfter(_pMember, 2.0f);
        return;
    }
    QueuePath(_pMember, pLocator->_position, pLocator->_direction, _bRun ? MOVE_RUN : MOVE_WLK, IDLE_STD);
    UpdateGoalWhenDone(_pMember, 0.0f);
    UpdateGoalOnNewThreat(_pMember);
    UpdateGoalOnEnemyClose(_pMember);
    ReportMovement(_pMember, pLocator->_position);
}

void CMG_IdleWander::Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) {
    _pMember = pMember;
    _pParent = pParent;
    if (order._cIdle == CRC("Wander_Run"))
        _bRun = true;
}

}  // namespace fswth
