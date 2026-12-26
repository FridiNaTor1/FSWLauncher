#include "fswth/script/groupai/membergoals/CMG_SelfPreservation.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/groupai/membergoals/CMG_FindCover.h"
#include "fswth/script/groupai/membergoals/CMG_FindCoverStrict.h"
#include "fswth/script/groupai/membergoals/CMG_RunFromGrenade.h"
#include "fswth/script/groupai/membergoals/CMG_RunFromGrenadeStrict.h"
#include "fswth/script/groupai/membergoals/MemberGoalParts.h"

namespace fswth {

using namespace membergoal;

CMG_SelfPreservation::CMG_SelfPreservation() {}

CMG_SelfPreservation::~CMG_SelfPreservation() {}

void CMG_SelfPreservation::Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) {
    _pParent = pParent;
    _pMember = pMember;
    const bool bPath = CScriptManager::Get().GetPath(order._crcPath) != nullptr;
    if (order._cSelfPres != CRC("Normal"))
        return;
    const auto Add = [&](CMemberGoal *pGoal) {
        pGoal->Initialize(pMember, pParent, order);
        _childGoals.Append(pGoal);
    };
    if (bPath) {
        Add(new CMG_FindCoverStrict);
        Add(new CMG_RunFromGrenadeStrict);
    } else {
        Add(new CMG_FindCover);
        Add(new CMG_RunFromGrenade);
    }
}

}  // namespace fswth
