#include "fswth/script/groupai/membergoals/CMG_RunFromGrenade.h"

#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/script/groupai/membergoals/MemberGoalParts.h"

namespace fswth {

using namespace membergoal;

CMG_RunFromGrenade::CMG_RunFromGrenade() {
    // Unset in the original
    _pNearestGrenade = nullptr;
}

CMG_RunFromGrenade::~CMG_RunFromGrenade() {}

float CMG_RunFromGrenade::Relevance(CMemberStatus &status) {
    status._bCanReactToGrenades = true;
    _pNearestGrenade = _pMember->FindNearestHostileGrenade();
    return _pNearestGrenade ? 1.0f : 0.0f;
}

void CMG_RunFromGrenade::Execute() {
    if (!_pNearestGrenade)
        return;
    KillActions(_pMember);
    _pMember->SeekCoverFromPosition(_pNearestGrenade->_kWantedTarget, SEARCH_RETREAT, false, true, false, false);
    const float fWaitTime = (CRandomManager::Get()._aiRand.GetRandFloat() * 2.0f - 1.0f) * 2.0f + 4.0f;
    UpdateGoalWhenDone(_pMember, fWaitTime);
    UpdateGoalOnEnemyClose(_pMember);
}

void CMG_RunFromGrenade::Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) {
    _pMember = pMember;
    _pParent = pParent;
}

}  // namespace fswth
