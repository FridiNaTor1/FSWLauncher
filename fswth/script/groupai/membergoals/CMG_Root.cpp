#include "fswth/script/groupai/membergoals/CMG_Root.h"

#include "fswth/script/groupai/membergoals/CMG_Fight.h"
#include "fswth/script/groupai/membergoals/CMG_Flee.h"
#include "fswth/script/groupai/membergoals/CMG_Idle.h"
#include "fswth/script/groupai/membergoals/CMG_LookSmart.h"
#include "fswth/script/groupai/membergoals/CMG_Search.h"
#include "fswth/script/groupai/membergoals/CMG_SelfPreservation.h"
#include "fswth/script/groupai/membergoals/MemberGoalParts.h"

namespace fswth {

using namespace membergoal;

CMG_Root::CMG_Root() {}

CMG_Root::~CMG_Root() {}

void CMG_Root::Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) {
    _pParent = pParent;
    _pMember = pMember;
    const auto Add = [&](CMemberGoal *pGoal) {
        pGoal->Initialize(pMember, pParent, order);
        _childGoals.Append(pGoal);
    };
    Add(new CMG_LookSmart);
    Add(new CMG_SelfPreservation);
    Add(new CMG_Flee);
    Add(new CMG_Fight);
    Add(new CMG_Search);
    Add(new CMG_Idle);
}

}  // namespace fswth
