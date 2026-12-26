#include "fswth/script/groupai/membergoals/CMG_Fight.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/groupai/membergoals/CMG_Advance.h"
#include "fswth/script/groupai/membergoals/CMG_EmplacedWeapon.h"
#include "fswth/script/groupai/membergoals/CMG_Engage.h"
#include "fswth/script/groupai/membergoals/CMG_HoldStrictAdvance.h"
#include "fswth/script/groupai/membergoals/MemberGoalParts.h"

namespace fswth {

using namespace membergoal;

CMG_Fight::CMG_Fight() {}

CMG_Fight::~CMG_Fight() {}

void CMG_Fight::Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) {
    _pParent = pParent;
    _pMember = pMember;
    const bool bPath = CScriptManager::Get().GetPath(order._crcPath) != nullptr;
    const auto Add = [&](CMemberGoal *pGoal) {
        pGoal->Initialize(pMember, pParent, order);
        _childGoals.Append(pGoal);
    };
    if (order._bUseSearchArea)
        Add(new CMG_AdvanceToOrderArea);
    if (order._bUseEmplacedWeapon)
        Add(new CMG_EmplacedWeapon);
    if (order._cAdvance == CRC("Normal")) {
        if (bPath)
            Add(new CMG_HoldStrictAdvance);
        else
            Add(new CMG_Advance);
    } else if (order._cAdvance == CRC("RandomAdvance")) {
        if (bPath) {
            Add(new CMG_StrictRandomAdvance);
            Add(new CMG_HoldStrictAdvance);
        } else {
            Add(new CMG_RandomAdvance);
            Add(new CMG_Advance);
        }
    } else if (order._cAdvance == CRC("SequentialAdvance") && bPath) {
        Add(new CMG_NumericAdvance);
    }
    if (order._cEngage == CRC("Normal"))
        Add(new CMG_Engage);
    else if (order._cEngage == CRC("Sniper"))
        Add(new CMG_Snipe);
    else if (order._cEngage == CRC("NoFire"))
        Add(new CMG_EngageNoFire);
}

}  // namespace fswth
