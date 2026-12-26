#pragma once
#include "fswth/fwd.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_Fight : public CMemberGoal {
public:
    CMG_Fight(const CMG_Fight &) = default;
    CMG_Fight();
    virtual ~CMG_Fight();
    virtual void Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) override;
    CMG_Fight &operator=(const CMG_Fight &) = default;
};

}  // namespace fswth
